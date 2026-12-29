"""Run from the checkout with python3 tests/compose_integration.py ./build/bench/scalebench."""
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest


BENCH = sys.argv.pop(1)


class ComposeTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="scalebench compose ")
        self.addCleanup(tmp.cleanup)
        self.stack = Path(tmp.name, "compose.yaml")
        self.config = Path(tmp.name, "traffic.json")
        self.service = {"image": "nginx:alpine", "ports": ["80"]}
        self.target = {"name": "web", "endpoints": [{"path": "/"}]}

    def command(self):
        self.stack.write_text(json.dumps({"services": {"web": self.service}}))
        self.config.write_text(json.dumps({"services": [self.target], "duration": 2}))
        return [BENCH, "run", "--config", self.config, "--compose", self.stack]

    def assert_clean(self, output):
        match = re.search(r"^Compose project (scalebench-[0-9]+-[0-9]+)$", output, re.M)
        self.assertIsNotNone(match, output)
        label = "label=com.docker.compose.project=" + match[1]
        for args in (["ps", "-aq"], ["network", "ls", "-q"]):
            ids = subprocess.check_output(["docker", *args, "--filter", label], text=True)
            self.assertEqual(ids.strip(), "", output)

    def check_run(self, command, status):
        result = subprocess.run(command, capture_output=True, text=True, timeout=120)
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, status, output)
        return output

    def test_stack_and_weighted_requests(self):
        output = self.check_run([BENCH, "run", "--compose", "examples/compose.yaml",
                                 "--config", "examples/compose.json"], 0)
        self.assert_clean(output)
        self.assertIn("Service web | completed 60 | failed 0 | unsent 0", output)
        self.assertIn("Service catalog | completed 40 | failed 0 | unsent 0", output)
        self.assertIn("[catalog]  POST /items | completed 10 | failed 0", output)
        self.assertNotIn("Service cache |", output)
        self.assertIn("Completed: 100  Successful: 100  Failed: 0  Unsent: 0", output)

    def test_ambiguous_ports_and_replicas(self):
        self.service.update(ports=["80", "443"], deploy={"replicas": 2})
        output = self.check_run(self.command(), 1)
        self.assertIn("Set port for web", output)
        self.assertNotIn("Compose project ", output)
        self.target["port"] = 80
        output = self.check_run(self.command(), 0)
        self.assert_clean(output)
        self.assertEqual(output.count(" -> 80/tcp"), 2, output)
        self.assertIn("Service web | completed 20 | failed 0 | unsent 0", output)

    def test_failure_during_startup(self):
        self.service["healthcheck"] = {"test": ["CMD", "false"], "interval": "1s", "retries": 1}
        output = self.check_run(self.command(), 1)
        self.assert_clean(output)
        self.assertNotIn("Combined load", output)

    def test_failed_http_probe(self):
        self.target["readiness_path"] = "/missing"
        output = self.check_run(self.command(), 1)
        self.assertIn("Readiness GET failed for web (HTTP 404)", output)
        self.assertNotIn("Service web |", output)
        self.assert_clean(output)

    def test_interrupted_startup(self):
        self.service["healthcheck"] = {"test": ["CMD", "false"], "interval": "1s", "retries": 60}
        with subprocess.Popen(self.command(), stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True) as process:
            lines = []
            for line in process.stdout:
                lines.append(line)
                if line.startswith("Compose project "):
                    label = "label=com.docker.compose.project=" + line.split()[-1]
                    for _ in range(60):
                        if subprocess.check_output(["docker", "ps", "-q", "--filter", label]).strip():
                            break
                        time.sleep(0.25)
                    process.terminate()
                    break
            output = "".join(lines) + process.communicate(timeout=30)[0]
            self.assertEqual(process.returncode, 130, output)
            self.assertNotIn("Combined load", output)
            self.assert_clean(output)

    def test_interrupted_trial(self):
        with subprocess.Popen(self.command(), stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True) as process:
            lines = []
            for line in process.stdout:
                lines.append(line)
                if line.startswith("Combined load"):
                    process.terminate()
                    break
            output = "".join(lines) + process.communicate(timeout=30)[0]
            self.assertEqual(process.returncode, 130, output)
            self.assert_clean(output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
