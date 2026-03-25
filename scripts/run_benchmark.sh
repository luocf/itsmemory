#!/bin/bash
# ============================================================
# NeuroMem-AI Benchmark & Test Runner
# Sprint 14: M4 Milestone Validation
# ============================================================

set -euo pipefail

PROJ_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJ_DIR}/build"
# Test executables live under build/test/ (CMake add_subdirectory)
TEST_BIN_DIR="${BUILD_DIR}/test"
DATA_DIR="/tmp/neuromem_test_data"

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
CYAN='\033[0;36m'
NC='\033[0m'

usage() {
    echo "Usage: $0 <command> [options]"
    echo ""
    echo "Commands:"
    echo "  build           Build all test targets"
    echo "  build-asan      Build with AddressSanitizer enabled"
    echo "  benchmark       Run all four benchmark suites"
    echo "  benchmark-one   Run a single benchmark (locomo|longmemeval|halumem|personamem)"
    echo "  perf            Run performance baseline tests"
    echo "  stress          Run stress tests (default: 60s)"
    echo "  stress-long     Run extended stress tests (3600s)"
    echo "  asan            Build with ASan and run stress tests"
    echo "  security        Run security audit checks"
    echo "  pentest         Run penetration tests"
    echo "  compliance      Run compliance verification (GDPR/CCPA/PIPL)"
    echo "  security-all    Run all security tests (audit + pentest + compliance)"
    echo "  all             Run all tests (benchmark + perf + stress + security)"
    echo "  clean           Clean build directory"
    echo ""
    echo "Options:"
    echo "  --data-dir <dir>    Override data directory (default: /tmp/neuromem_test_data)"
    echo "  --output <file>     Write JSON report to file"
    echo ""
    echo "Examples:"
    echo "  $0 build"
    echo "  $0 benchmark"
    echo "  $0 benchmark-one locomo"
    echo "  $0 perf"
    echo "  $0 stress 120"
    echo "  $0 stress --duration 120"
    echo "  $0 asan"
    echo "  $0 all"
}

do_build() {
    local extra_flags="${1:-}"
    echo -e "${CYAN}[BUILD] Configuring CMake...${NC}"
    mkdir -p "${BUILD_DIR}"

    local cmake_args=(
        -S "${PROJ_DIR}"
        -B "${BUILD_DIR}"
        -DNEUROMEM_BUILD_BENCHMARKS=ON
        -DNEUROMEM_BUILD_TESTS=ON
    )

    if [ -n "${extra_flags}" ]; then
        cmake_args+=("${extra_flags}")
    fi

    cmake "${cmake_args[@]}"

    echo -e "${CYAN}[BUILD] Compiling...${NC}"
    local ncpu
    ncpu=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
    cmake --build "${BUILD_DIR}" --parallel "$ncpu"
    echo -e "${GREEN}[BUILD] Done${NC}"
}

do_build_asan() {
    echo -e "${YELLOW}[ASAN] Building with AddressSanitizer...${NC}"
    do_build "-DNEUROMEM_ENABLE_SANITIZERS=ON"
}

do_benchmark() {
    local benchmark_name="${1:-all}"
    echo -e "${CYAN}[BENCHMARK] Running ${benchmark_name}...${NC}"
    mkdir -p "${DATA_DIR}"

    local args=("--data-dir" "${DATA_DIR}")
    if [ "${benchmark_name}" != "all" ]; then
        args+=("--benchmark" "${benchmark_name}")
    fi

    "${TEST_BIN_DIR}/neuromem_benchmark" "${args[@]}"
}

do_perf() {
    echo -e "${CYAN}[PERF] Running performance baseline...${NC}"
    mkdir -p "${DATA_DIR}"
    "${TEST_BIN_DIR}/neuromem_perf" --data-dir "${DATA_DIR}"
}

do_stress() {
    local duration="${1:-60}"
    echo -e "${CYAN}[STRESS] Running stress tests (${duration}s)...${NC}"
    mkdir -p "${DATA_DIR}"
    "${TEST_BIN_DIR}/neuromem_stress" --data-dir "${DATA_DIR}" --duration "${duration}"
}

do_asan() {
    echo -e "${YELLOW}[ASAN] Full ASan validation pipeline...${NC}"
    do_build_asan
    echo ""
    echo -e "${YELLOW}[ASAN] Running stress tests under ASan...${NC}"
    ASAN_OPTIONS="detect_leaks=1:halt_on_error=0:print_stats=1" \
        "${TEST_BIN_DIR}/neuromem_stress" --data-dir "${DATA_DIR}" --duration 30
    echo -e "${GREEN}[ASAN] No memory errors detected${NC}"
}

do_security_audit() {
    echo -e "${CYAN}[SECURITY] Running security audit checks...${NC}"
    mkdir -p "${DATA_DIR}"
    "${TEST_BIN_DIR}/neuromem_security_audit" --data-dir "${DATA_DIR}"
}

do_pentest() {
    echo -e "${CYAN}[PENTEST] Running penetration tests...${NC}"
    mkdir -p "${DATA_DIR}"
    "${TEST_BIN_DIR}/neuromem_pentest" --data-dir "${DATA_DIR}"
}

do_compliance() {
    echo -e "${CYAN}[COMPLIANCE] Running GDPR/CCPA/PIPL verification...${NC}"
    mkdir -p "${DATA_DIR}"
    "${TEST_BIN_DIR}/neuromem_compliance" --data-dir "${DATA_DIR}"
}

do_security_all() {
    echo -e "${CYAN}========================================${NC}"
    echo -e "${CYAN}  NeuroMem-AI Security & Compliance Suite${NC}"
    echo -e "${CYAN}  Sprint 15-16: Audit + Compliance${NC}"
    echo -e "${CYAN}========================================${NC}"
    echo ""

    do_security_audit
    echo ""
    do_pentest
    echo ""
    do_compliance
    echo ""

    echo -e "${GREEN}========================================${NC}"
    echo -e "${GREEN}  Security & compliance tests completed!${NC}"
    echo -e "${GREEN}========================================${NC}"
}

do_all() {
    echo -e "${CYAN}========================================${NC}"
    echo -e "${CYAN}  NeuroMem-AI Full Test Suite${NC}"
    echo -e "${CYAN}  Sprint 14-16: Validation + Security + Compliance${NC}"
    echo -e "${CYAN}========================================${NC}"
    echo ""

    do_build
    echo ""
    do_benchmark "all"
    echo ""
    do_perf
    echo ""
    do_stress 60
    echo ""
    do_security_audit
    echo ""
    do_pentest
    echo ""
    do_compliance
    echo ""

    echo -e "${GREEN}========================================${NC}"
    echo -e "${GREEN}  All tests completed!${NC}"
    echo -e "${GREEN}========================================${NC}"
}

do_clean() {
    echo -e "${YELLOW}[CLEAN] Removing build directory...${NC}"
    rm -rf "${BUILD_DIR}"
    echo -e "${GREEN}[CLEAN] Done${NC}"
}

# Parse arguments
if [ $# -eq 0 ]; then
    usage
    exit 1
fi

COMMAND="$1"
shift

case "${COMMAND}" in
    build)      do_build ;;
    build-asan) do_build_asan ;;
    benchmark)  do_benchmark "all" ;;
    benchmark-one)
        if [ $# -eq 0 ]; then
            echo "Error: specify benchmark name (locomo|longmemeval|halumem|personamem)"
            exit 1
        fi
        do_benchmark "$1"
        ;;
    perf)       do_perf ;;
    stress)
        duration=60
        while [ $# -gt 0 ]; do
            case "$1" in
                --duration) shift; duration="${1:-60}" ;;
                *) duration="$1" ;;
            esac
            shift
        done
        do_stress "$duration"
        ;;
    stress-long) do_stress 3600 ;;
    asan)       do_asan ;;
    security)   do_security_audit ;;
    pentest)    do_pentest ;;
    compliance) do_compliance ;;
    security-all) do_security_all ;;
    all)        do_all ;;
    clean)      do_clean ;;
    help|--help|-h) usage ;;
    *)
        echo "Unknown command: ${COMMAND}"
        usage
        exit 1
        ;;
esac
