# Getting help with ScaleBench

| What happened? | First check |
| --- | --- |
| The CLI has no `run` or `compare` command | Check the [Linux or WSL build](README.md#build-the-cli) and [libcurl troubleshooting](docs/cli.md#troubleshooting). |
| A service never becomes ready | Check the [Compose service name, internal port and HTTP probe](docs/scenarios.md#docker-compose). The probe needs a 2xx response. |
| Two commits appear to serve identical code | Check the [Git build context](docs/cli.md#compare-compose-stacks). A fixed image tag or a bind mount over the code can hide a change. |
| P95 improved but throughput fell | Compare [completed, failed and unsent counts](docs/cli.md#read-the-counts-before-comparing-latency) at the same load stage. |
| A comparison produced HTML and returned exit code 1 | Check for failed or unsent requests in the [comparison report](docs/cli.md#interactive-comparison-reports). |

## Ask for help

Search [existing issues](https://github.com/ML642/ScaleBench/issues) for the error or command. If you still need help, [open an issue](https://github.com/ML642/ScaleBench/issues/new/choose). Use the bug form for unexpected behavior, the feature form for a new capability or a blank issue for a usage question.

Include the ScaleBench commit (`git rev-parse --short HEAD` from the ScaleBench directory), your platform, the command you ran and what you expected. A short reproduction using a [sample scenario](examples/compose.json) is especially helpful.

Issues are public. Remove secrets and personal information from logs, paths and examples. For sensitive findings, follow the [security policy](SECURITY.md). For conduct concerns, see [how to report an incident](CODE_OF_CONDUCT.md#reporting-a-concern).
