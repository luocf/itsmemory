# ============================================================
# FAISS Stub — Brute-force fallback when real FAISS unavailable
# ============================================================
# Provides the same C++ API as FAISS (IndexFlatL2, IndexIVFPQ,
# read_index, write_index) but uses brute-force search internally.
#
# This allows the project to compile and run without FAISS,
# with degraded performance for large datasets.
#
# Provides target: faiss_static
# ============================================================

cmake_minimum_required(VERSION 3.16)

add_library(faiss_static STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/faiss_stub.cpp
)

target_include_directories(faiss_static
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Mark as stub so application code can detect it
target_compile_definitions(faiss_static
    PUBLIC NEUROMEM_FAISS_STUB=1
)

# Suppress warnings in stub code
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(faiss_static PRIVATE -w)
endif()

# Alias to match real FAISS target name
add_library(faiss ALIAS faiss_static)

message(STATUS "  FAISS stub: brute-force fallback (no real FAISS)")
