# esp-p2p-phone

Serverless peer-to-peer SIP phone for Espressif devices. One unit becomes a
hidden Wi-Fi AP (leader); the others join it (followers). See
[docs/PLAN.md](docs/PLAN.md) and [docs/DESIGN.md](docs/DESIGN.md).

## Build and test

Everything runs in a container (Podman first, Docker as fallback); do not run
compilers or CMake on the macOS host.

    ./scripts/build-test.sh

The image build fails if any GoogleTest test fails.
