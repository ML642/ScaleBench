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
