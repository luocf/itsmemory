#!/usr/bin/env bash
# ============================================================
# NeuroMem-AI Dashboard DataFlow End-to-End Test
# 
# This script sends a sequence of simulated requests to the
# NeuroMem Dashboard API, exercising the full memory lifecycle:
#   1. Trip Start → ProcessContext (multiple scenarios) → RetrieveMemory → Trip End
#   2. Each request generates trace data visible in the Dashboard UI
#
# Usage:
#   1. Start the server:  ./build/neuromem_server -c config/neuromem.conf
#   2. Open browser:      http://127.0.0.1:9090/
#   3. Run this script:   bash scripts/test_dashboard_dataflow.sh
#
# Watch the Dashboard topology panel — you'll see animated data flow
# particles traversing the module graph in real-time!
# ============================================================

set -euo pipefail

BASE_URL="${NEUROMEM_DASHBOARD_URL:-http://127.0.0.1:9090}"
SIMULATE_URL="${BASE_URL}/api/v1/simulate"
OVERVIEW_URL="${BASE_URL}/api/v1/overview"
DATAFLOW_URL="${BASE_URL}/api/v1/dataflow"
TRACES_URL="${BASE_URL}/api/v1/traces"

GREEN='\033[0;32m'
CYAN='\033[0;36m'
YELLOW='\033[1;33m'
MAGENTA='\033[0;35m'
RED='\033[0;31m'
NC='\033[0m'
BOLD='\033[1m'

step=0
pass=0
fail=0

print_banner() {
    echo ""
    echo -e "${CYAN}╔══════════════════════════════════════════════════════════════╗${NC}"
    echo -e "${CYAN}║  ${BOLD}NeuroMem-AI Dashboard DataFlow E2E Test${NC}${CYAN}                    ║${NC}"
    echo -e "${CYAN}║  Watch the Dashboard at ${YELLOW}${BASE_URL}${NC}${CYAN}            ║${NC}"
    echo -e "${CYAN}╚══════════════════════════════════════════════════════════════╝${NC}"
    echo ""
}

run_step() {
    local description="$1"
    local delay="$2"
    shift 2
    step=$((step + 1))
    echo -e "${MAGENTA}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    echo -e "${BOLD}[Step ${step}]${NC} ${description}"
    echo -e "${MAGENTA}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"

    local response
    response=$(eval "$@" 2>&1) || true

    if echo "$response" | python3 -m json.tool > /dev/null 2>&1; then
        echo "$response" | python3 -m json.tool
        pass=$((pass + 1))
        echo -e "  ${GREEN}✓ OK${NC}"
    else
        echo "$response"
        fail=$((fail + 1))
        echo -e "  ${RED}✗ FAILED (not valid JSON)${NC}"
    fi

    echo ""
    if [ "$delay" != "0" ]; then
        echo -e "  ${YELLOW}⏳ Waiting ${delay}s for Dashboard animation...${NC}"
        sleep "$delay"
    fi
}

check_server() {
    echo -e "${YELLOW}Checking server at ${BASE_URL}...${NC}"
    if ! curl -s --connect-timeout 3 "${BASE_URL}" > /dev/null 2>&1; then
        echo -e "${RED}ERROR: Server not reachable at ${BASE_URL}${NC}"
        echo -e "${RED}Please start the server first:${NC}"
        echo -e "  ${CYAN}./build/neuromem_server -c config/neuromem.conf${NC}"
        exit 1
    fi
    echo -e "${GREEN}✓ Server is running${NC}"
    echo ""
}

# ============================================================
# Main
# ============================================================

print_banner
check_server

# --- Phase 1: Initial Overview ---
run_step "Initial system overview (before any requests)" 1 \
    "curl -s '${OVERVIEW_URL}'"

# --- Phase 2: Climate Control Scenario ---
run_step "Simulate: Climate Control — 'Set temperature to 22 degrees'" 3 \
    "curl -s -X POST -H 'Content-Type: application/json' -d '{\"uco_json\":{\"schema_version\":\"3.0\",\"context_id\":\"ctx_demo_climate_001\",\"trip_chain_id\":\"trip_demo_001\",\"user_id\":\"demo_driver\",\"parsed_action\":\"CLIMATE_ADJUST\",\"raw_text\":\"Set the temperature to 22 degrees\",\"confidence\":0.95,\"geo_cluster\":\"home_area\",\"time_of_day\":\"afternoon\",\"day_of_week\":\"weekday\",\"temperature_c\":28.0,\"humidity_pct\":65.0,\"speed_kmh\":0.0,\"driver_mood\":\"neutral\",\"stress_level\":0.1,\"fatigue_score\":0.0,\"passengers\":[]}}' '${SIMULATE_URL}'"

# --- Phase 3: Music Playback Scenario ---
run_step "Simulate: Music — 'Play some jazz music'" 3 \
    "curl -s -X POST -H 'Content-Type: application/json' -d '{\"uco_json\":{\"schema_version\":\"3.0\",\"context_id\":\"ctx_demo_music_001\",\"trip_chain_id\":\"trip_demo_001\",\"user_id\":\"demo_driver\",\"parsed_action\":\"MEDIA_CONTROL\",\"raw_text\":\"Play some jazz music\",\"confidence\":0.92,\"geo_cluster\":\"home_area\",\"time_of_day\":\"afternoon\",\"day_of_week\":\"weekday\",\"temperature_c\":22.0,\"humidity_pct\":50.0,\"speed_kmh\":60.0,\"driver_mood\":\"happy\",\"stress_level\":0.0,\"fatigue_score\":0.0,\"passengers\":[]}}' '${SIMULATE_URL}'"

# --- Phase 4: Navigation Scenario ---
run_step "Simulate: Navigation — 'Navigate to nearest coffee shop'" 3 \
    "curl -s -X POST -H 'Content-Type: application/json' -d '{\"uco_json\":{\"schema_version\":\"3.0\",\"context_id\":\"ctx_demo_nav_001\",\"trip_chain_id\":\"trip_demo_001\",\"user_id\":\"demo_driver\",\"parsed_action\":\"NAVIGATION\",\"raw_text\":\"Navigate to the nearest coffee shop\",\"confidence\":0.88,\"geo_cluster\":\"downtown\",\"time_of_day\":\"morning\",\"day_of_week\":\"weekday\",\"temperature_c\":18.0,\"humidity_pct\":40.0,\"speed_kmh\":40.0,\"driver_mood\":\"neutral\",\"stress_level\":0.3,\"fatigue_score\":0.2,\"passengers\":[\"Alice\"]}}' '${SIMULATE_URL}'"

# --- Phase 5: Emotional Scenario (Frustrated Driver) ---
run_step "Simulate: Frustrated driver — 'Why is it so hot in here?!'" 3 \
    "curl -s -X POST -H 'Content-Type: application/json' -d '{\"uco_json\":{\"schema_version\":\"3.0\",\"context_id\":\"ctx_demo_emotion_001\",\"trip_chain_id\":\"trip_demo_002\",\"user_id\":\"demo_driver\",\"parsed_action\":\"CLIMATE_ADJUST\",\"raw_text\":\"Why is it so hot in here?!\",\"confidence\":0.85,\"geo_cluster\":\"highway\",\"time_of_day\":\"afternoon\",\"day_of_week\":\"weekday\",\"temperature_c\":32.0,\"humidity_pct\":75.0,\"speed_kmh\":100.0,\"driver_mood\":\"frustrated\",\"stress_level\":0.8,\"fatigue_score\":0.4,\"passengers\":[\"Bob\",\"Charlie\"]}}' '${SIMULATE_URL}'"

# --- Phase 6: Memory Retrieval — Temperature Preferences ---
run_step "Retrieve Memory: 'temperature preferences'" 3 \
    "curl -s -X POST -H 'Content-Type: application/json' -d '{\"type\":\"retrieve_memory\",\"query\":\"temperature preferences\",\"user_id\":\"demo_driver\"}' '${SIMULATE_URL}'"

# --- Phase 7: Memory Retrieval — Music History ---
run_step "Retrieve Memory: 'jazz music history'" 3 \
    "curl -s -X POST -H 'Content-Type: application/json' -d '{\"type\":\"retrieve_memory\",\"query\":\"jazz music history\",\"user_id\":\"demo_driver\"}' '${SIMULATE_URL}'"

# --- Phase 8: Rapid-fire Scenario (Stress Test for Animation) ---
echo -e "${CYAN}${BOLD}[Rapid-fire Phase]${NC} Sending 5 quick requests to stress-test animations..."
echo ""

for i in 1 2 3 4 5; do
    run_step "Rapid-fire #${i}: Quick climate request" 1 \
        "curl -s -X POST -H 'Content-Type: application/json' -d '{\"uco_json\":{\"schema_version\":\"3.0\",\"context_id\":\"ctx_rapid_${i}\",\"trip_chain_id\":\"trip_rapid\",\"user_id\":\"demo_driver\",\"parsed_action\":\"CLIMATE_ADJUST\",\"raw_text\":\"Set temp to $((18 + i)) degrees\",\"confidence\":0.9,\"geo_cluster\":\"home_area\",\"time_of_day\":\"evening\",\"day_of_week\":\"weekend\",\"temperature_c\":$((25 + i)).0,\"humidity_pct\":50.0,\"speed_kmh\":0.0,\"driver_mood\":\"neutral\",\"stress_level\":0.1,\"fatigue_score\":0.0,\"passengers\":[]}}' '${SIMULATE_URL}'"
done

# --- Phase 9: Final Overview ---
run_step "Final system overview (after all requests)" 1 \
    "curl -s '${OVERVIEW_URL}'"

# --- Phase 10: Check Data Flow ---
run_step "Data flow animation data (latest trace)" 0 \
    "curl -s '${DATAFLOW_URL}'"

# --- Phase 11: Check Trace List ---
run_step "Recent traces list" 0 \
    "curl -s '${TRACES_URL}?count=20'"

# ============================================================
# Summary
# ============================================================
echo ""
echo -e "${CYAN}╔══════════════════════════════════════════════════════════════╗${NC}"
echo -e "${CYAN}║  ${BOLD}Test Summary${NC}${CYAN}                                                ║${NC}"
echo -e "${CYAN}╠══════════════════════════════════════════════════════════════╣${NC}"
echo -e "${CYAN}║${NC}  Total Steps: ${BOLD}${step}${NC}"
echo -e "${CYAN}║${NC}  Passed:      ${GREEN}${BOLD}${pass}${NC}"
echo -e "${CYAN}║${NC}  Failed:      ${RED}${BOLD}${fail}${NC}"
echo -e "${CYAN}╠══════════════════════════════════════════════════════════════╣${NC}"
if [ "$fail" -eq 0 ]; then
    echo -e "${CYAN}║${NC}  ${GREEN}${BOLD}✓ ALL TESTS PASSED${NC}"
else
    echo -e "${CYAN}║${NC}  ${RED}${BOLD}✗ SOME TESTS FAILED${NC}"
fi
echo -e "${CYAN}╠══════════════════════════════════════════════════════════════╣${NC}"
echo -e "${CYAN}║${NC}  ${YELLOW}Open ${BASE_URL} to see the Dashboard!${NC}"
echo -e "${CYAN}╚══════════════════════════════════════════════════════════════╝${NC}"
echo ""
