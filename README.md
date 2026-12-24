# ScaleLab

ScaleLab is an early-stage C++20 project for simulating infrastructure and comparing autoscaling strategies under different workloads.

The current implementation contains an event queue for a discrete-event simulation. It does not yet simulate services, generate traffic, or run real containers.

## Build and test

Install a C++20 compiler and CMake 3.16 or later, then run:

```sh
cmake -S . -B build
cmake --build build
(cd build && ctest --output-on-failure)
```

See [docs/event-queue.md](docs/event-queue.md) for the current queue behavior.
