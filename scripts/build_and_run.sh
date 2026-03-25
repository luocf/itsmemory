#!/usr/bin/env bash
# NeuroMem-AI Ultimate — Build & Run Script
# Usage: ./scripts/build_and_run.sh [--introspection] [--clean]

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"

ENABLE_INTROSPECTION=OFF
CLEAN_BUILD=false

for arg in "$@"; do
    case "$arg" in
        --introspection) ENABLE_INTROSPECTION=ON ;;
        --clean) CLEAN_BUILD=true ;;
        --help|-h)
            echo "Usage: $0 [--introspection] [--clean]"
            echo "  --introspection  Enable runtime introspection dashboard (port 9090)"
            echo "  --clean          Clean build directory before building"
            exit 0
            ;;
    esac
done

echo "╔══════════════════════════════════════════════════╗"
echo "║  NeuroMem-AI Ultimate — Build & Run             ║"
echo "║  Introspection: ${ENABLE_INTROSPECTION}                          ║"
echo "╚══════════════════════════════════════════════════╝"
echo ""

# Clean if requested
if [ "$CLEAN_BUILD" = true ]; then
    echo ">>> Cleaning build directory..."
    rm -rf "$BUILD_DIR"
fi

# Configure
mkdir -p "$BUILD_DIR"
echo ">>> Configuring CMake..."
cmake -S "$PROJECT_ROOT" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DNEUROMEM_ENABLE_INTROSPECTION="${ENABLE_INTROSPECTION}" \
    2>&1 | tail -20

# Build
echo ""
echo ">>> Building..."
NPROC=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
cmake --build "$BUILD_DIR" -j"${NPROC}" 2>&1

echo ""
echo ">>> Build complete!"
echo ""

# Determine config file
CONFIG_FILE="${PROJECT_ROOT}/config/neuromem-dev.conf"
if [ ! -f "$CONFIG_FILE" ]; then
    CONFIG_FILE=""
fi

# Run
echo ">>> Starting NeuroMem server..."
if [ -n "$CONFIG_FILE" ]; then
    exec "${BUILD_DIR}/neuromem_server" -c "$CONFIG_FILE"
else
    exec "${BUILD_DIR}/neuromem_server"
fi
