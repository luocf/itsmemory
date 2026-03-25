#!/usr/bin/env python3
"""
Simple test to verify trip_flusher fix for PersonaMem benchmark.
This test verifies that EMUs are correctly indexed when on_trip_end is called.
"""

import sys
import time
import json
from datetime import datetime

sys.path.insert(0, 'benchmarks')
from neuromem_client import NeuroMemClient

def build_test_uco_json(context_id: str, trip_chain_id: str, user_id: str, content: str) -> str:
    """Build test UCO JSON."""
    uco = {
        "schema_version": "3.0",
        "context_id": context_id,
        "timestamp": datetime.utcnow().isoformat() + "Z",
        "trip_chain_id": trip_chain_id,
        "raw_text": content,
        "user": {
            "user_id": user_id,
            "passengers": [user_id],
        },
        "intent": {
            "parsed_action": "FACT_STORAGE",
            "confidence": 0.95,
        },
        "environment": {
            "time_of_day": "any",
            "day_of_week": "any",
            "location": {
                "geo_cluster": "any",
                "poi_nearby": [],
            },
            "cabin": {
                "temperature_c": 22.0,
                "humidity_pct": 50,
                "light_level": "normal",
            },
        },
        "vehicle_state": {
            "speed_kmh": 0,
            "battery_soc_pct": 90,
            "current_app": "memory_validation_system",
            "bluetooth_connected": False,
            "trip_duration_min": 0,
        },
        "affective_state": {
            "driver_mood": "neutral",
            "stress_level": 0.1,
            "fatigue_score": 0.0,
        },
        "recent_interactions": [],
        "oem_extensions": {
            "fact_category": "test",
            "is_verified_fact": True
        },
    }
    return json.dumps(uco, ensure_ascii=False)

def main():
    print("=" * 60)
    print("Testing trip_flusher fix for PersonaMem benchmark")
    print("=" * 60)
    
    # Connect to NeuroMem service
    client = NeuroMemClient(endpoint="localhost:50051")
    print("✓ Connected to NeuroMem service at localhost:50051")
    
    # Test 1: Store EMUs with correct trip lifecycle (on_trip_start -> process_context -> on_trip_end)
    print("\n[Test 1] Correct trip lifecycle (should work)")
    test_trip_id = "test_trip_fixed"
    test_user_id = "test_user_fixed"
    
    # Start trip
    client.on_trip_start(test_trip_id, test_user_id)
    print(f"✓ Called on_trip_start: {test_trip_id}")
    
    # Store some EMUs
    test_contents = [
        "用户喜欢喝咖啡",
        "用户的车位号是A123",
        "用户喜欢听轻音乐"
    ]
    
    for i, content in enumerate(test_contents):
        uco_json = build_test_uco_json(
            context_id=f"test_context_{i}",
            trip_chain_id=test_trip_id,
            user_id=test_user_id,
            content=content
        )
        response = client.process_context(uco_json)
        print(f"  Stored EMU {i+1}: {content} (error_code={response.error_code})")
        time.sleep(0.1)  # Small delay to ensure trip has duration
    
    # End trip (this should trigger indexing)
    client.on_trip_end(test_trip_id, test_user_id)
    print(f"✓ Called on_trip_end: {test_trip_id}")
    
    # Wait for indexing to complete
    time.sleep(1.0)
    
    # Test retrieval
    print("\n  Testing retrieval...")
    response = client.retrieve_memory(
        query="用户喜欢喝什么",
        user_id=test_user_id,
        max_results=5
    )
    
    if response.error_code == 0 and len(response.results) > 0:
        print(f"  ✓ Retrieved {len(response.results)} result(s)")
        for i, result in enumerate(response.results):
            print(f"    Result {i+1}: score={result.score:.4f}, snippet={result.snippet[:50]}")
    else:
        print(f"  ✗ Failed to retrieve results (error_code={response.error_code})")
    
    # Test 2: Store EMUs with INCORRECT trip lifecycle (all on_trip_start -> all on_trip_end)
    print("\n[Test 2] Incorrect trip lifecycle (should fail with old code)")
    test_trip_id_2 = "test_trip_broken"
    test_user_id_2 = "test_user_broken"
    
    # Start trip
    client.on_trip_start(test_trip_id_2, test_user_id_2)
    print(f"✓ Called on_trip_start: {test_trip_id_2}")
    
    # Immediately end trip (no EMUs stored yet)
    client.on_trip_end(test_trip_id_2, test_user_id_2)
    print(f"✓ Called on_trip_end: {test_trip_id_2} (trip duration ~0ms)")
    
    # Now try to store EMUs (but trip is already ended)
    test_contents_2 = ["用户喜欢看电影"]
    for i, content in enumerate(test_contents_2):
        uco_json = build_test_uco_json(
            context_id=f"test_context_broken_{i}",
            trip_chain_id=test_trip_id_2,
            user_id=test_user_id_2,
            content=content
        )
        response = client.process_context(uco_json)
        print(f"  Stored EMU {i+1}: {content} (error_code={response.error_code})")
    
    # Test retrieval (should fail because EMUs were not indexed)
    print("\n  Testing retrieval...")
    response = client.retrieve_memory(
        query="用户喜欢做什么",
        user_id=test_user_id_2,
        max_results=5
    )
    
    if response.error_code == 0 and len(response.results) > 0:
        print(f"  ⚠ Retrieved {len(response.results)} result(s) (unexpected)")
    else:
        print(f"  ✓ No results retrieved (expected, because EMUs were not indexed)")
    
    print("\n" + "=" * 60)
    print("Test completed!")
    print("=" * 60)

if __name__ == "__main__":
    main()
