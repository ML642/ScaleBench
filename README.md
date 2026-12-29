# ScaleBench

[JSON scenarios](docs/scenarios.md) · [CLI reference](docs/cli.md) · [Load balancing](docs/strategies.md) · [Code map](docs/architecture.md)

ScaleBench is a C++20 command-line tool for testing HTTP services on your machine. Give it Docker images, a Compose stack or two Git revisions. It starts the containers, sends HTTP requests at a fixed rate or in timed stages, reports latency and errors, then removes the containers.

| What do you want to find out? | Command |
| --- | --- |
| Can I test my API alongside its dependencies? | [Docker Compose](docs/scenarios.md#docker-compose) |
| How do several APIs handle a shared request rate? | [Multiple services](docs/scenarios.md#multiple-services) |
| Can my image serve 100 requests per second? | [`run`](docs/cli.md#run) |
| Did the last commit slow down this endpoint? | [`compare`](docs/cli.md#compare) |
| How did latency change across services and Git versions? | [Compose comparison and charts](docs/cli.md#compare-compose-stacks) |
| Which routing strategy works best for this workload? | [`optimize`](docs/strategies.md) |
| How do queues affect latency? | [`simulate`](docs/event-queue.md) |

## First run on Ubuntu or WSL

Open a terminal in the ScaleBench checkout. For real HTTP tests you need a local Docker Engine accessible from that terminal. Use images and Git revisions you trust. The commands below run the CLI on the host.

```sh
docker version
sudo apt-get update
sudo apt-get install -y cmake g++ make git googletest libcurl4-openssl-dev nlohmann-json3-dev
cmake -S . -B build/bench -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/usr/src/googletest
cmake --build build/bench -j2
./build/bench/scalebench --help
```

Check that the help lists all five commands. If `run` is missing, see [build troubleshooting](docs/cli.md#troubleshooting).

Start with a disposable Nginx container.

```sh
./build/bench/scalebench run --image nginx:alpine --rps 100 --duration 3
```

The first run may download the image. A sample report from a local run looks like this.

```text
Completed: 300  Successful: 300  Failed: 0  Unsent: 0
Throughput: 99.98 RPS
Average: 0.51 ms  P95: 0.79 ms  P99: 1.22 ms
```

Check the counts first. Here, all 300 scheduled requests received a successful response. P95 means at least 95% of the measured requests finished in 0.79 ms or less. Timings depend on your machine. To test your own image, replace `nginx:alpine` and set `--port` to the port **inside** the container.

## Mix endpoints and change the request rate

```sh
./build/bench/scalebench run --image nginx:alpine \
  --endpoint / --endpoint /index.html --endpoint-weights 7,3 \
  --stages 10:2,40:2
```

This schedules 20 requests in the first two seconds and 80 in the next two. Of those 100 requests, 70 go to `/` and 30 to `/index.html`. The report shows failures and P95 for each path. The same [traffic options](docs/cli.md#mix-endpoints-and-schedule-traffic) work with `compare` and `optimize`.

## Recreate traffic from an Nginx log

```sh
./build/bench/scalebench import nginx examples/nginx.log > build/traffic.json
./build/bench/scalebench run --image nginx:alpine --config build/traffic.json
```

[Import](docs/cli.md#import) derives a per-second rate and overall endpoint weights from a short log sample. It keeps GET requests by default. Review paths for sensitive data before sharing the file.

## Test reads and writes together

Build the example service and run a [JSON scenario](docs/scenarios.md) against it.

```sh
docker build -t scalebench-demo:local examples/http
./build/bench/scalebench run --config examples/scenario.json
```

The service checks the method, path, headers and body. Expect 60 GET requests and 10 each of POST, PUT, PATCH and DELETE. The service discards writes.

## Test a Docker Compose stack

Use the Docker Compose plugin with support for `--wait` and [`!override`](https://docs.docker.com/reference/compose-file/merge/#replace-value). Run this example from the checkout.

```sh
docker build -t scalebench-demo:local examples/http
./build/bench/scalebench run --compose examples/compose.yaml --config examples/compose.json
```

The [stack](examples/compose.yaml) starts Redis, the example API and Nginx. The [scenario](examples/compose.json) sends 60 requests to `web` and 40 to `catalog`. Redis is a dependency and receives no HTTP traffic. ScaleBench discovers temporary loopback ports and takes down the test project afterwards. See [Compose scenarios](docs/scenarios.md#docker-compose) for port selection, readiness and data handling.

## Compare the last two commits of your API

Suppose your API lives in `../my-api`, builds with a root Dockerfile and serves `GET /products` on port 8080. Both commits must start with the same settings.

```sh
./build/bench/scalebench compare HEAD~1 HEAD --repo ../my-api \
  --port 8080 --endpoint /products --rps 50 --duration 10
```

ScaleBench builds both committed snapshots without switching branches. A positive latency delta means the second version took longer. [Try a self-contained example](docs/cli.md#try-compare-without-an-api-repository) if you don't have an API handy.

## Compare Compose stacks and chart the results

If both revisions of your application include a Compose file, supply its repository-relative path. Keep the [traffic scenario](examples/compose.json) on disk so both versions receive the same requests. Match the service names and endpoints to your application.

```sh
./build/bench/scalebench compare HEAD~1 HEAD --repo ../my-app \
  --compose compose.yaml --config traffic.json --rounds 3 \
  --project my-app --report build/my-app.html
```

Open the HTML file locally to compare latency, throughput, failures and unsent requests by service, load stage and round. Add other saved reports in the browser to see more versions. For a fixed database and frontend with only the API built from Git, use [`--service api`](docs/cli.md#compare-compose-stacks).

## Compare two routing strategies

```sh
./build/bench/scalebench optimize --image nginx:alpine --replicas 3 \
  --strategies rr,least --rounds 3 --rps 120 --duration 5
```

This schedules 30 seconds of traffic. The three replicas share 120 RPS. A fast server can finish each request before the next arrives, leaving little evidence to distinguish the strategies. [How recommendations work](docs/strategies.md#how-to-read-the-result).

## Try the simulator with Docker alone

```sh
docker build -t scalebench:sim .
docker run --rm scalebench:sim | tail -9
```

The project Dockerfile packages the simulator and log importer. By default it runs a fixed workload in virtual time and exits. To benchmark a service, use the host CLI and pass the **service image** to `--image`.

## Development

```sh
ctest --test-dir build/bench --output-on-failure
```

Start with the [code map](docs/architecture.md) to trace a request or add a strategy. For common errors and exit codes, see the [CLI reference](docs/cli.md).
