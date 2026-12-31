# ScaleBench - HTTP Load Testing Across Git Versions

ScaleBench is a C++20 CLI that runs the same HTTP workload against two Git revisions of your application. It starts each Docker Compose stack with its dependencies, waits for readiness and cleans up after each run. Use `--report` to compare P95 and P99 latency, throughput, errors and unsent requests by service in an offline HTML report.

[Quick start](#quick-start) · [Test your project](#compare-your-own-project) · [Compare more versions](#compare-three-or-more-versions) · [CLI reference](docs/cli.md) · [Contributing](#contributing) · [CI status](https://github.com/ML642/ScaleBench/actions/workflows/ci.yml)

![Movie Reservation capacity with a 200 ms P95 limit. Commit eb8db45 confirmed 312 RPS and commit 1063452 confirmed 281 RPS.](docs/benchmarks/movie-reservation-capacity.svg)

Each bar shows the highest target that passed two five-second trials in one local capacity search per commit. The next tested rates, 343 and 312 RPS respectively, exceeded the P95 limit. [See every trial](docs/benchmarks/movie-reservation-capacity.csv).

[Try the Movie Reservation demo](https://ml642.github.io/ScaleBench/) · [Open the interactive report](https://ml642.github.io/ScaleBench/benchmarks/movie-reservation.html) · [More measurements from MapaBY](#mapaby-results)

## Quick start

For HTTP tests, build the CLI on **Ubuntu or WSL** with a local Docker Engine accessible from your terminal. Compose comparisons require `--wait`, `!reset` and `!override`. The [project Docker image](Dockerfile) packages the simulator and Nginx log importer only.

### Build the CLI

```sh
sudo apt-get update
sudo apt-get install -y cmake g++ make git tar libcurl4-openssl-dev nlohmann-json3-dev
git clone https://github.com/ML642/ScaleBench.git
cd ScaleBench

docker version
docker compose version
cmake -S . -B build/bench -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF
cmake --build build/bench -j2
./build/bench/scalebench --help
```

Check that the help lists `compare`. If it is missing, see [build troubleshooting](docs/cli.md#troubleshooting).

### Run from your application folder

Install the CLI once from the ScaleBench checkout. If your shell already includes `~/.local/bin` on its path, skip the export.

```sh
cmake --install build/bench --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
```

In the same terminal, change to your application folder. Use a trusted Compose stack with disposable data and its normal test environment variables.

```sh
scalebench run
```

ScaleBench starts the Compose stack and looks for public GET routes in OpenAPI or Swagger JSON and in local source files. It prints the routes that return 2xx. Readiness probes stay outside the measured workload. The default load is **10, 50, 100 and 200 RPS** for 5 seconds each, or 1,800 requests per version, with CPU and RAM monitoring. For a smaller run, use `scalebench run --rps 10 --duration 5`. At the end it removes the temporary project. For a nonstandard filename, use `scalebench run --compose infra/stack.yml`.

To [estimate sustainable throughput](docs/cli.md#capacity), run `scalebench capacity` from the same folder. It increases the load up to 1,000 RPS by default. Use `scalebench capacity --max-rps 100` for a smaller test. Each rate must pass twice.

Run this command from the same folder, then open `results.html` to compare the throughput (completed requests per second) and latency of two commits under the same load schedule.

```sh
scalebench compare HEAD~1 HEAD --compose --report results.html
```

To share the results in your README, copy the [Markdown table](docs/cli.md#markdown-table-for-your-readme) printed at the end of the comparison.

Automatic discovery skips services that answer only health checks. If only a homepage is available, the CLI warns before testing it. Check the printed routes and seed representative test data. A 2xx response can contain an empty result. Use [Compose labels](docs/cli.md#automatic-compose-setup) to pick an application route or [a scenario](docs/scenarios.md) for weighted requests, writes and authentication. Bind mounts and external resources can still touch shared data.

### Generate your first chart

Back in the ScaleBench checkout, try the [demo stack](examples/compose.yaml) with Nginx, a small Python API and Redis. The command below needs two local commits containing the demo. It uses the [same traffic plan](examples/compose.json) for both.

```sh
./build/bench/scalebench compare HEAD~1 HEAD --repo . \
  --compose examples/compose.yaml --config examples/compose.json \
  --project Demo --report build/reports/demo.html
```

Open **`build/reports/demo.html`** in a browser. Expect 60 requests to `web` and 40 to `catalog` per version. Redis starts as a dependency. Select a service and switch between 10 and 40 requests per second (RPS). If the demo code is identical in both commits, the timing differences show how much results can vary between runs.

## Compare your own project

Suppose your app lives in `../shop`. Both Git tags, `v1.0` and `v1.1`, contain a root `compose.yaml` that builds an `api` service from the checked-in source. Branches and commit IDs work too. ScaleBench reads committed files without switching branches or including local edits.

### 1. Define the traffic

Save this as **`traffic.json`** in the ScaleBench directory. Replace the service name, internal port and paths with values from your app. The readiness check must return HTTP 2xx.

```json
{
  "services": [
    {
      "name": "api",
      "port": 8080,
      "readiness_path": "/health",
      "endpoints": [
        { "path": "/products", "weight": 4 },
        { "path": "/categories", "weight": 1 }
      ]
    }
  ],
  "stages": [
    { "rps": 20, "duration": 10 },
    { "rps": 50, "duration": 10 }
  ]
}
```

The 4:1 weights split 700 scheduled requests into 560 for `/products` and 140 for `/categories`. To test a frontend as well, add its service and endpoints to the array. All targets share the scheduled rate and a pool of up to 32 simultaneous requests by default. Add `--concurrency 128` to the command below to raise that limit for both versions. Compose starts the other dependencies even when they receive no test requests.

### 2. Run both versions

```sh
./build/bench/scalebench compare v1.0 v1.1 --repo ../shop \
  --compose compose.yaml --config traffic.json --rounds 3 \
  --project Shop --report build/reports/shop-v1.0-v1.1.html
```

The first version is the baseline (A) and the second is the candidate (B). Three rounds run six fresh stacks in the order **AB, BA, AB**. ScaleBench discovers temporary loopback ports, probes each HTTP target and removes each test stack before starting the next.

| What changes between versions? | How to run the comparison |
| --- | --- |
| The whole stack | Use the command above. ScaleBench reads `compose.yaml` from each Git revision. Services with only an `image` tag keep using that image. |
| Only the API | Use `--compose ../shop/compose.yaml --service api` to keep one stack definition on disk and build the API from each revision’s root Dockerfile. |
| One standalone image | Replace `--compose`, `--config` and `--rounds` with `--port 8080 --endpoint /products --stages 20:10,50:10`. Each revision needs a root Dockerfile. |

Only build trusted revisions and use disposable data. Bind mounts and external resources can still point to shared files or databases. See [Compose setup and cleanup](docs/cli.md#compare-compose-stacks).

### Monitor containers and catch regressions in CI

```sh
./build/bench/scalebench compare v1.0 v1.1 --repo ../shop \
  --compose compose.yaml --config traffic.json --rounds 3 --monitor \
  --fail-on-p95-regression 10 --fail-on-throughput-regression 5 \
  --report build/reports/shop-ci.html
```

This command exits with code 1 if overall P95 grows by more than 10% or throughput drops by more than 5%. The HTML report includes the verdict and sampled CPU and memory usage for each container, including dependencies. [See how the checks work](docs/cli.md#regression-checks-in-ci).

## Compare three or more versions

Each `compare` command measures **one pair**. For the next release, reuse the project name and workload, then save a new file.

```sh
./build/bench/scalebench compare v1.1 v1.2 --repo ../shop \
  --compose compose.yaml --config traffic.json --rounds 3 \
  --project Shop --report build/reports/shop-v1.1-v1.2.html
```

1. Open either HTML file locally. Click **Add reports** in the upper right to load the other report.
2. Select a comparison, service and metric. Choose a load stage to see individual rounds. A positive P95 change means version B took longer at the 95th percentile.
3. Scroll to the history chart. It groups comparisons with the same project name, service, stage schedule, discovery mode, automatic route templates and concurrency limit. Keep the routes, data and test conditions consistent.

Use a different `--project` name for each application. The [report viewer](docs/cli.md#interactive-comparison-reports) can open several projects in one tab. Reloading the page clears the extra files from that view.

## MapaBY results

[Comparison chart](docs/benchmarks/mapaby.svg) · [Interactive report](docs/benchmarks/mapaby.html) · [Measurements by round (CSV)](docs/benchmarks/mapaby.csv)

We compared two MapaBY backend commits on a local Docker stack in WSL. The July build (`a2e3229`) and August build (`842b197`) used the same frontend, MongoDB 8 with 10,000 synthetic events and Redis 7. The traffic plan assigned 80% of requests to the API and 20% to the frontend. Each run spent four seconds at each target rate of 50, 100, 200 and 500 RPS.

| API and web combined | July | August |
| --- | ---: | ---: |
| Scheduled requests | 10,200 | 10,200 |
| Successful responses | 5,605 | 6,034 |
| Failed requests | 0 | 0 |
| Unsent requests | 4,595 | 4,166 |
| Share of plan served successfully | 54.95% | 59.16% |
| Mean latency | 122.63 ms | 103.97 ms |
| P95 latency | 358.65 ms | 375.47 ms |
| P99 latency | 539.52 ms | 614.66 ms |
| Throughput | 132.71 RPS | 126.25 RPS |

Counts are totals across three runs per version. Each latency and throughput value is the median of the three runs. P95 is the time within which 95% of completed requests finished. Unsent requests never started and contribute no latency samples.

**The August build served 429 more requests overall.** Its P95 was 28.7% lower at 200 RPS and 44.1% higher at 500 RPS. At 500 RPS, both versions served less than 37% of the plan. The load generator shared a machine with the services and allowed up to 32 requests in flight. Missed starts and variation between rounds make it hard to tell which version is faster overall.

A completed comparison with failed or unsent requests still writes its report and exits with code `1`. To fail CI on a slowdown, set a [regression threshold](docs/cli.md#regression-checks-in-ci). See [how to read counts and latency](docs/cli.md#read-the-counts-before-comparing-latency).

## Other workflows

| Goal | Start here |
| --- | --- |
| Test a single container | `./build/bench/scalebench run --image nginx:alpine --rps 100 --duration 3` |
| Send reads and writes to several services | [JSON scenarios, weights and readiness checks](docs/scenarios.md) |
| Turn an Nginx access log into a workload | [Import a traffic sample](docs/cli.md#import) |
| Compare routing strategies across replicas | [Load balancing and recommendations](docs/strategies.md) |
| Explore queues without Docker | [Run the simulator](docs/event-queue.md) |
| Run tests or extend ScaleBench | [Code map and test commands](docs/architecture.md) |

## Contributing

Reproduce a bug, improve a scenario or submit a change. The [contribution guide](CONTRIBUTING.md) explains how to set up a branch, choose tests and share benchmark results that others can reproduce.

ScaleBench is maintained by [@ML642](https://github.com/ML642). See the [contributors](https://github.com/ML642/ScaleBench/graphs/contributors) and [open issues](https://github.com/ML642/ScaleBench/issues).

[Get help](SUPPORT.md) · [Code of conduct](CODE_OF_CONDUCT.md) · [Report a vulnerability](SECURITY.md)

## License

ScaleBench is licensed under the [MIT License](LICENSE).
