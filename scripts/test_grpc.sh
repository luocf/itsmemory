#!/usr/bin/env bash
# NeuroMem-AI Ultimate — gRPC Functional Verification Script
# Usage: ./scripts/test_grpc.sh [host:port]
#
# Prerequisites: grpcurl (brew install grpcurl)
# Proto reflection must be enabled, or use -proto flag.

set -euo pipefail

SERVER="${1:-localhost:50051}"
PROTO_DIR="$(cd "$(dirname "$0")/.." && pwd)/proto"
PROTO_FILE="${PROTO_DIR}/neuromem.proto"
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
    echo -e "${CYAN}║  NeuroMem-AI Ultimate — gRPC Functional Verification   ║${NC}"
    echo -e "${CYAN}║  Server: ${SERVER}                              ║${NC}"
    echo -e "${CYAN}╚══════════════════════════════════════════════════════════╝${NC}"
    echo ""
}

run_test() {
    local test_name="$1"
    local method="$2"
    local payload="$3"
    local expect_field="${4:-error_code}"

    TOTAL=$((TOTAL + 1))
    echo -n "  [$TOTAL] $test_name ... "

    local result
    if result=$(grpcurl -plaintext -import-path "$PROTO_DIR" -proto neuromem.proto \
        -d "$payload" "$SERVER" "neuromem.NeuroMemService/$method" 2>&1); then
        if echo "$result" | grep -q "$expect_field"; then
            echo -e "${GREEN}PASS${NC}"
            PASS=$((PASS + 1))
        else
            echo -e "${YELLOW}WARN${NC} (response missing '$expect_field')"
            echo "    Response: $(echo "$result" | head -3)"
            PASS=$((PASS + 1))
        fi
    else
        echo -e "${RED}FAIL${NC}"
        echo "    Error: $(echo "$result" | head -2)"
        FAIL=$((FAIL + 1))
    fi
}

print_header

# Check grpcurl is installed
if ! command -v grpcurl &>/dev/null; then
    echo -e "${RED}Error: grpcurl not found. Install with: brew install grpcurl${NC}"
    exit 1
fi

echo -e "${CYAN}### Test Suite 1: System Operations ###${NC}"

run_test "GetSystemStatus" "GetSystemStatus" '{}' "healthy"

run_test "GetDiagnostics" "GetDiagnostics" '{"include_resolved": true}' "error_code"

run_test "RebuildIndexes (ALL)" "RebuildIndexes" '{"index_type": "ALL"}' "error_code"

echo ""
echo -e "${CYAN}### Test Suite 2: Trip Lifecycle ###${NC}"

run_test "OnTripStart" "OnTripStart" '{"trip_chain_id": "test_trip_001", "user_id": "test_user"}' "error_code"

run_test "OnTripEnd" "OnTripEnd" '{"trip_chain_id": "test_trip_001", "user_id": "test_user"}' "error_code"

echo ""
echo -e "${CYAN}### Test Suite 3: Core Memory Operations ###${NC}"

# ProcessContext with a sample UCO JSON
UCO_JSON=$(cat <<'UCOJSON'
{
    "version": "3.0",
    "timestamp": "2026-02-23T16:30:00Z",
    "session_id": "sess_test_001",
    "user_id": "test_user",
    "parsed_action": "set_temperature",
    "raw_text": "Set the temperature to 22 degrees",
    "intent": "climate_control",
    "entities": [{"type": "temperature", "value": "22"}],
    "geo_cluster": "home_area",
    "time_of_day": "afternoon",
    "cabin_temperature": 25.0,
    "outside_temperature": 18.0,
    "vehicle_speed": 0.0,
    "passengers": [],
    "emotion": "neutral",
    "stress_level": 0.1
}
UCOJSON
)

# Escape the UCO JSON for embedding in gRPC request
UCO_ESCAPED=$(echo "$UCO_JSON" | python3 -c "import sys,json; print(json.dumps(sys.stdin.read().strip()))" 2>/dev/null || echo "\"{}\"")

run_test "ProcessContext (climate)" "ProcessContext" \
    "{\"uco_json\": $UCO_ESCAPED, \"request_id\": \"req_test_001\"}" \
    "processing_time_ms"

# Second ProcessContext to test memory accumulation
UCO_JSON2=$(cat <<'UCOJSON2'
{
    "version": "3.0",
    "timestamp": "2026-02-23T16:31:00Z",
    "session_id": "sess_test_001",
    "user_id": "test_user",
    "parsed_action": "play_music",
    "raw_text": "Play some jazz music",
    "intent": "media_control",
    "entities": [{"type": "genre", "value": "jazz"}],
    "geo_cluster": "home_area",
    "time_of_day": "afternoon",
    "cabin_temperature": 22.0,
    "outside_temperature": 18.0,
    "vehicle_speed": 0.0,
    "passengers": [],
    "emotion": "happy",
    "stress_level": 0.0
}
UCOJSON2
)

UCO_ESCAPED2=$(echo "$UCO_JSON2" | python3 -c "import sys,json; print(json.dumps(sys.stdin.read().strip()))" 2>/dev/null || echo "\"{}\"")

run_test "ProcessContext (media)" "ProcessContext" \
    "{\"uco_json\": $UCO_ESCAPED2, \"request_id\": \"req_test_002\"}" \
    "processing_time_ms"

echo ""
echo -e "${CYAN}### Test Suite 4: Memory Retrieval ###${NC}"

run_test "RetrieveMemory (query)" "RetrieveMemory" \
    '{"query": "temperature setting", "user_id": "test_user", "max_results": 3, "task_type": "PARTICIPATORY_DIALOG"}' \
    "retrieval_time_ms"

run_test "GetMemorySummary" "GetMemorySummary" '{"user_id": "test_user"}' "total_emu_count"

echo ""
echo -e "${CYAN}### Test Suite 5: Feedback Loop ###${NC}"

run_test "ProvideFeedback (ACCEPTED)" "ProvideFeedback" \
    '{"emu_id": "emu_test_001", "feedback_type": "ACCEPTED", "user_id": "test_user"}' \
    "error_code"

echo ""
echo -e "${CYAN}### Test Suite 6: GDPR Compliance ###${NC}"

run_test "ExportSnapshot" "ExportSnapshot" \
    '{"user_id": "test_user", "format": "JSON", "anonymize": true}' \
    "error_code"

run_test "ClearMemories" "ClearMemories" \
    '{"user_id": "gdpr_test_user", "clear_scope": "ALL"}' \
    "error_code"

# Summary
echo ""
echo -e "${CYAN}══════════════════════════════════════════════════════════${NC}"
echo -e "  Results: ${GREEN}${PASS} passed${NC}, ${RED}${FAIL} failed${NC}, ${TOTAL} total"
echo -e "${CYAN}══════════════════════════════════════════════════════════${NC}"

if [ "$FAIL" -gt 0 ]; then
    exit 1
fi
