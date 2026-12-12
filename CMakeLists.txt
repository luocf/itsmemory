cmake_minimum_required(VERSION 3.16)
project(NeuroMemAI VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Build options
option(NEUROMEM_BUILD_TESTS "Build unit tests" OFF)
option(NEUROMEM_BUILD_BENCHMARKS "Build performance benchmarks" OFF)
option(NEUROMEM_ENABLE_SANITIZERS "Enable address/undefined sanitizers" OFF)
option(NEUROMEM_USE_HSM "Use Hardware Security Module" OFF)
option(NEUROMEM_USE_GRPC "Enable gRPC support (requires protobuf + grpc)" ON)
option(NEUROMEM_ENABLE_INTROSPECTION "Enable runtime introspection dashboard" OFF)

# Compiler warnings
add_compile_options(
    -Wall -Wextra -Wpedantic
    -Wno-unused-parameter
    -Wno-missing-field-initializers
    -Werror=return-type
)

if(NEUROMEM_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# ============================================================
# Build third-party dependencies from source (cross-platform)
# ============================================================
# All dependencies are built from thirdparty/ for reproducible
# cross-platform builds (Linux x86/ARM, macOS, QNX).
# System-installed libraries are used as fallback only.
# ============================================================

add_subdirectory(thirdparty)

# ============================================================
# Homebrew prefix detection (macOS) — fallback for deps not
# yet in thirdparty (OpenSSL, gRPC)
# ============================================================
if(APPLE)
    execute_process(
        COMMAND brew --prefix
        OUTPUT_VARIABLE HOMEBREW_PREFIX
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(HOMEBREW_PREFIX)
        message(STATUS "Homebrew prefix: ${HOMEBREW_PREFIX}")
        list(APPEND CMAKE_PREFIX_PATH
            "${HOMEBREW_PREFIX}"
            "${HOMEBREW_PREFIX}/opt/openssl@3"
        )
        set(OPENSSL_ROOT_DIR "${HOMEBREW_PREFIX}/opt/openssl@3" CACHE PATH "OpenSSL root")
    endif()
endif()

# ============================================================
# Dependencies resolved via thirdparty (always available)
# ============================================================

# SQLite3 — from thirdparty/sqlite3 (amalgamation)
# Target: SQLite::SQLite3 (alias defined in thirdparty/sqlite3/CMakeLists.txt)
if(TARGET SQLite::SQLite3)
    set(SQLite3_FOUND TRUE)
    message(STATUS "SQLite3: using thirdparty source build")
else()
    message(STATUS "SQLite3: thirdparty build not available, using stub")
    add_compile_definitions(NEUROMEM_SQLITE_STUB=1)
endif()

# nlohmann/json — from thirdparty/nlohmann_json (header-only)
# Target: nlohmann_json::nlohmann_json (alias)
if(TARGET nlohmann_json::nlohmann_json)
    set(nlohmann_json_FOUND TRUE)
    message(STATUS "nlohmann/json: using thirdparty header-only")
else()
    message(STATUS "nlohmann/json: thirdparty not available, using built-in parser")
    add_compile_definitions(NEUROMEM_JSON_STUB=1)
endif()

# spdlog — from thirdparty/spdlog (header-only)
# Target: spdlog::spdlog (alias)
if(TARGET spdlog::spdlog)
    set(spdlog_FOUND TRUE)
    message(STATUS "spdlog: using thirdparty header-only")
else()
    message(STATUS "spdlog: thirdparty not available, using built-in logger")
    add_compile_definitions(NEUROMEM_SPDLOG_STUB=1)
endif()

# FAISS — from thirdparty/faiss (source or stub)
# Target: faiss (alias from thirdparty/faiss/CMakeLists.txt)
# Note: NEUROMEM_FAISS_STUB is defined by the stub's CMakeLists.txt
#       when real FAISS source is not available
if(TARGET faiss)
    set(faiss_FOUND TRUE)
    message(STATUS "FAISS: using thirdparty build")
else()
    set(faiss_FOUND FALSE)
    message(STATUS "FAISS: not available")
    add_compile_definitions(NEUROMEM_FAISS_STUB=1)
endif()

# ============================================================
# Dependencies still using system find_package (to be migrated)
# ============================================================

# gRPC + Protobuf (optional, system-installed)
if(NEUROMEM_USE_GRPC)
    # Find gRPC first to avoid protobuf version conflicts
    find_package(gRPC CONFIG QUIET)
    if(gRPC_FOUND)
        message(STATUS "Using gRPC from CMake config")
        # When using gRPC from CMake config, protobuf is already included
        # Don't call find_package(Protobuf) separately to avoid conflicts
    else()
        message(STATUS "gRPC CONFIG not found, falling back to pkg-config")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(GRPC REQUIRED grpc++ grpc)
        # Find protobuf separately only when using pkg-config
        find_package(Protobuf REQUIRED)
    endif()

    set(PROTO_DIR ${CMAKE_SOURCE_DIR}/proto)
    set(PROTO_GEN_DIR ${CMAKE_BINARY_DIR}/generated)
    file(MAKE_DIRECTORY ${PROTO_GEN_DIR})

    set(PROTO_FILES ${PROTO_DIR}/neuromem.proto)
    foreach(PROTO_FILE ${PROTO_FILES})
        get_filename_component(PROTO_NAME ${PROTO_FILE} NAME_WE)
        list(APPEND PROTO_SRCS ${PROTO_GEN_DIR}/${PROTO_NAME}.pb.cc)
        list(APPEND PROTO_HDRS ${PROTO_GEN_DIR}/${PROTO_NAME}.pb.h)
        list(APPEND GRPC_SRCS ${PROTO_GEN_DIR}/${PROTO_NAME}.grpc.pb.cc)
        list(APPEND GRPC_HDRS ${PROTO_GEN_DIR}/${PROTO_NAME}.grpc.pb.h)
    endforeach()

    add_custom_command(
        OUTPUT ${PROTO_SRCS} ${PROTO_HDRS} ${GRPC_SRCS} ${GRPC_HDRS}
        COMMAND protobuf::protoc
            --proto_path=${PROTO_DIR}
            --cpp_out=${PROTO_GEN_DIR}
            --grpc_out=${PROTO_GEN_DIR}
            --plugin=protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>
            ${PROTO_FILES}
        DEPENDS ${PROTO_FILES}
        COMMENT "Generating protobuf/gRPC sources"
    )

    add_library(neuromem_proto STATIC ${PROTO_SRCS} ${GRPC_SRCS})
    target_include_directories(neuromem_proto PUBLIC ${PROTO_GEN_DIR})
    target_link_libraries(neuromem_proto PUBLIC protobuf::libprotobuf gRPC::grpc++)
    add_compile_definitions(NEUROMEM_HAS_GRPC=1)
else()
    message(STATUS "gRPC disabled, using standalone mode")
    add_compile_definitions(NEUROMEM_GRPC_STUB=1)
endif()

# OpenSSL (optional, system-installed — will migrate to mbedTLS later)
find_package(OpenSSL QUIET)
if(NOT OpenSSL_FOUND)
    message(STATUS "OpenSSL not found, using built-in crypto stubs")
    add_compile_definitions(NEUROMEM_OPENSSL_STUB=1)
endif()

# ============================================================
# Library targets
# ============================================================

# Common library
set(COMMON_SRCS
    src/common/config.cpp
    src/common/circuit_breaker.cpp
    src/common/watchdog.cpp
)
add_library(neuromem_common STATIC ${COMMON_SRCS})
target_include_directories(neuromem_common PUBLIC ${CMAKE_SOURCE_DIR}/src)
if(NEUROMEM_USE_GRPC)
    target_link_libraries(neuromem_common PUBLIC neuromem_proto)
endif()
# SQLite3 (from thirdparty or system)
if(TARGET SQLite::SQLite3)
    target_link_libraries(neuromem_common PUBLIC SQLite::SQLite3)
endif()
# OpenSSL (system only, will migrate to mbedTLS)
if(OpenSSL_FOUND)
    target_link_libraries(neuromem_common PUBLIC OpenSSL::SSL OpenSSL::Crypto)
endif()
# spdlog (from thirdparty or system)
if(TARGET spdlog::spdlog)
    target_link_libraries(neuromem_common PUBLIC spdlog::spdlog)
endif()
# nlohmann/json (from thirdparty or system)
if(TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(neuromem_common PUBLIC nlohmann_json::nlohmann_json)
endif()

# Core library (perceptual cache + working memory + LTM stores)
set(CORE_SRCS
    src/core/long_term_memory/conversation_memory_store.cpp
    src/core/long_term_memory/emu_store.cpp
    src/core/long_term_memory/encrypted_storage.cpp
    src/core/long_term_memory/profile_store.cpp
    src/core/long_term_memory/profile_updater.cpp
    src/core/long_term_memory/skill_store.cpp
    src/core/long_term_memory/smk_store.cpp
    src/core/long_term_memory/user_profile_store.cpp
    src/core/long_term_memory/visual_memory_store.cpp
    src/core/perceptual_cache/attention_gate.cpp
    src/core/perceptual_cache/noise_pruner.cpp
    src/core/perceptual_cache/snapshot_manager.cpp
    src/core/perceptual_cache/uco_validator.cpp
    src/core/working_memory/central_executive.cpp
    src/core/working_memory/multi_scale_summarizer.cpp
)
add_library(neuromem_core STATIC ${CORE_SRCS})
target_include_directories(neuromem_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(neuromem_core PUBLIC neuromem_common)

# Engine library (lifecycle + CAR + forgetting + meta-memory)
set(ENGINE_SRCS
    src/engine/car_retrieval/context_compressor.cpp
    src/engine/car_retrieval/fingerprint_matcher.cpp
    src/engine/car_retrieval/fusion_ranker.cpp
    src/engine/car_retrieval/keyword_searcher.cpp
    src/engine/car_retrieval/vector_searcher.cpp
    src/engine/entity_graph/entity_graph_store.cpp
    src/engine/entity_graph/graph_searcher.cpp
    src/engine/engram_lifecycle/consolidation_trigger.cpp
    src/engine/engram_lifecycle/dbscan_reorganizer.cpp
    src/engine/engram_lifecycle/emu_generator.cpp
    src/engine/engram_lifecycle/preference_conflict_detector.cpp
    src/engine/engram_lifecycle/smk_builder.cpp
    src/engine/engram_lifecycle/state_machine.cpp
    src/engine/engram_lifecycle/strength_updater.cpp
    src/engine/forgetting/compliance_cleaner.cpp
    src/engine/forgetting/decay_scheduler.cpp
    src/engine/forgetting/value_assessor.cpp
    src/engine/index_healer.cpp
    src/engine/meta_memory/confidence_estimator.cpp
    src/engine/meta_memory/evidence_checker.cpp
    src/engine/meta_memory/trust_weighter.cpp
    src/engine/user_profile/user_profile_engine.cpp
)
add_library(neuromem_engine STATIC ${ENGINE_SRCS})
target_include_directories(neuromem_engine PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(neuromem_engine PUBLIC neuromem_core)
# FAISS (from thirdparty source or stub)
if(TARGET faiss)
    target_link_libraries(neuromem_engine PUBLIC faiss)
endif()

# Security library (privacy + trip flusher + HMAC + audit)
set(SECURITY_SRCS
    src/security/audit_logger.cpp
    src/security/hmac_verifier.cpp
    src/security/privacy_controller.cpp
    src/security/trip_flusher.cpp
)
add_library(neuromem_security STATIC ${SECURITY_SRCS})
target_include_directories(neuromem_security PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(neuromem_security PUBLIC neuromem_common)

# Service library (gRPC service + request validator + response builder)
set(SERVICE_SRCS
    src/service/grpc_server.cpp
    src/service/neuromem_service.cpp
    src/service/request_validator.cpp
    src/service/response_builder.cpp
)
add_library(neuromem_service_lib STATIC ${SERVICE_SRCS})
target_include_directories(neuromem_service_lib PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(neuromem_service_lib PUBLIC
    neuromem_core
    neuromem_engine
    neuromem_security
)

# OEM Adapter library
set(ADAPTER_SRCS
    src/oem/oem_adapter.cpp
    src/platform/platform_adapter.cpp
)
add_library(neuromem_adapter STATIC ${ADAPTER_SRCS})
target_include_directories(neuromem_adapter PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(neuromem_adapter PUBLIC neuromem_common)

# Introspection library (optional, compile-time strippable)
if(NEUROMEM_ENABLE_INTROSPECTION)
    add_compile_definitions(NEUROMEM_ENABLE_INTROSPECTION=1)

    set(INTROSPECTION_SRCS
        src/introspection/embedded_resources.cpp
        src/introspection/introspection_http_server.cpp
        src/introspection/runtime_introspector.cpp
        src/introspection/span_recorder.cpp
        src/introspection/trace_collector.cpp
    )
    add_library(neuromem_introspection STATIC ${INTROSPECTION_SRCS})
    target_include_directories(neuromem_introspection PUBLIC ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(neuromem_introspection PUBLIC neuromem_common)

    message(STATUS "  Introspection Dashboard: ENABLED (port 9090)")
else()
    message(STATUS "  Introspection Dashboard: DISABLED")
endif()

# Main executable
add_executable(neuromem_server src/main.cpp)
target_link_libraries(neuromem_server PRIVATE
    neuromem_core
    neuromem_service_lib
    neuromem_adapter
)
if(NEUROMEM_ENABLE_INTROSPECTION)
    target_link_libraries(neuromem_server PRIVATE neuromem_introspection)
endif()

# Install
install(TARGETS neuromem_server DESTINATION bin)
install(DIRECTORY config/ DESTINATION etc/neuromem)

# Tests and Benchmarks
if(NEUROMEM_BUILD_TESTS OR NEUROMEM_BUILD_BENCHMARKS)
    enable_testing()
    find_package(GTest QUIET)
    add_subdirectory(test)
endif()

message(STATUS "=== NeuroMem-AI Ultimate Build Configuration ===")
message(STATUS "  Version:       ${PROJECT_VERSION}")
message(STATUS "  C++ Standard:  ${CMAKE_CXX_STANDARD}")
message(STATUS "  gRPC:          ${NEUROMEM_USE_GRPC}")
message(STATUS "  SQLite3:       thirdparty (amalgamation)")
message(STATUS "  nlohmann_json: thirdparty (header-only)")
message(STATUS "  spdlog:        thirdparty (header-only)")
message(STATUS "  FAISS:         thirdparty (source/stub)")
message(STATUS "  OpenSSL:       ${OpenSSL_FOUND} (system)")
message(STATUS "  Sanitizers:    ${NEUROMEM_ENABLE_SANITIZERS}")
message(STATUS "  HSM:           ${NEUROMEM_USE_HSM}")
message(STATUS "  Introspection: ${NEUROMEM_ENABLE_INTROSPECTION}")
message(STATUS "================================================")
