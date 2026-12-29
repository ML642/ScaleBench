# Choosing a load balancing strategy

[Quick start](../README.md) · [HTTP settings](cli.md#shared-http-options) · [Implementation](../src/LoadBalancer/Strategy.cpp)

Start with a question. Does sending each new request to the least busy replica improve P95 compared with taking turns?

```sh
./build/bench/scalebench optimize --image nginx:alpine \
  --replicas 3 --strategies rr,least --rounds 3 --rps 120 --duration 5
```

This starts three containers **once** and tests two strategies over three rounds. Each trial schedules 600 requests across the whole pool. The six trials take at least 30 seconds in total. Add time for startup, readiness checks and draining outstanding requests.

ScaleBench chooses a destination for each HTTP request. It makes no changes to your proxy or deployment. Each trial gets a fresh HTTP pool and fresh strategy state. The containers keep running, so caches and application data may carry over. The first strategy rotates between rounds.

## Pick the policies

| Key | Policy | Routing rule |
| --- | --- | --- |
| `rr` | Round Robin | Visit replicas in launch order, then start over |
| `least` | Least Requests | Pick the fewest active requests. Rotate ties |
| `p2c` | Power of Two | Sample two distinct replicas and pick the less busy one |
| `random` | Random | Pick independently and uniformly for each request |
| `shuffle` | Shuffle | Visit every replica once in a random order, then reshuffle |
| `ewma` | Latency EWMA | Choose the smallest estimated latency times `(active + 1)` |
| `wrr` | Smooth Weighted Round Robin | Spread requests over time according to relative weights |
| `wleast` | Weighted Least Requests | Minimize `active / weight`, breaking ties with smooth weighted rotation |

Here, “active” counts requests sent by this client that have yet to finish. ScaleBench cannot see the service's internal queue. Randomized policies use the same seed sequence across runs, but response times can still change routing.

**When should I try EWMA?** Try it if replicas sometimes respond at different speeds. EWMA is an exponentially weighted moving average. Each replica gets an initial request. After its first successful measurement, each new successful latency contributes 20% and the previous estimate contributes 80%. Every 16th request after the initial pass samples a rotating replica so a slow server can recover its share.

## Set weights

```sh
./build/bench/scalebench optimize --image nginx:alpine \
  --replicas 3 --weights 3,2,1 --strategies rr,wrr,wleast \
  --rounds 1 --rps 120 --duration 1
```

This short run is useful for checking routing. Look at the counts after `per replica`. With 120 sent requests, Round Robin gives 40 / 40 / 40. Weighted Round Robin gives 60 / 40 / 20. Weighted Least Requests can deviate when requests overlap. Weights do not assign resources. Every replica still gets the same Docker limits.

| Flag | Default | Rules |
| --- | --- | --- |
| `--replicas` | 3 | 2–16 containers of one image |
| `--rounds` | 3 | 1–9 repetitions of the selected strategies |
| `--strategies` | Six unweighted policies, or all eight with weights | At least two distinct comma-separated keys, without spaces |
| `--weights` | Omitted | One integer from 1 to 1000 per replica, in launch order. Required for `wrr` and `wleast` |

With the defaults, six policies × three rounds × five seconds means 90 seconds of scheduled traffic. Selecting just the two policies you're investigating can make iteration faster.

## How to read the result

- **Median P95** is the median of the individual trial P95 values. It gives each round the same weight.
- **Failed** and **Unsent** are counts summed over the rounds. A single failure or missed request disqualifies that policy.
- **Overlapping** counts requests started while at least one other request was still active anywhere in the pool.

If all policies are disqualified, the command fails. If only one remains, ScaleBench identifies it as the only policy that handled the load. With multiple eligible policies, a recommendation requires all of the following.

1. At least three rounds.
2. At least one eligible policy completes 100 or more requests with 10% or more overlapping in a majority of its rounds.
3. The best median P95 is more than 5% lower than every eligible alternative, and it beats each one on P95 in a majority of paired rounds.

**No clear winner is a useful result.** With responses around 1 ms and a request every 10 ms, most replicas will be idle when routing decisions happen. A longer run gives you more samples, but may still produce little overlap. Try an endpoint representative of your workload. For a close result, repeat under the same conditions before changing your configuration. These thresholds are heuristics for this experiment.
