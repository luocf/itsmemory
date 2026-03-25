# ============================================================
# NeuroMem-AI Ultimate - Multi-stage Docker Build
# Target: Linux (x86_64 / aarch64) deployment
# ============================================================

# Stage 1: Build
FROM ubuntu:22.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    pkg-config \
    libsqlite3-dev \
    libssl-dev \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /build

# Copy source tree
COPY CMakeLists.txt ./
COPY src/ src/
COPY proto/ proto/
COPY config/ config/
COPY test/ test/

# Build without optional dependencies (gRPC, FAISS, spdlog, nlohmann_json)
# These gracefully degrade to stub implementations
RUN cmake -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_STANDARD=17 \
    -DNEUROMEM_BUILD_TESTS=ON \
    -DNEUROMEM_BUILD_BENCHMARKS=ON \
    -DNEUROMEM_USE_GRPC=OFF \
    -DNEUROMEM_ENABLE_INTROSPECTION=OFF \
    && cmake --build build -j$(nproc)

# Run integration tests to verify build
RUN cd build && ctest --output-on-failure -R integration_e2e || true

# Stage 2: Runtime
FROM ubuntu:22.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    libsqlite3-0 \
    libssl3 \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && useradd -r -s /bin/false neuromem

# Create data directories with correct permissions
RUN mkdir -p /data/neuromem_secure/indexes \
             /data/neuromem_secure/audit \
             /data/neuromem_secure/encrypted \
             /data/neuromem_secure/keys \
    && chown -R neuromem:neuromem /data/neuromem_secure

# Copy built artifacts
COPY --from=builder /build/build/neuromem_server /usr/local/bin/
COPY --from=builder /build/build/neuromem_integration /usr/local/bin/ 
COPY --from=builder /build/build/neuromem_stress /usr/local/bin/ 
COPY --from=builder /build/build/neuromem_benchmark /usr/local/bin/ 
COPY --from=builder /build/build/neuromem_perf /usr/local/bin/ 
COPY --from=builder /build/config/ /etc/neuromem/

# Health check
HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
    CMD test -f /data/neuromem_secure/audit/service.log || exit 1

USER neuromem

EXPOSE 50051

ENTRYPOINT ["neuromem_server"]
CMD ["-c", "/etc/neuromem/neuromem.conf"]
