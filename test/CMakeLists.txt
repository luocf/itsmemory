# ============================================================
# NeuroMem-AI Test Suite CMake Configuration
# Sprint 14: Benchmark + Performance + Stress Tests
# ============================================================

# ============================================================
# Benchmark Runner (six adapters: LoCoMo, LongMemEval, HaluMem, PersonaMem v2, Performance, MultimodalMemory)
# ============================================================
if(NEUROMEM_BUILD_BENCHMARKS OR NEUROMEM_BUILD_TESTS)
    add_executable(neuromem_benchmark
        benchmark/benchmark_main.cpp
        benchmark/locomo_adapter.cpp
        benchmark/longmemeval_adapter.cpp
        benchmark/halumem_adapter.cpp
        benchmark/personamem_adapter.cpp
        benchmark/performance_adapter.cpp
        benchmark/multimodal_memory_adapter.cpp
    )
    target_include_directories(neuromem_benchmark PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/test/benchmark
    )
    target_link_libraries(neuromem_benchmark PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_benchmark PRIVATE neuromem_introspection)
    endif()

    # Performance Runner
    add_executable(neuromem_perf
        performance/performance_runner.cpp
    )
    target_include_directories(neuromem_perf PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(neuromem_perf PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_perf PRIVATE neuromem_introspection)
    endif()

    # Stress Test Runner
    add_executable(neuromem_stress
        stress/stress_runner.cpp
    )
    target_include_directories(neuromem_stress PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(neuromem_stress PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_stress PRIVATE neuromem_introspection)
    endif()
    # Stress tests use std::thread
    find_package(Threads REQUIRED)
    target_link_libraries(neuromem_stress PRIVATE Threads::Threads)

    # CTest integration
    add_test(NAME benchmark_locomo COMMAND neuromem_benchmark --benchmark locomo)
    add_test(NAME benchmark_longmemeval COMMAND neuromem_benchmark --benchmark longmemeval)
    add_test(NAME benchmark_halumem COMMAND neuromem_benchmark --benchmark halumem)
    add_test(NAME benchmark_personamem COMMAND neuromem_benchmark --benchmark personamem)
    add_test(NAME benchmark_performance COMMAND neuromem_benchmark --benchmark performance)
    add_test(NAME benchmark_multimodal COMMAND neuromem_benchmark --benchmark multimodal)
    add_test(NAME performance_baseline COMMAND neuromem_perf)
    add_test(NAME stress_quick COMMAND neuromem_stress --duration 10)
    add_test(NAME stress_full COMMAND neuromem_stress --duration 60)

    # ============================================================
    # Security Audit Runner (Sprint 15)
    # ============================================================
    add_executable(neuromem_security_audit
        security/security_audit.cpp
    )
    target_include_directories(neuromem_security_audit PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(neuromem_security_audit PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_security_audit PRIVATE neuromem_introspection)
    endif()

    # Penetration Test Runner (Sprint 15)
    add_executable(neuromem_pentest
        security/penetration_test.cpp
    )
    target_include_directories(neuromem_pentest PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(neuromem_pentest PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_pentest PRIVATE neuromem_introspection)
    endif()
    find_package(Threads REQUIRED)
    target_link_libraries(neuromem_pentest PRIVATE Threads::Threads)

    # CTest integration for security tests
    add_test(NAME security_audit COMMAND neuromem_security_audit)
    add_test(NAME penetration_test COMMAND neuromem_pentest)

    # ============================================================
    # Compliance Verification Runner (Sprint 16)
    # ============================================================
    add_executable(neuromem_compliance
        security/compliance_test.cpp
    )
    target_include_directories(neuromem_compliance PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(neuromem_compliance PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_compliance PRIVATE neuromem_introspection)
    endif()

    # CTest integration for compliance tests
    add_test(NAME compliance_gdpr_ccpa_pipl COMMAND neuromem_compliance)

    # ============================================================
    # Integration Test (direct NeuroMemService API end-to-end)
    # ============================================================
    add_executable(neuromem_integration
        integration_test.cpp
    )
    target_include_directories(neuromem_integration PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(neuromem_integration PRIVATE
        neuromem_service_lib
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(neuromem_integration PRIVATE neuromem_introspection)
    endif()

    add_test(NAME integration_e2e COMMAND neuromem_integration)
endif()

# ============================================================
# GTest-based unit tests (if GTest available)
# ============================================================
if(GTest_FOUND)
    message(STATUS "GTest found, building unit test targets")

    # UserProfileStore unit tests
    add_executable(test_user_profile_store
        unit/user_profile_store_test.cpp
    )
    target_include_directories(test_user_profile_store PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_user_profile_store PRIVATE
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(test_user_profile_store PRIVATE neuromem_introspection)
    endif()
    add_test(NAME unit_user_profile_store COMMAND test_user_profile_store)

    # UserProfileEngine unit tests
    add_executable(test_user_profile_engine
        unit/user_profile_engine_test.cpp
    )
    target_include_directories(test_user_profile_engine PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_user_profile_engine PRIVATE
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(test_user_profile_engine PRIVATE neuromem_introspection)
    endif()
    add_test(NAME unit_user_profile_engine COMMAND test_user_profile_engine)

    # FusionRanker preference boost unit tests
    add_executable(test_fusion_ranker_preference
        unit/fusion_ranker_preference_test.cpp
    )
    target_include_directories(test_fusion_ranker_preference PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_fusion_ranker_preference PRIVATE
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(test_fusion_ranker_preference PRIVATE neuromem_introspection)
    endif()
    add_test(NAME unit_fusion_ranker_preference COMMAND test_fusion_ranker_preference)

    add_executable(test_entity_graph_store
        unit/entity_graph_store_test.cpp
    )
    target_include_directories(test_entity_graph_store PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_entity_graph_store PRIVATE
        neuromem_engine
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_entity_graph_store COMMAND test_entity_graph_store)

    add_executable(test_fusion_ranker_graph
        unit/fusion_ranker_graph_test.cpp
    )
    target_include_directories(test_fusion_ranker_graph PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_fusion_ranker_graph PRIVATE
        neuromem_engine
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_fusion_ranker_graph COMMAND test_fusion_ranker_graph)

    add_executable(test_retrieval_mode
        unit/retrieval_mode_test.cpp
    )
    target_include_directories(test_retrieval_mode PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_retrieval_mode PRIVATE
        neuromem_common
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_retrieval_mode COMMAND test_retrieval_mode)

    add_executable(test_platform_adapter
        unit/platform_adapter_test.cpp
    )
    target_include_directories(test_platform_adapter PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_platform_adapter PRIVATE
        neuromem_adapter
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_platform_adapter COMMAND test_platform_adapter)

    add_executable(test_rco_platform_enrich
        unit/rco_platform_enrich_test.cpp
    )
    target_include_directories(test_rco_platform_enrich PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_rco_platform_enrich PRIVATE
        neuromem_adapter
        neuromem_core
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_rco_platform_enrich COMMAND test_rco_platform_enrich)

    add_executable(test_embodiment_service
        unit/embodiment_service_test.cpp
    )
    target_include_directories(test_embodiment_service PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_embodiment_service PRIVATE
        neuromem_adapter
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_embodiment_service COMMAND test_embodiment_service)

    # In-process Agent 14–17 memory capabilities (no gRPC / no localhost)
    add_executable(test_robot_memory_capability_service
        unit/robot_memory_capability_service_test.cpp
    )
    target_include_directories(test_robot_memory_capability_service PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_robot_memory_capability_service PRIVATE
        neuromem_adapter
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_robot_memory_capability_service
             COMMAND test_robot_memory_capability_service)

    add_executable(test_robot_resource_probe
        unit/robot_resource_probe_test.cpp
    )
    target_include_directories(test_robot_resource_probe PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_robot_resource_probe PRIVATE
        neuromem_adapter
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_robot_resource_probe COMMAND test_robot_resource_probe)

    add_executable(test_attention_gate_overlay
        unit/attention_gate_overlay_test.cpp
    )
    target_include_directories(test_attention_gate_overlay PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_attention_gate_overlay PRIVATE
        neuromem_core
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME unit_attention_gate_overlay COMMAND test_attention_gate_overlay)

    # Config user_profile section unit tests
    add_executable(test_config_user_profile
        unit/config_user_profile_test.cpp
    )
    target_include_directories(test_config_user_profile PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_config_user_profile PRIVATE
        neuromem_service_lib
        GTest::gtest
        GTest::gtest_main
    )
    if(NEUROMEM_ENABLE_INTROSPECTION AND TARGET neuromem_introspection)
        target_link_libraries(test_config_user_profile PRIVATE neuromem_introspection)
    endif()
    add_test(NAME unit_config_user_profile COMMAND test_config_user_profile)
endif()
