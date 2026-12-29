FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
        cmake g++ googletest nlohmann-json3-dev make \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY CMakeLists.txt ./
COPY src/ src/
COPY tests/ tests/

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
        -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/usr/src/googletest \
    && cmake --build build --parallel 2 \
    && ctest --test-dir build --output-on-failure --no-tests=error

FROM ubuntu:24.04 AS runtime

RUN apt-get update && apt-get install -y --no-install-recommends libstdc++6 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=builder /app/build/scalebench /usr/local/bin/scalebench
USER 10001:10001
ENTRYPOINT ["/usr/local/bin/scalebench"]
CMD ["simulate"]
