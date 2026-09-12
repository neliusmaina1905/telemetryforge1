# Verifier image for the DTL conformance task.
#
# Builds a Clang toolchain with the compiler-rt sanitizer runtimes, then runs
# tests/grader.py over the candidate tree. The device-key seed is sealed here
# and never exposed to the candidate. Build context is the bundle root.
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        clang-18 \
        libclang-rt-18-dev \
        cmake \
        ninja-build \
        python3 \
        ca-certificates \
    && ln -sf /usr/bin/clang-18 /usr/bin/clang \
    && ln -sf /usr/bin/clang++-18 /usr/bin/clang++ \
    && rm -rf /var/lib/apt/lists/*

# --- sealed device-key seed (never exposed to the candidate) ----------------
# Graded output is seed-independent by construction; sealing is defence in depth.
ENV DTL_SEED="DTL-SEALED-9f3a2c7e51b0f4a86d2c19e7"

WORKDIR /bundle
# Reference tree (oracle) + grader assets. The candidate tree is mounted/copied
# to /app at grade time and passed as the grader's APP_DIR.
COPY solution        /bundle/solution
COPY tests           /bundle/tests
COPY environment/app /app

# Grade the candidate tree at /app. Reports land in /bundle/out.
RUN mkdir -p /bundle/out
ENV OUT_DIR=/bundle/out
CMD ["python3", "/bundle/tests/grader.py", "/app"]
