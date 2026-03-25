#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"

# Parse arguments
BUILD_TESTS=OFF
BUILD_TYPE="Release"
for arg in "$@"; do
    case "$arg" in
        --with-tests)  BUILD_TESTS=ON ;;
        --debug)       BUILD_TYPE=Debug ;;
        --help|-h)
            echo "Usage: $0 [options]"
            echo ""
            echo "Options:"
            echo "  --with-tests   Also build test/benchmark/security executables"
            echo "  --debug        Build in Debug mode (default: Release)"
            echo "  --help, -h     Show this help"
            exit 0
            ;;
    esac
done

echo "============================================"
echo "  NeuroMem-AI Ultimate - Build & Run"
echo "============================================"
echo ""
echo "Project:     $SCRIPT_DIR"
echo "Build Type:  $BUILD_TYPE"
echo "Build Tests: $BUILD_TESTS"
echo ""

# Step 1: CMake configure
echo "[1/3] CMake configure..."
mkdir -p "$BUILD_DIR"
cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR" \
    -DNEUROMEM_USE_GRPC=ON \
    -DNEUROMEM_BUILD_TESTS="$BUILD_TESTS" \
    -DNEUROMEM_BUILD_BENCHMARKS="$BUILD_TESTS" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE"

echo ""

# Step 2: Build
echo "[2/3] Building..."
NCPU=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
cmake --build "$BUILD_DIR" -j "$NCPU" 2>&1

echo ""

# Step 3: Check binary
BINARY="$BUILD_DIR/neuromem_server"
if [ -f "$BINARY" ]; then
    echo "[3/3] Build SUCCESS!"
    echo ""
    echo "Binary: $BINARY"
    echo "Size: $(du -h "$BINARY" | cut -f1)"
    echo ""
    echo "Running neuromem_server --help ..."
    echo ""
    "$BINARY" --help
    echo ""
    echo "============================================"
    echo "  To start the server, run:"
    echo "  $BINARY -c config/neuromem.conf"
    echo "============================================"
else
    echo "[3/3] Build FAILED - binary not found"
    echo "Check build errors above."
    exit 1
fi
