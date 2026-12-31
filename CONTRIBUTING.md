# Contributing to ScaleBench

You can help by reproducing a bug, improving a traffic scenario, correcting documentation or changing the C++ code. A small fix can go straight to a pull request. For a new command, a change to the report format or a different way to calculate a metric, describe the use case in an [issue](https://github.com/ML642/ScaleBench/issues/new/choose) first so others can discuss compatibility.

Read the [code of conduct](CODE_OF_CONDUCT.md). For setup questions, see [support](SUPPORT.md). For a possible vulnerability, follow the [security policy](SECURITY.md) before sharing details.

Contributions to ScaleBench use the project's [MIT License](LICENSE). Submit only work you have the right to share under these terms.

## Find a starting point

| I want to work on | Start with | Useful check |
| --- | --- | --- |
| Commands and JSON scenarios | [Argument parser](src/Config/ArgumentParser.cpp), [scenario reader](src/Config/Scenario.cpp) | [Scenario tests](tests/ScenarioTest.cpp) |
| Request scheduling and weights | [Traffic plan](src/Workload/TrafficPlan.cpp) | [Traffic plan tests](tests/TrafficPlanTest.cpp) |
| Routing across replicas | [Strategy guide](docs/strategies.md) | [Strategy tests](tests/StrategyTest.cpp) |
| Git comparisons and Docker cleanup | [Comparison runner](src/Benchmark/Compare.cpp), [Compose project](src/Docker/Compose.cpp) | [Integration tests](tests/compose_integration.py) |
| Metrics and charts | [Report data](src/Metrics/ComparisonReport.cpp), [HTML template](src/Metrics/Comparison.html) | [Generate a fresh comparison](README.md#generate-your-first-chart) |

The [code map](docs/architecture.md) follows a request from the CLI to the results table.

## Prepare a branch

[Fork ScaleBench](https://github.com/ML642/ScaleBench/fork) and replace `YOUR-USERNAME` with your GitHub login. These commands create a branch from the current upstream `main`.

```sh
git clone https://github.com/YOUR-USERNAME/ScaleBench.git
cd ScaleBench
git remote add upstream https://github.com/ML642/ScaleBench.git
git fetch upstream
git switch --no-track -c fix-stage-counts upstream/main
```

Keep the change focused. Follow the style of the surrounding C++20 code. For a bug fix, add a test that reproduces the failure. When a flag, JSON field or metric changes, update the relevant [CLI documentation](docs/cli.md), examples and help text.

## Check your change

For documentation edits, verify links and try the commands you changed. For code changes, build from the repository root on Ubuntu or WSL. CTest runs without Docker.

```sh
sudo apt-get update
sudo apt-get install -y cmake g++ make git tar python3 googletest libcurl4-openssl-dev nlohmann-json3-dev
cmake -S . -B build/bench -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/usr/src/googletest
cmake --build build/bench -j2
ctest --test-dir build/bench --output-on-failure --no-tests=error
```

For changes to HTTP requests, Git comparisons or container management, use a local Docker Engine with [Compose support](docs/cli.md#compare-compose-stacks). The following commands build the sample API, exercise its request handlers and test multi-service routing, reports and cleanup.

```sh
docker build -t scalebench-demo:local examples/http
./build/bench/scalebench run --config examples/scenario.json
./build/bench/scalebench run --config examples/services.json
python3 tests/compose_integration.py ./build/bench/scalebench
```

For chart changes, rebuild the CLI because CMake embeds the HTML template. Open a freshly generated report offline, switch services and load stages, and compare the numbers with the CLI output. The [saved MapaBY report](docs/benchmarks/mapaby.html) is useful for testing import of an older file.

## Share reproducible results

If you claim a performance change, include the two commit IDs, the sanitized command and scenario, the number of rounds and the test environment. Keep the data and dependency versions consistent. Report completed, failed and unsent counts alongside throughput and latency. A lower P95 can coincide with fewer requests reaching the service.

For timing-sensitive tests, prefer assertions about request counts, ordering or cleanup over exact millisecond thresholds. Keep local builds and generated reports under `build/`. Check any shared output for credentials, private paths and personal data.

## Open a pull request

1. Review the diff, stage the intended files and run `git diff --cached --check`. Commit with a subject that explains the change, such as `Count missed requests in their scheduled stage`.
2. Push your branch with `git push -u origin HEAD` and open a pull request against `ML642/ScaleBench:main`. Link a related issue if one exists.
3. Explain the previous behavior, the new behavior and how you checked it. If you could not run a relevant test, say which one and why.
4. Review the [CI results](https://github.com/ML642/ScaleBench/actions/workflows/ci.yml) and address review comments on the same branch. Explain any compatibility trade-offs so reviewers can assess them.

## Review and credit

Anyone can review a pull request or try its reproduction steps on a disposable setup. Maintainers decide whether to merge after reviewing the change and its checks. Reviewers should flag any change to existing scenarios, exit codes, metric definitions or cleanup behavior. If a change breaks compatibility, explain how users can migrate.

GitHub lists [commit contributors](https://github.com/ML642/ScaleBench/graphs/contributors). You can also thank people who reproduced a bug, supplied a test case or reviewed a change in the pull request. Ask before sharing a person's name or contact details.
