# HTTP scenarios

Use one JSON file to replay the same mix of requests against an image, several replicas or two Git revisions. Start with the [runnable example](../examples/scenario.json).

```sh
docker build -t scalebench-demo:local examples/http
bench=./build/bench/scalebench
"$bench" run --config examples/scenario.json
"$bench" optimize --config examples/scenario.json --replicas 2 --strategies rr,least
```

For your own API, save a file such as `traffic.json`.

```json
{
  "port": 8080,
  "readiness_path": "/health",
  "rps": 20,
  "duration": 10,
  "endpoints": [
    { "path": "/products", "weight": 9 },
    {
      "method": "POST",
      "path": "/products",
      "headers": { "X-Tenant": "demo" },
      "body": { "name": "Sample" }
    }
  ]
}
```

```sh
"$bench" run --image my-api:local --config traffic.json
"$bench" compare main HEAD --repo ../my-api --config traffic.json
```

This schedules 180 reads and 20 writes. Each write sends the same data. The scheduler mixes independent requests and never passes a response ID into a later request. Use disposable data and a service that can handle repeated writes. During `optimize`, data can persist between trials.

## Multiple services

Use `run` with a `services` array to share one request rate across Docker images. Try [services.json](../examples/services.json) with Nginx and the local example API.

```sh
docker build -t scalebench-demo:local examples/http
./build/bench/scalebench run --config examples/services.json
```

The example sends 100 requests in four seconds. The weights across all endpoints add up to 10.

| Service | Request | Weight | Planned |
| --- | --- | ---: | ---: |
| web | GET / | 6 | 60 |
| catalog | GET /items | 3 | 30 |
| catalog | POST /items | 1 | 10 |

Each service needs a unique `name`, an `image` and its own `endpoints`. Put `port` and `readiness_path` inside the service too. Keep `stages` or `rps` and `duration` at the top level. Omit `--image`. The report shows totals for each service, each endpoint and the whole run.

ScaleBench starts one container per service (up to 16) on a temporary Docker network. Service names are DNS aliases. Use lowercase letters, digits and interior hyphens, up to 63 characters. For example, an app configured to call `http://catalog:8080/items` can reach the catalog container. Use trusted images with disposable data. Each service starts with its image defaults. ScaleBench does not configure dependencies or pass environment variables.

Traffic starts after every service passes its own readiness check. All services share one HTTP pool. Set its limit with the CLI flag `--concurrency N` (default 32). A slow service can consume capacity and affect the others. Containers and the network are cleaned up after the run. To compare several services across Git revisions, use the Compose format below. `optimize` requires the single-image format.

## Docker Compose

For a first run, try [automatic Compose discovery](cli.md#automatic-compose-setup) with `scalebench run` in your app directory. For a custom workload, use `run --compose FILE --config FILE` with a local Docker Engine and a Compose plugin that supports [`up --wait`](https://docs.docker.com/reference/cli/docker/compose/up/) and [`!override`](https://docs.docker.com/reference/compose-file/merge/#replace-value). Start with [compose.yaml](../examples/compose.yaml) and [compose.json](../examples/compose.json). [Git comparisons](cli.md#compare-compose-stacks) use the same JSON format with fresh projects and separate volume cleanup.

```sh
docker build -t scalebench-demo:local examples/http
./build/bench/scalebench run --compose examples/compose.yaml --config examples/compose.json
```

Compose starts the entire active stack in a uniquely named project. The JSON `services` array selects 1–16 HTTP targets by exact Compose service name. Omit `--image` and all JSON `image` fields. Define images, builds, dependencies, environment variables, health checks and resource limits in Compose. Use the same endpoints, requests and timing options as above.

For example, to benchmark only the API in the example stack, save the following as `traffic.json` and pass it to `--config`. Nginx and Redis will still start.

```json
{
  "services": [
    { "name": "catalog", "port": 8080, "readiness_path": "/ready",
      "endpoints": [{ "path": "/items" }] }
  ],
  "rps": 20,
  "duration": 5
}
```

1. ScaleBench reads the resolved Compose configuration. An explicit `port` selects the internal TCP port. Otherwise it looks for one distinct TCP target in `ports`, falling back to `expose` if there are no TCP mappings. Set `port` for ambiguous or undeclared ports, including ports declared only in a Dockerfile.
2. A temporary override replaces host port mappings for the run. Each selected replica gets a free port on `127.0.0.1`. Dependencies have no published ports. Containers can still use their Compose service names and internal ports. The original file stays unchanged. Host networking is unsupported.
3. Compose waits up to 60 seconds for services to be running or healthy. Define a health check on dependencies that take time to initialize. ScaleBench discovers running containers and ports and checks HTTP readiness on each selected replica before starting the timer.
4. Endpoint weights share one request rate across services. Requests rotate among replicas of the selected service. The report lists completed, failed and unsent requests, throughput and mean, P95 and P99 latency per service. Requests used for readiness are excluded.
5. ScaleBench runs [`docker compose down`](https://docs.docker.com/reference/cli/docker/compose/down/) for the generated project on completion, startup failure or a handled interruption. It leaves volumes and images in place. If cleanup fails, the printed project name lets you retry with `docker compose -p PROJECT -f FILE down`.

Use a trusted Compose file with disposable data and a local Docker context. A separate project name does not isolate bind mounts, external resources or explicitly named volumes. Fixed `container_name` values can conflict with existing containers. Check these settings before running the test.

## Request settings

Each entry in the required, nonempty `endpoints` array has its own settings.

| Field | Meaning |
| --- | --- |
| `path` | Required path starting with `/`. Encode spaces and omit URL fragments. Query strings appear in reports. |
| `method` | GET by default. POST, PUT, PATCH and DELETE are also supported. Use uppercase. |
| `weight` | Relative share of all requests, an integer from 1 to 1000. Defaults to 1. |
| `headers` | Object with string values. libcurl manages Content-Length and Transfer-Encoding. |
| `body` | Optional except on GET, which rejects bodies. Strings are sent as raw text with `text/plain`. Other JSON values are serialized as `application/json`. Set `Content-Type` in headers to override the default. |

Headers and bodies are literal. Use test credentials and keep secrets out of committed scenarios.

## Target and timing

- `image` can supply the Docker image for `run` and `optimize`. An explicit `--image` takes precedence. `compare` builds both images from Git. The internal `port` defaults to 80.
- `readiness_path` sends a separate GET without custom headers before timing. If omitted, the first GET endpoint and its headers serve as the probe. For a write-only workload, supply a readiness path. The probe must return 2xx.
- Fixed traffic defaults to 10 RPS for 5 seconds. Choose 1–1000 RPS and 1–300 seconds. For variable traffic, replace both fields with `"stages": [{"rps":10,"duration":2},{"rps":40,"duration":2}]`. A stage can use zero RPS to pause. At least one stage must send traffic. Total duration is limited to 300 seconds.
- With `--config`, put all traffic settings and the port in the file. Omit `--port`, `--endpoint`, `--endpoint-weights`, `--rps`, `--duration` and `--stages`. The [replica weights](strategies.md) for `optimize` still use `--weights`.
