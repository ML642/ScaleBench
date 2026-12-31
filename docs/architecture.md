# Where to start in the code

[CLI](cli.md) · [Simulation timeline](event-queue.md) · [Strategy guide](strategies.md)

Start at [main.cpp](../src/main.cpp). It passes arguments to [ArgumentParser](../src/Config/ArgumentParser.cpp), which returns [Options](../src/Config/Options.hpp). With `--config`, [Scenario](../src/Config/Scenario.cpp) validates the JSON and builds the endpoint list, readiness probe and traffic stages. No arguments means simulation. The [CMake configuration](../CMakeLists.txt) enables the three HTTP commands on Linux when it finds libcurl.

## Trace one real request

1. [BenchmarkRunner](../src/Benchmark/BenchmarkRunner.cpp) creates a [Container](../src/Docker/Container.cpp) and asks Docker for its published loopback port.
2. `run_trial` checks readiness, starts a monotonic clock and schedules each request relative to the trial start. [TrafficPlan](../src/Workload/TrafficPlan.cpp) assigns an endpoint index, offset and stage deadline to each request. The runner skips missed starts at stage boundaries.
3. A [strategy](../src/LoadBalancer/Strategy.cpp) chooses a replica using the current in-flight counts. [HttpClient](../src/Http/HttpClient.cpp) associates the transfer with that replica and endpoint through libcurl's private data.
4. When a transfer finishes, the runner decrements the correct counter even on failure. Successful responses also feed latency observations back to the strategy.
5. [BenchmarkReport](../src/Metrics/BenchmarkReport.cpp) records timings in milliseconds and computes the result after the pool drains. The container owner removes the container on normal completion and attempts cleanup on exceptions.

With [multiple images](scenarios.md#multiple-services), `run` starts one container per service on a shared temporary Docker network. With [Docker Compose](scenarios.md#docker-compose), [ComposeProject](../src/Docker/Compose.cpp) reads the resolved configuration, overrides host ports over stdin, starts the stack and discovers replicas from `compose ps`. The project owns cleanup from the start of `up`, including partial failures.

In [automatic mode](cli.md#automatic-compose-setup), the first stack supplies the target list and ports from Compose metadata. [RouteDiscovery](../src/Config/RouteDiscovery.cpp) extracts GET candidates from a JSON API description or local source declarations. HTTP probes validate candidates before measurement. Targets without usable routes are dropped from the workload and their containers remain in monitoring. The same service order, ports, paths and weights carry over to later comparisons. If a service has a restart policy, the runner watches Compose states and container start times before load so a restarting worker has time to settle.

Each endpoint and [HTTP target](../src/Http/Target.hpp) carries a service index. The runner rotates requests across that service's replicas and aggregates timings by service. All services share the same schedule and HTTP pool.

For a single image, `run` gives this loop one target. [Optimize](../src/Benchmark/Optimize.cpp) gives it several and starts a fresh trial for each strategy. [Compare](../src/Benchmark/Compare.cpp) resolves both Git revisions once. [Repository](../src/Git/Repository.cpp) produces Git archives. [Image](../src/Docker/Image.cpp) owns single-image builds. For Compose comparisons a snapshot directory outlives the project, including cleanup. [Command](../src/System/Command.cpp) starts Git, tar and Docker with argument arrays through POSIX spawn.

The client retains the scheduled stage index on each HTTP handle. Comparison trials aggregate completed requests by stage and service. The CLI and the [offline HTML report](../src/Metrics/ComparisonReport.cpp) share the same summary and per-round data. CMake embeds [the page](../src/Metrics/Comparison.html) in the executable.

[Monitor](../src/Docker/Monitor.cpp) takes Docker snapshots in a worker thread during each monitored trial. [Regression checks](../src/Metrics/Regression.hpp) evaluate the overall comparison summary before the optional report is written. Both single-image and Compose comparisons use the same checks.

## What the simulator shares

[SimulationRunner](../src/Simulation/SimulationRunner.cpp) uses the same strategy interface but advances a virtual clock. [LoadBalancer](../src/LoadBalancer/LoadBalancer.cpp) counts both queued and running requests. [Service](../src/Service/Service.cpp) processes each queue in arrival order. [MetricsCollector](../src/Metrics/MetricsCollector.cpp) measures virtual time from arrival to completion. The simulator does not call Docker or libcurl.

## Add a strategy

1. Add an enum value in [Strategy.hpp](../src/LoadBalancer/Strategy.hpp). Implement `choose` and register the factory case in [Strategy.cpp](../src/LoadBalancer/Strategy.cpp). Return an index into the supplied span.
2. Add the CLI key and display name to the catalog in [Optimize.cpp](../src/Benchmark/Optimize.cpp). Mark the entry weighted if it requires weights. Update the help in [main.cpp](../src/main.cpp) and the [policy table](strategies.md).
3. Add a deterministic test to [StrategyTest.cpp](../tests/StrategyTest.cpp). Cover ties and uneven load. For randomized policies supply a fixed seed.

```sh
sudo apt-get install -y googletest
cmake -S . -B build/bench -DBUILD_TESTING=ON -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/usr/src/googletest
cmake --build build/bench -j2
ctest --test-dir build/bench -R Strategy --output-on-failure
ctest --test-dir build/bench --output-on-failure
```

CTest runs without Docker. To exercise Compose routing and cleanup against a local Docker Engine, build the example API and run the integration suite.

```sh
docker build -t scalebench-demo:local examples/http
python3 tests/compose_integration.py ./build/bench/scalebench
```

## What CI checks

[ci.yml](../.github/workflows/ci.yml) builds and tests the project on Ubuntu for pull requests and pushes to main. It then calls [deploy.yml](../.github/workflows/deploy.yml), which builds the [simulator image](../Dockerfile) and checks that the simulation completes requests. On pushes to main, the workflow publishes the image to GHCR under the commit SHA and `latest`.


## Log import

[NginxImport](../src/Config/NginxImport.cpp) counts requests by UTC second and by method and path. It combines consecutive seconds with equal rates into stages and validates the resulting JSON with the scenario parser. Import runs locally without Docker or libcurl.
