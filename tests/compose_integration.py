"""Run from the checkout with python3 tests/compose_integration.py ./build/bench/scalebench."""
import json
import os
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

    def assert_clean(self, output, count=1):
        projects = re.findall(r"^Compose project (scalebench-[0-9]+-[0-9]+)$", output, re.M)
        self.assertEqual(len(projects), count, output)
        self.assertEqual(len(set(projects)), count)
        for project in projects:
            label = "label=com.docker.compose.project=" + project
            for args in (["ps", "-aq"], ["network", "ls", "-q"], ["volume", "ls", "-q"]):
                ids = subprocess.check_output(["docker", *args, "--filter", label], text=True)
                self.assertEqual(ids.strip(), "", output)
            images = subprocess.check_output(["docker", "image", "ls", "-q", "--filter",
                                              "reference=" + project + "-*"], text=True)
            self.assertEqual(images.strip(), "", output)

    def check_run(self, command, status):
        result = subprocess.run(command, capture_output=True, text=True, timeout=120)
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, status, output)
        return output

    def test_capacity_reuses_stack(self):
        command = self.command()
        command[1] = "capacity"
        output = self.check_run(command + ["--start-rps", "5", "--max-rps", "10", "--duration", "1"], 0)
        self.assert_clean(output)
        self.assertEqual(re.findall(r"^Target (\d+) RPS \| trial (\d)/2", output, re.M),
                         [("5", "1"), ("5", "2"), ("10", "1"), ("10", "2")], output)
        self.assertIn("Sustainable target: at least 10 RPS", output)

    def test_capacity_detects_pool_saturation(self):
        slow_server = """from http.server import BaseHTTPRequestHandler, HTTPServer
from time import sleep
class Slow(BaseHTTPRequestHandler):
    def do_GET(self):
        sleep(0.035)
        self.send_response(204)
        self.end_headers()
HTTPServer(('0.0.0.0', 8080), Slow).serve_forever()
"""
        self.service = {"image": "python:3.12-alpine", "expose": ["8080"],
                        "command": ["python", "-c", slow_server]}
        command = self.command()
        command[1] = "capacity"
        output = self.check_run(command + ["--max-rps", "50", "--concurrency", "1",
                                           "--duration", "1", "--precision", "10"], 0)
        self.assert_clean(output)
        self.assertIn("POOL SATURATED", output)
        self.assertIn("Increase --concurrency", output)
        self.assertIn("Sustainable target: at least", output)

    def comparison(self):
        repo = self.stack.parent / "dirty checkout"
        repo.mkdir()

        def git(*args):
            subprocess.run(["git", "-C", repo, *args], check=True, capture_output=True)

        git("init", "-q")
        git("config", "user.name", "ScaleBench CI")
        git("config", "user.email", "test@example.invalid")
        (repo / "public").mkdir()
        (repo / "public/ready").write_text("ok")
        (repo / "public/original").write_text("only on baseline")
        (repo / "Dockerfile").write_text("FROM nginx:alpine\nCOPY public/ /usr/share/nginx/html/\n")
        (repo / "stack").mkdir()
        (repo / "stack/compose.yaml").write_text(json.dumps({
            "services": {
                "web": {"build": "..", "image": "scalebench-compare-test:unused",
                        "ports": ["8080:80"], "depends_on": ["cache"]},
                "static": {"image": "nginx:alpine", "expose": ["80"]},
                "cache": {"image": "redis:7-alpine", "volumes": ["state:/data"]},
            },
            "volumes": {"state": {"name": "scalebench-test-fixed-" + str(os.getpid())}}
        }))
        git("add", ".")
        git("commit", "-qm", "base")
        git("mv", "public/original", "public/changed")
        git("commit", "-qm", "candidate")
        (repo / "stack/compose.yaml").write_text("invalid working copy")
        (repo / "Dockerfile").write_text("invalid working copy")
        self.target.update(readiness_path="/ready", endpoints=[{"path": "/original"}])
        self.config.write_text(json.dumps({
            "services": [self.target, {"name": "static", "endpoints": [{"path": "/"}]}],
            "stages": [{"rps": 4, "duration": 1}, {"rps": 6, "duration": 1}]
        }))
        return [BENCH, "compare", "HEAD~1", "HEAD", "--repo", repo, "--config", self.config]

    def test_compare_committed_stacks(self):
        command = self.comparison()
        report = self.stack.parent / "reports" / "compare.html"
        name = "Example </script> project"
        output = self.check_run(command + ["--compose", "stack/compose.yaml",
                                           "--report", report, "--project", name], 1)
        self.assert_clean(output, 2)
        self.assertIn("Service web | comparison", output)
        self.assertIn("Service static | comparison", output)
        self.assertIn("Stage 2 | web | 6 RPS combined", output)
        self.assertRegex(output, r"(?m)^Completed\s+10\s+10\s+\+0")
        self.assertRegex(output, r"(?m)^Failed\s+0\s+5\s+\+5")
        self.assertRegex(output, r"(?m)^Failed\s+0\s+3\s+\+3")
        self.assertEqual((command[5] / "Dockerfile").read_text(), "invalid working copy")
        html = report.read_text(encoding="utf-8")
        self.assertNotIn(name, html)
        self.assertNotIn("/original", html)
        data = self.report_data(report)
        self.assertEqual(data["project"], name)
        self.assertEqual(len(data["rows"]), 9)
        self.assertEqual(data["rows"][0]["a"]["summary"]["completed"], 10)
        self.assertEqual(data["rows"][0]["b"]["summary"]["failed"], 5)
        markdown = output.split("Overall comparison for README (Markdown)\n", 1)[1]
        for revision, series in [("base", "a"), ("candidate", "b")]:
            summary = data["rows"][0][series]["summary"]
            row = (f"| `{data[revision][:12]}` | {summary['throughput']:.2f} | "
                   f"{summary['p95']:.2f} | {summary['failed']} | {summary['unsent']} |")
            self.assertIn(row, markdown.splitlines())
        stage = next(x for x in data["rows"] if x["stage"] == 2 and x["service"] == "web")
        self.assertEqual(stage["b"]["summary"]["failed"], 3)
        self.assertEqual(stage["a"]["summary"]["failed"], 0)

    def report_data(self, path):
        source = path.read_text(encoding="utf-8")
        data = json.loads(re.search(r'<script type="application/json" id="scalebench-data">([^<]+)</script>', source)[1])
        self.assertEqual(data["format"], "scalebench-1")
        self.assertNotEqual(data["base"], data["candidate"])
        return data

    def test_compare_images_with_report(self):
        command = self.comparison()[:-2]
        report = self.stack.parent / "image.html"
        output = self.check_run(command + ["--stages", "2:1,4:1", "--concurrency", "128",
                                           "--fail-on-throughput-regression", "100", "--report", report], 0)
        self.assertIn("PASS", output)
        self.assertEqual(output.count("HTTP pool: 6 slots (limit 128)"), 2)
        self.assertIn("HTML report:", output)
        data = self.report_data(report)
        self.assertEqual(data["concurrency"], 128)
        self.assertEqual([x["b"]["summary"]["completed"] for x in data["rows"]], [6, 2, 4])
        self.assertEqual(data["project"], "dirty checkout")

    def test_regression_with_successful_responses(self):
        repo = self.stack.parent / "timing"
        repo.mkdir()

        def git(*args):
            subprocess.run(["git", "-C", repo, *args], check=True, capture_output=True)

        git("init", "-q")
        git("config", "user.name", "ScaleBench CI")
        git("config", "user.email", "test@example.invalid")
        (repo / "Dockerfile").write_text("FROM scalebench-demo:local\nCOPY server.py /app/server.py\n")
        for delay in ("0.01", "0.25"):
            (repo / "server.py").write_text(
                "import http.server, time\n"
                "class Handler(http.server.BaseHTTPRequestHandler):\n"
                "    def do_GET(self):\n"
                f"        time.sleep({delay})\n"
                "        self.send_response(204)\n"
                "        self.end_headers()\n"
                "http.server.HTTPServer(('0.0.0.0', 8080), Handler).serve_forever()\n")
            git("add", ".")
            git("commit", "-qm", delay)
        report = self.stack.parent / "regression.html"
        output = self.check_run([BENCH, "compare", "HEAD~1", "HEAD", "--repo", repo,
                                 "--monitor", "--port", "8080", "--duration", "8", "--rps", "2",
                                 "--fail-on-p95-regression", "20", "--report", report], 1)
        self.assertRegex(output, r"Overall P95 regression .* FAIL")
        data = self.report_data(report)
        self.assertFalse(data["checks"][0]["passed"])
        self.assertGreater(data["checks"][0]["change"], 20)
        for version in ("a", "b"):
            summary = data["rows"][0][version]["summary"]
            self.assertEqual((summary["completed"], summary["failed"], summary["unsent"]), (16, 0, 0))
        self.assertEqual({r["version"] for r in data["resources"]}, {"A", "B"})
        for r in data["resources"]:
            self.assertGreater(r["samples"], 0)
            self.assertGreater(r["memory"], 0)
            self.assertGreaterEqual(r["peakMemory"], r["memory"])
            self.assertGreaterEqual(r["peakCpu"], r["cpu"])

    def test_compare_fixed_stack_alternates_rounds(self):
        command = self.comparison()
        self.stack.write_text(json.dumps({"services": {
            "web": {"image": "nginx:alpine", "expose": ["80"], "depends_on": ["static"]},
            "static": {"image": "nginx:alpine", "expose": ["80"]},
        }}))
        report = self.stack.parent / "report.html"
        output = self.check_run(command + ["--compose", self.stack, "--service", "web", "--rounds", "2",
                                           "--report", report], 1)
        self.assert_clean(output, 4)
        self.assertEqual(re.findall(r"^Round .*?\| (Baseline|Candidate)", output, re.M),
                         ["Baseline", "Candidate", "Candidate", "Baseline"])
        self.assertRegex(output, r"(?m)^Failed\s+0\s+10\s+\+10")
        self.assertRegex(output, r"(?m)^Completed\s+20\s+20\s+\+0")
        overall = self.report_data(report)["rows"][0]
        for column in ["a", "b"]:
            samples = overall[column]["rounds"]
            self.assertEqual(len(samples), 2)
            self.assertAlmostEqual(overall[column]["summary"]["p95"], sum(x["p95"] for x in samples) / 2)

    def test_auto_compose_from_application_folder(self):
        (self.stack.parent / "Dockerfile").write_text("FROM scalebench-demo:local\n")
        (self.stack.parent / "openapi.json").write_text(Path("examples/http/openapi.json").read_text())
        self.stack.write_text(json.dumps({"services": {
            "web": {"image": "nginx:alpine", "ports": ["8080:80"],
                    "environment": {"API_URL": "http://api:8080/v1", "IGNORED": "http://external.invalid:9000"}},
            "api": {"build": "."},
            "cache": {"image": "redis:7-alpine", "ports": ["6379"]},
            "worker": {"image": "redis:7-alpine", "restart": "on-failure",
                       "command": ["sh", "-c", "if ! test -f /tmp/once; then touch /tmp/once; exit 1; fi; sleep 90"]},
        }}))
        result = subprocess.run([Path(BENCH).resolve(), "run"], cwd=self.stack.parent,
                                capture_output=True, text=True, timeout=120)
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, 0, output)
        self.assert_clean(output)
        self.assertIn("Readiness GET api:8080/ready", output)
        self.assertIn("Auto GET api:8080/items", output)
        self.assertNotIn("Auto GET api:8080/ready", output)
        self.assertIn("10 RPS for 5 s -> 50 RPS for 5 s -> 100 RPS for 5 s -> 200 RPS for 5 s", output)
        self.assertIn("Auto GET web:80/", output)
        self.assertNotIn("Auto GET cache", output)
        self.assertRegex(output, r"Container .*worker.*CPU avg/peak")
        self.assertNotIn("external.invalid", output)
        for service in ("web", "api"):
            self.assertIn(f"Service {service} | completed 900 | failed 0 | unsent 0", output)

    def test_auto_fetches_live_spec_and_checks_sample(self):
        site = self.stack.parent / "public"
        (site / "products").mkdir(parents=True)
        (site / "products/7").write_text("product")
        (site / "health").write_text("ok")
        (site / "swagger.json").write_text(json.dumps({
            "swagger": "2.0", "paths": {
                "/products/{id}": {"get": {"parameters": [
                    {"in": "path", "name": "id", "example": 7},
                    {"in": "query", "name": "page", "type": "integer", "required": True}]}},
                "/missing": {"get": {}}, "/health": {"get": {}}, "/products": {"post": {}}
            }
        }))
        self.stack.write_text(json.dumps({"services": {"api": {
            "image": "nginx:alpine", "expose": ["80"],
            "volumes": ["./public:/usr/share/nginx/html:ro"]}}}))
        output = self.check_run([BENCH, "run", "--compose", self.stack, "--duration", "1"], 0)
        self.assert_clean(output)
        self.assertIn("Readiness GET api:80/health", output)
        self.assertIn("Auto GET api:80/products/7?page=1", output)
        self.assertEqual(output.count("Auto GET "), 1)
        self.assertIn("Completed: 10  Successful: 10", output)

    def test_auto_health_only_is_not_a_benchmark(self):
        self.stack.write_text(json.dumps({"services": {"api": {
            "image": "scalebench-demo:local", "expose": ["8080"]}}}))
        output = self.check_run([BENCH, "run", "--compose", self.stack], 1)
        self.assert_clean(output)
        self.assertIn("No verified public GET routes", output)
        self.assertNotIn("Combined load", output)

    def test_auto_compose_labels_and_port_selection(self):
        self.stack.write_text(json.dumps({"services": {
            "catalog": {"image": "scalebench-demo:local", "expose": ["8080", "8000"],
                        "labels": {"scalebench.port": "8080", "scalebench.path": "/items"}},
            "internal": {"image": "nginx:alpine", "labels": {"scalebench.enabled": "false"}}
        }}))
        output = self.check_run([BENCH, "run", "--compose", self.stack, "--stages", "6:1,12:1"], 0)
        self.assert_clean(output)
        self.assertIn("Auto GET catalog:8080/items", output)
        self.assertNotIn("Auto GET internal", output)
        self.assertIn("Completed: 18  Successful: 18", output)

    def test_auto_compare_without_scenario(self):
        command = self.comparison()[:-2]
        report = self.stack.parent / "auto.html"
        output = self.check_run(command + ["--compose", "stack/compose.yaml", "--duration", "2",
                                           "--report", report], 0)
        self.assert_clean(output, 2)
        self.assertEqual(output.count("Readiness GET web:80/ready"), 2)
        self.assertEqual(output.count("Auto GET web:80/\n"), 2)
        self.assertNotIn("Auto GET web:80/ready", output)
        self.assertEqual(output.count("Auto GET static:80/"), 2)
        data = self.report_data(report)
        self.assertEqual([x["service"] for x in data["rows"]], ["", "static", "web"])
        self.assertEqual(data["rows"][0]["a"]["summary"]["completed"], 20)
        page = report.read_text(encoding="utf-8")
        self.assertIn('<html lang="en">', page)
        self.assertIn("Measured routes", page)
        self.assertIn("Add reports", page)
        self.assertEqual([r["path"] for r in data["routes"]], ["/", "/"])
        for route in data["routes"]:
            self.assertEqual(route["a"]["completed"], 10)
            self.assertEqual(route["b"]["completed"], 10)

    def test_auto_retries_failed_dependency_without_rebuilding(self):
        self.stack.write_text(json.dumps({"services": {
            "web": {"image": "nginx:alpine", "ports": ["80"],
                    "depends_on": {"cache": {"condition": "service_healthy"}}},
            "cache": {"image": "redis:7-alpine",
                      "command": ["sh", "-c", "if ! test -f /tmp/once; then touch /tmp/once; exit 1; fi; exec redis-server"],
                      "healthcheck": {"test": ["CMD", "redis-cli", "ping"], "interval": "1s", "retries": 10}}
        }}))
        output = self.check_run([BENCH, "run", "--compose", self.stack, "--duration", "1"], 0)
        self.assertIn("Retrying Compose startup after cache exited", output)
        self.assertEqual(output.count("Combined load"), 1)
        self.assert_clean(output)

    def test_auto_discovery_fails_before_start_for_no_http(self):
        self.stack.write_text(json.dumps({"services": {"db": {"image": "postgres", "ports": ["5432"]}}}))
        output = self.check_run([BENCH, "run", "--compose", self.stack], 1)
        self.assertIn("scalebench.port", output)
        self.assertNotIn("Compose project ", output)

    def test_stack_and_weighted_requests(self):
        output = self.check_run([BENCH, "run", "--compose", "examples/compose.yaml",
                                 "--config", "examples/compose.json", "--concurrency", "64", "--monitor"], 0)
        for service in ("web", "catalog", "cache"):
            self.assertRegex(output, rf"Container .*{service}.*CPU avg/peak .*RAM avg/peak")
        self.assertIn("HTTP pool: 64 slots (limit 64)", output)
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
        output = self.check_run(self.command() + ["--readiness-timeout", "5"], 1)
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
