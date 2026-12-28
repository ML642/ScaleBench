# ScaleBench

ScaleBench includes a C++20 discrete-event simulator and a Linux CLI that measures HTTP GET requests against a temporary Docker container.

## Benchmark a local Docker image

Use Linux or WSL with the Docker CLI connected to a local Linux engine. Only run trusted images. The CLI starts the image with its default command and configuration. It does not mount host files or pass credentials to the container.

On Ubuntu, install the build dependencies and run the CLI from the host:

```sh
sudo apt-get install g++ make cmake googletest libcurl4-openssl-dev
cmake -S . -B build/bench -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/usr/src/googletest
cmake --build build/bench --target scalebench -j2
./build/bench/scalebench run --image nginx:alpine --port 80 --endpoint / --rps 100 --duration 3
```

Docker pulls missing images automatically. The application must listen on the container network interface. Each run publishes the container port on a random loopback port and limits the container to one CPU, 256 MiB and 128 processes. The CLI removes the container after the run.

| Option | Default | Meaning |
| --- | --- | --- |
| `--image` | required | Trusted Docker image reference |
| `--port` | 80 | Container HTTP port |
| `--endpoint` | / | GET path, optionally with a query string |
| `--rps` | 10 | Target requests per second, 1–1000 |
| `--duration` | 5 | Request scheduling window in seconds, 1–300 |

Readiness probes use the same path for up to about 15 seconds and require a 2xx response. They are excluded from the report. The benchmark uses up to 32 concurrent requests and a two-second timeout. It does not follow redirects. Latency and throughput include failed attempts and the time to finish outstanding requests. Unsent counts scheduled requests that could not start before the deadline. Failures or unsent requests produce a nonzero exit code.

## Compare load balancing strategies

```sh
./build/bench/scalebench optimize --image nginx:alpine --replicas 3 --rps 150 --duration 5 --rounds 3
```

ScaleBench routes GET requests directly to 2–16 local replicas (default 3). The RPS and 32 in-flight slots are shared across replicas. Use stateless, disposable targets. The same containers stay up throughout the experiment, so caches and application state persist. No production proxy configuration is changed.

Each round runs the selected strategies sequentially, rotating the starting strategy. Each trial starts a fresh HTTP pool and checks each replica before timing. By default the six unweighted strategies run, so the example schedules 90 seconds of traffic plus setup and drain time.

| CLI key | Strategy | How it chooses a replica |
| --- | --- | --- |
| `rr` | Round Robin | Visit replicas in launch order. |
| `least` | Least Requests | Pick the smallest in-flight count, rotating ties. |
| `p2c` | Power of Two | Sample two distinct replicas and pick the less busy one. |
| `random` | Random | Pick uniformly for each request. |
| `shuffle` | Shuffle | Visit every replica once in a new random order per cycle. |
| `ewma` | Latency EWMA | Minimize smoothed response time multiplied by the in-flight count plus one. |
| `wrr` | Smooth Weighted Round Robin | Spread requests over time in proportion to weights. |
| `wleast` | Weighted Least Requests | Minimize `in_flight / weight` and use smooth weighted rotation among ties. |

Use `--strategies` with at least two distinct keys to focus a comparison. Supply one integer weight (1–1000) per replica in launch order. Weights only change routing, not CPU or memory limits. Passing weights without a strategy list runs all eight strategies.

```sh
./build/bench/scalebench optimize --image nginx:alpine --replicas 3 \
  --strategies rr,ewma,wrr,wleast --weights 3,2,1 --rps 120 --duration 5
```

EWMA samples each replica first, then uses 20% of the latest successful latency and 80% of the previous estimate. Every 16th subsequent request probes a rotating replica so slower instances can recover. Randomized policies use a reproducible seed per round.

Each line gives the counts sent to each replica in launch order. Overlapping counts requests dispatched while another was in flight. Failed or unsent requests disqualify a strategy. If all three are disqualified the command fails. A single surviving strategy is identified separately.

For a P95 recommendation, run at least 3 rounds (default 3, maximum 9). At least one eligible strategy must complete 100 or more requests with 10% or more overlapping in a majority of rounds. The winner must beat every eligible alternative in a majority of rounds and have a median P95 more than 5% lower. These are practical heuristics for this workload, not statistical guarantees. Short tests on a fast local server often yield no recommendation.

## Compare two Git revisions

Run the host CLI against a trusted local Git repository containing an HTTP app with a Dockerfile at its root. With the CLI on your PATH, run this inside the application repo.

```sh
scalebench compare HEAD~1 HEAD --port 8080 --endpoint /health --rps 100 --duration 10
```

Or point to a separate checkout from the ScaleBench directory.

```sh
./build/bench/scalebench compare main feature --repo ../my-api --port 8080
```

Use two distinct local commits, tags, or branches. ScaleBench resolves both refs once, builds both snapshots with Git archive and Docker, then measures the baseline and candidate sequentially. There is no checkout or fetch. Uncommitted files, Git metadata and submodule contents are excluded. Both snapshots must start with the same port and GET path, without extra services or secrets. Only compare revisions whose build and runtime code you trust.

Delta is candidate minus baseline in the displayed units. A positive P95 delta means slower responses. Each version runs once, so repeat measurements before drawing conclusions. A nonzero exit indicates failed or unsent requests, an interruption, or a setup error. A latency increase alone does not fail the command. Test containers and temporary image tags are removed after the comparison. Docker build cache may remain.

## Simulator and tests

The single executable defaults to `simulate`. Linux builds with libcurl 7.66 or newer also provide `run`, `compare` and `optimize`. The Dockerfile builds the simulation-only configuration.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/scalebench simulate
```

See [docs/event-queue.md](docs/event-queue.md) for event ordering.
