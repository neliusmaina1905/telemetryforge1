# Separate verifier image for the DTL conformance task.
#
# In [verifier] environment_mode = "separate", the build context is the bundle's
# tests/ directory, and this image must provide /tests/test.sh. Everything the
# grader trusts -- the sealed golden fingerprints, the hidden corpus, the
# integrity manifest, the from-spec reference implementation, the sealed
# device-key seed, and the grader itself -- lives here and is never reachable
# from the agent's tree. The agent's finished /app is provided by Harbor at
# verify time; test.sh grades it and writes /logs/verifier/reward.{json,txt}.
#
# No package is version-pinned; apt lists are cleaned. The verify phase runs with
# no network (see [verifier.environment] in task.toml): the toolchain and every
# asset the grader reads are baked in here.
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
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# --- sealed device-key seed (never exposed to the candidate) ----------------
# Graded output is seed-independent by construction; sealing is defence in depth.
ENV DTL_SEED="DTL-SEALED-9f3a2c7e51b0f4a86d2c19e7"

# Build context is the bundle's tests/ directory.
COPY . /tests
RUN chmod +x /tests/test.sh

WORKDIR /tests
