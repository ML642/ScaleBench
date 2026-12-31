# ScaleBench CLI

[Build instructions](../README.md) · [Strategy guide](strategies.md) · [JSON scenarios](scenarios.md)

Run these examples from the ScaleBench checkout. The shell variable below keeps the examples short.

```sh
bench="$PWD/build/bench/scalebench"
"$bench" --help
```

## Import

Convert a local Nginx common or combined access log into a [JSON scenario](scenarios.md). Import reads a file or standard input (`-`) and prints JSON to standard output. Diagnostics go to standard error. Docker is only needed when you run the scenario.

```sh
"$bench" import nginx examples/nginx.log > build/traffic.json
cat build/traffic.json
"$bench" run --image nginx:alpine --config build/traffic.json
```

The example keeps five GETs, skips one POST and produces rates of 2, 2, 0 and 1 requests per second. The three requests to `/` and two to `/index.html` set the weights. ScaleBench mixes endpoints across the entire run. The original order and per-second mix can change. Log timestamps reflect when Nginx logged requests, which can differ from arrival times.

For a service on port 8080 with its own readiness probe, you can also include writes.

```sh
"$bench" import nginx examples/nginx.log --include-writes --port 8080 \
  --readiness-path /ready > build/mixed.json
```

- Import counts all response statuses. By default it keeps GET. The flag adds POST, PUT, PATCH and DELETE. Other methods are skipped. A write-only scenario needs a GET readiness path.
- Review paths before replay. IDs and tokens embedded in paths remain visible. Query strings, client addresses, users and referrers are omitted. Supply test bodies and headers yourself. Use disposable data.
- The window runs from the first to last retained second, including pauses. Select up to 300 seconds, 1000 requests per second and 256 distinct method/path pairs. For larger samples, filter the log first. Normalize dynamic IDs to representative test IDs if necessary.
- Weights equal request counts until one route exceeds 1000 requests. Larger counts are scaled proportionally and rounded, with a minimum weight of 1. The CLI reports this adjustment.
- Pass the output to `run`, `compare` or `optimize`. Specify the local image with `--image` for `run` and `optimize`. For `compare`, Git revisions supply the images.

## Run

```sh
"$bench" run --image nginx:alpine --port 80 --endpoint / --rps 100 --duration 3
```

When running an image directly, ScaleBench uses its default startup command. Docker pulls the image if it is missing. Each container gets a limit of 1 CPU, 256 MiB of memory and 128 processes. Docker publishes its HTTP port on a free port on `127.0.0.1`. The app inside the container should listen on `0.0.0.0`.

For a [Docker Compose stack](scenarios.md#docker-compose), use automatic discovery or pass a JSON scenario with a `services` array. Omit `--image`.

```sh
"$bench" run --compose examples/compose.yaml --config examples/compose.json --concurrency 64
```

### Automatic Compose setup

With ScaleBench installed, run `scalebench run` from your app folder. For a Git comparison, use `scalebench compare HEAD~1 HEAD --compose --report results.html`. The CLI looks for `compose.yaml`, `compose.yml`, `docker-compose.yaml` or `docker-compose.yml`, in that order. With `compare` it searches each commit's root. Pass `--compose FILE` to select a different path. In comparison mode, omitting `--compose` still selects a standalone Dockerfile.

1. Supply the environment variables your app normally requires. Use disposable data. Compose resolves the services and their environment. Automatic mode builds the project with temporary names and loopback ports. If Compose fails because a dependency exited with an error, ScaleBench retries startup up to twice in the same project without rebuilding or recreating containers. Jobs required to complete successfully do not trigger retries. No measured traffic is replayed. External resources and bind mounts still point to the locations specified by the application.
2. ScaleBench identifies HTTP ports from internal `http://service:port` references, `HTTP_PORT`, `PORT`, `SERVER_PORT`, a single TCP port in `ports` or `expose`, or port 80 for an unconfigured nginx or httpd image. It skips common databases, brokers and services with no identifiable HTTP port. Review the printed list.
3. For each target it tries GET requests to `/`, `/health`, `/ready`, `/healthz`, `/api/health` and `/actuator/health` until one returns 2xx. Only the temporary local port is contacted. If no path succeeds, specify one with labels. In comparisons the baseline determines the ports, service names and paths for both versions.
4. Requests are split equally across selected services. The default is 10 RPS for 5 seconds, with resource monitoring. Override the schedule with `--rps 50 --duration 20` or `--stages 10:5,50:10`. A successful health check measures availability. It does not exercise login, booking or other business logic.

Optional labels in your Compose file take precedence over port and path detection. Choose a repeatable, read-only path. Paths appear in terminal output.

```yaml
services:
  api:
    image: my-api:local
    labels:
      scalebench.port: "8080"
      scalebench.path: "/products"
  admin:
    image: my-admin:local
    labels:
      scalebench.enabled: "false"
```

Pass `--config FILE` to replace discovery with an explicit scenario. This also restores opt-in monitoring. Use `run` to test the current stack without Git.

### Shared HTTP options

| Flag | Default | Accepted values |
| --- | --- | --- |
| `--image` | Required for direct image runs unless supplied in JSON | Docker image name, optionally with a tag or digest |
| `--port` | `80` | Container TCP port, 1–65535 |
| `--endpoint` | `/` | GET path beginning with `/`. Quote query strings, e.g. `'/items?page=1&size=10'` |
| `--rps` | `10` | 1–1000 scheduled starts per second across all replicas |
| `--readiness-timeout` | 90 s for Compose, 15 s otherwise | 1–600 seconds for readiness waits, excluding builds |
| `--monitor` | On in automatic Compose mode | Sample CPU and RAM for the containers in each trial |
| `--concurrency` | `32` | 1–4096 simultaneous requests across all services and replicas. Works with `--config` |
| `--duration` | `5` | 1–300 whole seconds per trial. Use `10`, without a unit suffix |

Choose an endpoint you can call repeatedly. Use [JSON scenarios](scenarios.md) with `--config FILE` for custom methods, headers and bodies. The client sends plain HTTP requests, does not follow redirects and accepts only 2xx responses. Use Compose to configure volumes, environment variables and a test database.

### Mix endpoints and schedule traffic

Repeat `--endpoint` for distinct GET paths. All three HTTP commands accept these options.

```sh
"$bench" run --image nginx:alpine \
  --endpoint / --endpoint /index.html --endpoint '/?page=2' \
  --endpoint-weights 6,3,1 --stages 10:2,0:1,40:2
```

- Each `RPS:seconds` stage sets the total rate across all paths and replicas. This example schedules 20 requests, a one-second pause, then 80 requests. A pause stops new starts while outstanding requests can still finish. Throughput includes pauses.
- Use `--stages` instead of `--rps` and `--duration`. Rates are 0–1000, durations are positive whole seconds and the full plan is at most 300 seconds. At least one stage must send traffic. Requests that miss the end of their stage count as unsent.
- Paths receive equal shares by default. Use one relative integer weight (1–1000) per path in argument order. Here the planned split is 60, 30 and 10 requests. Small samples may round to zero for a low-weight path. `--weights` still controls replica routing in `optimize`.
- ScaleBench assigns weighted counts and shuffles each second's paths with a fixed seed before timing. Each version or policy starts with the same plan. If the pool falls behind, the actual counts may differ.
- The first path is the readiness probe for every replica. Failures on other paths appear in the report. The output includes query strings, so keep secrets out of the URLs.

### Container monitoring

Add `--monitor` to `run`, `compare` or `optimize`. After readiness, a background thread runs `docker stats --no-stream` for the trial's containers, including running Compose dependencies. The command uses GNU `timeout` from coreutils to bound slow snapshots. It stops accepting samples when the load and final transfers finish. Waiting for the last command to exit is excluded from throughput.

For each container, the CLI prints the sample count, mean and highest observed CPU percentage and RAM usage in MiB. CPU can exceed 100% on multiple cores. Memory uses the Docker CLI's usage figure. Samples are snapshots. They can miss brief peaks, and their frequency depends on Docker and host load. For more samples, run at least 10 seconds per trial. Monitoring itself consumes host resources. Use the same settings for each version.

`compare --monitor --report FILE.html` includes container names and statistics by version and round for the entire trial. A missing sample produces a warning and does not change the HTTP verdict. Check for missing data before drawing conclusions.

### Where the time goes

1. Docker starts the container. Pulling or building an image can take longer than the actual test.
2. Before timing, ScaleBench probes the first GET endpoint or the configured `readiness_path` on each replica until it gets a 2xx response. It retries about every 200 ms up to the per-replica readiness timeout. For stacks with restart policies, ScaleBench also checks container states before starting the probes. These requests appear in server logs but stay out of the report.
3. The client schedules requests for the specified duration. The pool has one slot per planned request up to the `--concurrency` limit (default 32). Increasing the limit allows more requests in flight without changing the scheduled RPS. Each request has a two-second timeout.
4. At the deadline the client stops starting requests, waits for outstanding transfers, prints results and cleans up. For `optimize`, containers stay up between trials.

### Read the counts before comparing latency

Suppose you request 50 RPS for 10 seconds. That gives 500 scheduled requests.

```text
Completed: 490  Successful: 483  Failed: 7  Unsent: 10
```

Here, 490 transfers finished. Seven of those failed, and ten never started. Do not add `Failed` to `Completed` a second time.

| Field | Calculation |
| --- | --- |
| Completed | All finished transfers, including timeouts and HTTP errors |
| Successful | Completed transfers with a 2xx response and no transport error |
| Failed | Completed minus successful |
| Unsent | Scheduled minus completed after the pool drains |
| Throughput | Completed divided by elapsed seconds, including the final drain |
| Average, P95, P99 | Elapsed milliseconds for all completed transfers. Percentiles use nearest rank |

A quick HTTP 500 can lower the average. Check failures and unsent requests before treating a smaller latency as an improvement. If `Unsent` is high, try a lower RPS and check CPU usage and try a higher `--concurrency` value.

## Compare

```sh
"$bench" compare main feature --repo ../my-api --port 8080 --endpoint /products
```

The first revision is the baseline. The second is the candidate. `--repo` defaults to the current directory. Use the root of a local Git checkout. Branches, tags and commit IDs must resolve locally to two different commits.

Without Compose, ScaleBench resolves the revisions once, feeds a Git archive of each to Docker and builds both images before measuring. It runs the baseline first and the candidate second, once each. The checkout stays on its current branch. Uncommitted files, Git metadata and submodule contents are absent from the archives. Both versions need a root Dockerfile and an endpoint that works with the same port and path. Only build revisions you trust.

**Delta = candidate − baseline.** If P95 goes from 40 ms to 55 ms, the table shows +15 ms. A positive throughput delta means more transfers finished per second. Repeat a comparison before attributing a small change to code. Background tasks, caches and CPU contention can affect the measurements.

### Compare Compose stacks

Use a local Git repository, `tar`, Docker Engine and Docker Compose with support for `--wait`, `!reset` and `!override`. Pick one of two ways to supply the stack.

**Version the entire stack.** Use a path relative to the repository root. ScaleBench unpacks each Git archive into a private directory. Compose reads that revision's file and builds its services. Point `build` at the code you want to measure. A service specified only by an image tag continues to use that image.

```sh
"$bench" compare v1 v2 --repo ../my-app --compose infra/compose.yaml \
  --config traffic.json --rounds 3 --project my-app --report build/v1-v2.html
```

**Keep the stack fixed and replace one service.** Add `--service api` to read a Compose file from disk and build the named service from the root Dockerfile of each commit. Its image and build settings are replaced. Its environment, command, mounts, networks and dependencies come from the supplied file. Other services retain their own source definitions. A gateway can receive the traffic even when the changed service has no HTTP endpoint.

```sh
"$bench" compare HEAD~1 HEAD --repo ../my-api --compose ./test-stack.yaml \
  --service api --config traffic.json --project my-api --report build/api.html
```

Without `--config`, both modes use [automatic discovery](#automatic-compose-setup). If supplied, the scenario is read once from the caller's filesystem. Use the [Compose scenario format](scenarios.md#docker-compose) with identical service names across both stacks. Use `--rounds 1` through `--rounds 9` for Compose comparisons. The default is one pair. Successive rounds alternate the starting revision. Each run gets a new Compose project, temporary build tags, loopback ports and project-specific names for managed networks and volumes. ScaleBench waits for readiness, runs the same traffic plan, then removes the project's containers, managed volumes, networks and local build images before continuing.

Use disposable data. External resources, bind mounts, inherited environment variables and mutable image tags can still affect both versions. Pin dependencies and initialize a known dataset. Keep production credentials and data out of the stack. A bind mount over a service's code can hide the Git build.

### Interactive comparison reports

Add `--report FILE.html` to either form of `compare`. The output is a standalone HTML file with Russian controls. `--project NAME` sets its display name and defaults to the repository folder name. Choose a separate filename for each comparison. The report contains commit IDs, project and service names, timing settings and metrics. It omits HTTP paths, bodies, headers and the resolved Compose environment.

- Switch between all services and one service. Select a metric or a card to chart P95, P99, average latency, throughput, completion counts, errors, unsent requests or the percentage of planned requests that succeeded.
- For staged traffic, select a load level to inspect each round. Each transfer stays with its scheduled stage, including responses that finish later. Stage RPS uses the scheduled stage duration. The overall rate includes the final drain.
- Counts are summed across rounds. Rates and latency statistics use the median of the individual rounds. Latencies exclude rounds with no completed requests. The delta is candidate minus baseline. A zero baseline has no relative change.
- Choose **Добавить отчёты** to open additional ScaleBench reports locally. Select a comparison from the dropdown. The history chart groups reports with the same project name, service, schedule, discovery mode and concurrency limit. Older reports use the original limit of 32. Verify the datasets and request mix before interpreting differences.

Failed or missed requests still produce a report and exit code 1. A setup failure or interruption prevents the final comparison.

### Regression checks in CI

Pass any combination of these optional flags to `compare`. Each takes a nonnegative percentage, including decimals. A value of 0 flags any deterioration. A change equal to the threshold passes.

| Flag | Fail when |
| --- | --- |
| `--fail-on-p95-regression 10` | Overall P95 rises by more than 10% |
| `--fail-on-p99-regression 15` | Overall P99 rises by more than 15% |
| `--fail-on-throughput-regression 5` | Overall throughput falls by more than 5% (threshold up to 100) |

The checks use unrounded overall results across all services and stages. For multiple rounds they compare the median of each version's round metrics. Percentages are relative to the baseline. Positive regression values always mean worse performance. Any failed threshold returns code 1 after writing the requested report. A zero baseline for a checked metric or a failed or unsent request makes that check inconclusive and returns 1. With no thresholds, timing differences alone leave the exit code unchanged.

For example, on a trusted CI runner with ScaleBench installed, both commits available locally and a checked-in scenario, run the following as a build step. Configure the CI system to retain the HTML file even if the command fails.

```sh
scalebench compare "$BASE_SHA" "$HEAD_SHA" --repo . \
  --compose compose.yaml --config traffic.json --rounds 3 --monitor \
  --fail-on-p95-regression 10 --fail-on-p99-regression 15 \
  --fail-on-throughput-regression 5 --report build/performance.html
```

Choose thresholds above normal variation measured on your runner. Repeat the baseline to estimate that variation. These are deterministic limits, not statistical significance tests.

### Try compare without an API repository

This creates two local commits in a new temporary directory. It leaves your project and global Git settings alone. The pages differ by a few bytes, so this is a check of the workflow, not a meaningful speed contest.

```sh
bench="$PWD/build/bench/scalebench"
demo=$(mktemp -d)
git init -q "$demo"
(
  cd "$demo" || exit 1
  git config user.name "ScaleBench Demo"
  git config user.email "demo@example.invalid"
  printf '%s\n' 'FROM nginx:alpine' 'COPY index.html /usr/share/nginx/html/index.html' > Dockerfile
  for page in first second; do
    echo "$page" > index.html
    git add Dockerfile index.html
    git commit -qm "$page"
  done
)
"$bench" compare HEAD~1 HEAD --repo "$demo" --duration 1 --rps 10
```

Expect 10 completed requests for each commit. ScaleBench removes the temporary Docker tags. The Git demo directory remains at `$demo` for inspection, and Docker may retain its build cache.

## Optimize

See the [eight strategies, weights and recommendation rules](strategies.md). Like `run`, this starts disposable containers on the local engine.

## Simulate

```sh
"$bench" simulate | tail -9
```

With no arguments the CLI also runs the simulator. It accepts no extra flags. See [the timeline](event-queue.md) for the calculation behind the report.

## Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Run or comparison completed without failed or unsent requests and passed any configured checks. For optimization, at least one strategy qualified, even if there was no winner |
| 1 | Invalid arguments, setup error, failed or missed requests in `run` or `compare`, a failed or inconclusive regression check, or no qualifying strategy in `optimize` |
| 130 | The HTTP runner handled an interruption such as Ctrl+C |

See [regression checks in CI](#regression-checks-in-ci) for optional performance thresholds.

## Troubleshooting

| Symptom | First check |
| --- | --- |
| Help omits `run` | Use Linux or WSL. Install libcurl development headers (7.66+), rerun CMake configuration and rebuild. The project Docker image includes simulation and log import |
| Docker reports a connection or permission error | Run `docker version` in the same terminal. Check the server section and the active Docker context. In WSL check that Docker Desktop is running and integrated with that distribution |
| Readiness fails with HTTP 0 | Check that the process stays up, listens on the container interface and uses plain HTTP on the specified internal port |
| Readiness fails with 301, 401 or 404 | Choose a direct, unauthenticated GET path returning 2xx. Verify it works with the image's default settings |
| Both refs resolve to the same commit | Run `git log -2 --oneline` in the API checkout and choose distinct commits. Uncommitted changes do not count |
| Unexpectedly low throughput | Look at `Failed` and `Unsent`, then repeat at a lower rate. A local test shares the machine with the service |
| No recommendation | Check the number of rounds, completed samples and overlapping requests in the [strategy guide](strategies.md#how-to-read-the-result) |
