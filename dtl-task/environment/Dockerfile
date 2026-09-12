# Agent environment for the DTL toolkit conformance task.
#
# Ubuntu base with a Clang toolchain (the compiler-rt sanitizer runtimes
# included, so the candidate can build dtl_asan / dtl_msan and run check.sh),
# CMake + Ninja, and python3. The agent works in /app, editing the C sources
# under /app/src to make the toolkit conform to /app/SPEC.md.
#
# The agent harness installs its own tooling (Node.js + the agent CLI) into this
# container at the start of every attempt, so the base is Ubuntu with apt and
# outbound network available. This image carries only the starter tree; no
# verifier asset and no sealed device-key seed are present here.
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        clang \
        llvm \
        libclang-rt-dev \
        cmake \
        ninja-build \
        make \
        python3 \
        git \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Build context is the bundle's environment/ directory; app/ is the starter tree.
COPY app /app

WORKDIR /app
