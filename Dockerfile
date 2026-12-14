# Host build and unit tests. Never build on the macOS host; use scripts/build-test.sh.
FROM debian:bookworm-slim AS build
RUN printf 'Acquire::Retries "5";\nAcquire::http::Timeout "20";\nAcquire::ForceIPv4 "true";\n' > /etc/apt/apt.conf.d/99net \
 && apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build libgtest-dev liblua5.4-dev ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY core ./core
COPY hal ./hal
COPY ui ./ui
COPY ports ./ports
COPY config ./config
COPY test ./test
RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
 && cmake --build build -- -k 0
# Running the tests is part of the image build: a failing test fails the build.
RUN ctest --test-dir build --output-on-failure
