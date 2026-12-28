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

The single executable defaults to `simulate`. Linux builds with libcurl 7.66 or newer also provide `run` and `compare`. The Dockerfile builds the simulation-only configuration.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/scalebench simulate
```

See [docs/event-queue.md](docs/event-queue.md) for event ordering.
