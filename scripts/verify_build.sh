#!/bin/bash
# ============================================================
# NeuroMem-AI Build Verification Script
# 验证整个工程是否可以编译通过
# ============================================================

set -euo pipefail

PROJ_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJ_DIR}/build"
LOG_FILE="/tmp/neuromem_build_verify.log"

echo "=== NeuroMem-AI Build Verification ===" | tee "$LOG_FILE"
echo "Project: ${PROJ_DIR}" | tee -a "$LOG_FILE"
echo "Build:   ${BUILD_DIR}" | tee -a "$LOG_FILE"
echo "Time:    $(date)" | tee -a "$LOG_FILE"
echo "" | tee -a "$LOG_FILE"

# Step 1: Clean
echo "[1/3] Cleaning build directory..." | tee -a "$LOG_FILE"
rm -rf "${BUILD_DIR}"
mkdir -p "${BUILD_DIR}"

# Step 2: CMake Configure
echo "[2/3] CMake Configure..." | tee -a "$LOG_FILE"
cmake -S "${PROJ_DIR}" -B "${BUILD_DIR}" \
    -DNEUROMEM_BUILD_TESTS=ON \
    -DNEUROMEM_BUILD_BENCHMARKS=ON \
    -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/sqlite;/opt/homebrew/opt/openssl@3" \
    -DOPENSSL_ROOT_DIR="/opt/homebrew/opt/openssl@3" \
    2>&1 | tee -a "$LOG_FILE"

CMAKE_EXIT=$?
echo "" | tee -a "$LOG_FILE"
if [ $CMAKE_EXIT -ne 0 ]; then
    echo "❌ CMake configure FAILED (exit=$CMAKE_EXIT)" | tee -a "$LOG_FILE"
    echo "See full log: $LOG_FILE"
    exit 1
fi
echo "✅ CMake configure OK" | tee -a "$LOG_FILE"
echo "" | tee -a "$LOG_FILE"

# Step 3: Build
echo "[3/3] Building..." | tee -a "$LOG_FILE"
NCPU=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
cmake --build "${BUILD_DIR}" --parallel "$NCPU" 2>&1 | tee -a "$LOG_FILE"

BUILD_EXIT=$?
echo "" | tee -a "$LOG_FILE"
if [ $BUILD_EXIT -ne 0 ]; then
    echo "❌ Build FAILED (exit=$BUILD_EXIT)" | tee -a "$LOG_FILE"
    echo "" | tee -a "$LOG_FILE"
    echo "=== Error Summary ===" | tee -a "$LOG_FILE"
    grep -E "error:|Error:|FAILED" "$LOG_FILE" | head -50 | tee -a "$LOG_FILE"
else
    echo "✅ Build SUCCEEDED" | tee -a "$LOG_FILE"
    echo "" | tee -a "$LOG_FILE"
    echo "=== Built Targets ===" | tee -a "$LOG_FILE"
    find "${BUILD_DIR}" -maxdepth 1 -type f \( -perm /111 -o -perm +111 \) 2>/dev/null | while read f; do
        echo "  $(basename "$f")" | tee -a "$LOG_FILE"
    done
    if [ -d "${BUILD_DIR}/test" ]; then
        echo "" | tee -a "$LOG_FILE"
        echo "=== Test Targets ===" | tee -a "$LOG_FILE"
        find "${BUILD_DIR}/test" -maxdepth 1 -type f \( -perm /111 -o -perm +111 \) 2>/dev/null | while read f; do
            echo "  $(basename "$f")" | tee -a "$LOG_FILE"
        done
    fi
fi

echo "" | tee -a "$LOG_FILE"
echo "Full log: $LOG_FILE" | tee -a "$LOG_FILE"
exit $BUILD_EXIT
