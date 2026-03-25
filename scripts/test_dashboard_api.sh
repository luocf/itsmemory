#!/usr/bin/env bash
# NeuroMem-AI Ultimate — Introspection Dashboard API Test
# Usage: ./scripts/test_dashboard_api.sh [host:port]
#
# Prerequisites: curl, jq (optional, for pretty-printing)

set -euo pipefail

BASE_URL="http://${1:-127.0.0.1:9090}"
PASS=0
FAIL=0
TOTAL=0

GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[0;33m'
CYAN='\033[0;36m'
NC='\033[0m'

print_header() {
    echo ""
    echo -e "${CYAN}╔══════════════════════════════════════════════════════════╗${NC}"
    echo -e "${CYAN}║  NeuroMem-AI — Introspection Dashboard API Test        ║${NC}"
    echo -e "${CYAN}║  Target: ${BASE_URL}                          ║${NC}"
    echo -e "${CYAN}╚══════════════════════════════════════════════════════════╝${NC}"
    echo ""
}

run_test() {
    local test_name="$1"
    local method="$2"
    local path="$3"
    local expect_status="${4:-200}"
    local body="${5:-}"

    TOTAL=$((TOTAL + 1))
    echo -n "  [$TOTAL] $test_name ... "

    local curl_args=(-s -o /tmp/nm_test_response.txt -w "%{http_code}" -X "$method")
    if [ -n "$body" ]; then
        curl_args+=(-H "Content-Type: application/json" -d "$body")
    fi

    local status_code
    if status_code=$(curl "${curl_args[@]}" "${BASE_URL}${path}" 2>/dev/null); then
        if [ "$status_code" = "$expect_status" ]; then
            echo -e "${GREEN}PASS${NC} (HTTP $status_code)"
            PASS=$((PASS + 1))

            # Show response preview for JSON endpoints
            if echo "$path" | grep -q "/api/"; then
                local preview
                if command -v jq &>/dev/null; then
                    preview=$(jq -c '.' /tmp/nm_test_response.txt 2>/dev/null | head -c 120)
                else
                    preview=$(head -c 120 /tmp/nm_test_response.txt)
                fi
                echo -e "        ${YELLOW}→ ${preview}...${NC}"
            fi
        else
            echo -e "${RED}FAIL${NC} (expected $expect_status, got $status_code)"
            FAIL=$((FAIL + 1))
            head -c 200 /tmp/nm_test_response.txt 2>/dev/null
            echo ""
        fi
    else
        echo -e "${RED}FAIL${NC} (connection refused)"
        FAIL=$((FAIL + 1))
    fi
}

print_header

# Check connectivity
echo -e "${CYAN}### Connectivity Check ###${NC}"
if ! curl -s -o /dev/null -w "" "${BASE_URL}/" 2>/dev/null; then
    echo -e "${RED}Error: Cannot connect to ${BASE_URL}${NC}"
    echo -e "Make sure the server is running with Introspection enabled:"
    echo -e "  ./scripts/build_and_run.sh --introspection"
    exit 1
fi
echo -e "  ${GREEN}Connected to ${BASE_URL}${NC}"
echo ""

echo -e "${CYAN}### Test Suite 1: Dashboard Pages ###${NC}"

run_test "Dashboard HTML page" "GET" "/" "200"
run_test "Static CSS" "GET" "/static/dashboard.css" "200"
run_test "Static JS" "GET" "/static/dashboard.js" "200"

echo ""
echo -e "${CYAN}### Test Suite 2: System Overview API ###${NC}"

run_test "System Overview" "GET" "/api/v1/overview" "200"
run_test "Component Topology" "GET" "/api/v1/topology" "200"
run_test "System Metrics" "GET" "/api/v1/metrics" "200"
run_test "Memory Usage" "GET" "/api/v1/memory" "200"
run_test "Data Flow" "GET" "/api/v1/dataflow" "200"

echo ""
echo -e "${CYAN}### Test Suite 3: Trace API ###${NC}"

run_test "List Traces" "GET" "/api/v1/traces" "200"
run_test "List Traces (filtered)" "GET" "/api/v1/traces?type=process_context&limit=5" "200"

echo ""
echo -e "${CYAN}### Test Suite 4: Configuration API ###${NC}"

run_test "Update Tracing Config" "POST" "/api/v1/config/tracing" "200" \
    '{"trace_process_context":true,"trace_retrieve_memory":true,"trace_provide_feedback":true}'

echo ""
echo -e "${CYAN}### Test Suite 5: Error Handling ###${NC}"

run_test "404 Not Found" "GET" "/api/v1/nonexistent" "404"

# Summary
echo ""
echo -e "${CYAN}══════════════════════════════════════════════════════════${NC}"
echo -e "  Results: ${GREEN}${PASS} passed${NC}, ${RED}${FAIL} failed${NC}, ${TOTAL} total"
echo -e "${CYAN}══════════════════════════════════════════════════════════${NC}"

# Cleanup
rm -f /tmp/nm_test_response.txt

if [ "$FAIL" -gt 0 ]; then
    exit 1
fi
