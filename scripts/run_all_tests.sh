#!/bin/bash
# ============================================================
# NeuroMem-AI 全量测试运行脚本
# 自动构建（如需）并运行所有测试，输出结果到日志文件
# ============================================================

set -uo pipefail

PROJ_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJ_DIR}/build"
TEST_DIR="${BUILD_DIR}/test"
LOG="/tmp/neuromem_all_tests.log"
DATA_DIR_BASE="/tmp/neuromem_test_data"

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
CYAN='\033[0;36m'
NC='\033[0m'

# ============================================================
# Step 0: Build if test binaries are missing
# ============================================================
REQUIRED_BINARIES=(
    "neuromem_benchmark"
    "neuromem_perf"
    "neuromem_stress"
    "neuromem_security_audit"
    "neuromem_pentest"
    "neuromem_compliance"
)

need_build=false
for bin in "${REQUIRED_BINARIES[@]}"; do
    if [ ! -f "${TEST_DIR}/${bin}" ]; then
        need_build=true
        break
    fi
done

if [ "$need_build" = true ]; then
    echo -e "${YELLOW}[BUILD] Test binaries not found, building...${NC}"
    mkdir -p "${BUILD_DIR}"
    cmake -S "${PROJ_DIR}" -B "${BUILD_DIR}" \
        -DNEUROMEM_BUILD_TESTS=ON \
        -DNEUROMEM_BUILD_BENCHMARKS=ON \
        -DCMAKE_BUILD_TYPE=Release
    NCPU=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
    cmake --build "${BUILD_DIR}" --parallel "$NCPU" 2>&1
    echo ""

    # Verify all binaries exist after build
    missing=()
    for bin in "${REQUIRED_BINARIES[@]}"; do
        if [ ! -f "${TEST_DIR}/${bin}" ]; then
            missing+=("$bin")
        fi
    done
    if [ ${#missing[@]} -gt 0 ]; then
        echo -e "${RED}[ERROR] Build completed but missing binaries: ${missing[*]}${NC}"
        echo "Check build output for errors."
        exit 1
    fi
    echo -e "${GREEN}[BUILD] All test binaries ready${NC}"
    echo ""
fi

# ============================================================
# Test runner
# ============================================================
echo "=== NeuroMem-AI 全量测试 ===" | tee "$LOG"
echo "时间: $(date)" | tee -a "$LOG"
echo "项目: ${PROJ_DIR}" | tee -a "$LOG"
echo "" | tee -a "$LOG"

run_test() {
    local name="$1"
    shift
    local binary="$1"
    shift

    # Create isolated data directory for this test to prevent cross-test pollution
    local test_slug
    test_slug=$(echo "$name" | tr '[:upper:] ' '[:lower:]_' | tr -cd 'a-z0-9_')
    local test_data_dir="${DATA_DIR_BASE}/${test_slug}"
    rm -rf "${test_data_dir}"
    mkdir -p "${test_data_dir}"

    echo "========================================" | tee -a "$LOG"
    echo "  测试: ${name}" | tee -a "$LOG"
    echo "  数据目录: ${test_data_dir}" | tee -a "$LOG"
    echo "  时间: $(date)" | tee -a "$LOG"
    echo "========================================" | tee -a "$LOG"

    if [ ! -f "${binary}" ]; then
        echo -e "  ${RED}结果: ❌ SKIP - binary not found: ${binary}${NC}" | tee -a "$LOG"
        echo "" | tee -a "$LOG"
        rm -rf "${test_data_dir}"
        return 1
    fi

    # Replace --data-dir value with isolated directory
    local args=()
    while [ $# -gt 0 ]; do
        if [ "$1" = "--data-dir" ]; then
            args+=("--data-dir" "${test_data_dir}")
            shift  # skip the original data-dir value
        else
            args+=("$1")
        fi
        shift
    done

    "${binary}" "${args[@]}" >> "$LOG" 2>&1
    local exit_code=$?
    if [ $exit_code -eq 0 ]; then
        echo -e "  ${GREEN}结果: ✅ PASS (exit=${exit_code})${NC}" | tee -a "$LOG"
    else
        echo -e "  ${RED}结果: ❌ FAIL (exit=${exit_code})${NC}" | tee -a "$LOG"
    fi
    echo "" | tee -a "$LOG"

    # Cleanup isolated data directory
    rm -rf "${test_data_dir}"
    return $exit_code
}

passed=0
failed=0
total=0

# 1. 基准测试 - LoCoMo
total=$((total+1))
run_test "LoCoMo Benchmark" "${TEST_DIR}/neuromem_benchmark" --benchmark locomo --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 2. 基准测试 - LongMemEval
total=$((total+1))
run_test "LongMemEval Benchmark" "${TEST_DIR}/neuromem_benchmark" --benchmark longmemeval --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 3. 基准测试 - HaluMem
total=$((total+1))
run_test "HaluMem Benchmark" "${TEST_DIR}/neuromem_benchmark" --benchmark halumem --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 4. 基准测试 - PersonaMem
total=$((total+1))
run_test "PersonaMem Benchmark" "${TEST_DIR}/neuromem_benchmark" --benchmark personamem --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 5. 性能基线
total=$((total+1))
run_test "Performance Baseline" "${TEST_DIR}/neuromem_perf" --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 6. 压力测试 (30s quick run)
total=$((total+1))
run_test "Stress Test (30s)" "${TEST_DIR}/neuromem_stress" --data-dir "${DATA_DIR_BASE}" --duration 30 && passed=$((passed+1)) || failed=$((failed+1))

# 7. 安全审计
total=$((total+1))
run_test "Security Audit" "${TEST_DIR}/neuromem_security_audit" --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 8. 渗透测试
total=$((total+1))
run_test "Penetration Test" "${TEST_DIR}/neuromem_pentest" --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# 9. 合规验证
total=$((total+1))
run_test "Compliance Verification" "${TEST_DIR}/neuromem_compliance" --data-dir "${DATA_DIR_BASE}" && passed=$((passed+1)) || failed=$((failed+1))

# ============================================================
# 总结
# ============================================================
echo "========================================" | tee -a "$LOG"
echo "  全量测试总结" | tee -a "$LOG"
echo "========================================" | tee -a "$LOG"
echo "  通过: ${passed}/${total}" | tee -a "$LOG"
echo "  失败: ${failed}/${total}" | tee -a "$LOG"
echo "  完成时间: $(date)" | tee -a "$LOG"
echo "========================================" | tee -a "$LOG"

echo ""
if [ $failed -eq 0 ]; then
    echo -e "${GREEN}全量测试完成: ${passed}/${total} 全部通过 ✅${NC}"
else
    echo -e "${RED}全量测试完成: ${passed}/${total} 通过, ${failed} 失败 ❌${NC}"
fi
echo "详细日志: ${LOG}"

exit $failed
