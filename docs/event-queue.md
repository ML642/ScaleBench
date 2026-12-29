# Following a simulated request

[Quick start](../README.md) · [SimulationRunner](../src/Simulation/SimulationRunner.cpp) · [EventQueue](../src/SimulationEngine/EventQueue.cpp)

```sh
./build/bench/scalebench simulate | tail -9
```

The simulator jumps to the timestamp of the next event. Ten seconds of virtual traffic can finish much sooner on your machine.

## Why does the example report 99.9001 RPS?

The built-in scenario sends 100 requests per second for 10 seconds. Three services take turns with Round Robin. Each service handles one request at a time in 20 ms.

| Virtual time | Event |
| --- | --- |
| 0 ms | Request 1 starts on service 0 |
| 10 ms | Request 2 starts on service 1 |
| 20 ms | Request 3 starts on service 2. Request 1 completes on service 0 |
| 30 ms | Request 4 starts on service 0. Request 2 completes on service 1 |
| 9990 ms | Request 1000 arrives |
| 10010 ms | Request 1000 completes |

Each service gets a request every 30 ms, so none has to wait. The report shows a latency of 20 ms. Throughput uses the last completion time, giving 1000 / 10.01 ≈ 99.9001 RPS.

## How to make a queue form

In [SimulationRunner.cpp](../src/Simulation/SimulationRunner.cpp), change `LoadBalancer balancer{3, 20ms}` to `LoadBalancer balancer{1, 20ms}` and rebuild. The single service can complete 50 requests per second. Requests still arrive every 10 ms, so each successive request waits 10 ms longer. The last request takes 10010 ms including service time. Average latency rises to 5015 ms.

The scenario is configured in C++. The HTTP benchmark flags do not change it.

## What breaks a tie?

An `Event` carries a virtual timestamp, request ID, type and service ID. The generator inserts all arrivals first. Services add completions as the simulation advances. At 20 ms the arrival above was inserted earlier, so the engine processes it before the completion.

`EventQueue::pop()` scans the vector for the earliest timestamp, keeping insertion order for ties. It returns `std::nullopt` when empty. Removing one event is linear in the number of queued events. Large scenarios can take much longer to compute without changing their virtual timestamps.
