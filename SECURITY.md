# Security policy

## Reporting a vulnerability

Keep vulnerability details private. Avoid posting them in an issue, pull request, public branch or CI log.

1. Open the [ScaleBench security page](https://github.com/ML642/ScaleBench/security). If **Report a vulnerability** is available, use it to contact the maintainers privately.
2. If the private form is unavailable, [request a private contact](https://github.com/ML642/ScaleBench/issues/new?title=Private%20security%20contact). This request is public. Ask only how to reach a maintainer privately and wait for a private channel before sharing any findings.

See [GitHub's private reporting guide](https://docs.github.com/en/code-security/how-tos/report-and-fix-vulnerabilities/report-privately) for details.

## What to share privately

- The affected ScaleBench commit, command and platform, including Docker and Compose versions when relevant.
- The expected behavior, what happened and which data or resources could be affected.
- A minimal example using synthetic data and systems you control. Replace real credentials, private URLs and identifying information with placeholders.

Examples include secrets appearing in a report, unexpected access to files outside a Git snapshot or cleanup affecting unrelated Docker resources. A slow endpoint or a missed request without a security impact belongs in a [regular bug report](SUPPORT.md).

## Running benchmarks safely

Use trusted Git revisions and images. Review Dockerfiles, Compose mounts and external dependencies before starting a stack. Use a disposable dataset and only send traffic to services you have permission to test.

Check generated scenarios, reports and terminal output before sharing. Imported paths can contain identifiers. If a credential was exposed, revoke or rotate it promptly and keep the replacement out of the report.
