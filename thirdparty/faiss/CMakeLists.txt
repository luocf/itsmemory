# ============================================================
# FAISS — CPU-Only Minimal Source Build
# ============================================================
# Facebook AI Similarity Search — IVF-PQ index for ANN search.
#
# Integration modes:
#   1. Full source: clone FAISS repo into thirdparty/faiss/faiss_src/
#      git clone --depth 1 https://github.com/facebookresearch/faiss.git faiss_src
#   2. Stub mode: if FAISS source not present, builds a lightweight
#      stub that provides the same API using brute-force search.
#
# Provides target: faiss_static
# ============================================================

cmake_minimum_required(VERSION 3.16)

set(FAISS_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/faiss_src")

if(EXISTS "${FAISS_SRC_DIR}/CMakeLists.txt")
    # ========================================================
    # Mode 1: Build real FAISS from source
    # ========================================================
    message(STATUS "  FAISS: building from source (CPU-only, IVF-PQ)")

    # Disable everything we don't need
    set(FAISS_ENABLE_GPU OFF CACHE BOOL "" FORCE)
    set(FAISS_ENABLE_PYTHON OFF CACHE BOOL "" FORCE)
    set(FAISS_ENABLE_C_API OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(FAISS_OPT_LEVEL "generic" CACHE STRING "" FORCE)

    # Handle OpenMP: macOS Apple Clang doesn't ship with OpenMP.
    # FAISS calls find_package(OpenMP REQUIRED), so we can't just disable it.
    # Instead, we provide a no-op OpenMP target before FAISS processes it,
    # and inject a custom FindOpenMP.cmake that always succeeds.
    if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "AppleClang|Clang")
        # Create a custom FindOpenMP.cmake that provides dummy targets
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/FindOpenMP.cmake" [=[
# Dummy FindOpenMP for macOS Apple Clang (no OpenMP support)
if(NOT TARGET OpenMP::OpenMP_CXX)
    add_library(OpenMP::OpenMP_CXX INTERFACE IMPORTED)
endif()
if(NOT TARGET OpenMP::OpenMP_C)
    add_library(OpenMP::OpenMP_C INTERFACE IMPORTED)
endif()
set(OpenMP_FOUND TRUE)
set(OpenMP_CXX_FOUND TRUE)
set(OpenMP_C_FOUND TRUE)
set(OpenMP_CXX_FLAGS "")
set(OpenMP_C_FLAGS "")
set(OpenMP_CXX_LIB_NAMES "")
set(OpenMP_C_LIB_NAMES "")
set(OpenMP_CXX_LIBRARIES "")
set(OpenMP_C_LIBRARIES "")
]=])
        # Prepend our custom module path so FAISS finds our dummy first
        list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_CURRENT_BINARY_DIR}")
    endif()

    # Find BLAS (required by FAISS)
    if(APPLE)
        # macOS: use Accelerate framework (built-in, no extra deps)
        set(BLA_VENDOR Apple CACHE STRING "" FORCE)
    else()
        # Linux: prefer OpenBLAS
        set(BLA_VENDOR OpenBLAS CACHE STRING "" FORCE)
    endif()

    add_subdirectory(${FAISS_SRC_DIR} faiss_build EXCLUDE_FROM_ALL)

    # Restore CMAKE_MODULE_PATH
    if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "AppleClang|Clang")
        list(REMOVE_AT CMAKE_MODULE_PATH 0)
    endif()

    # On macOS without OpenMP, inject our omp.h shim into FAISS include path.
    # Use PRIVATE so the shim path doesn't leak into INTERFACE_INCLUDE_DIRECTORIES
    # (CMake forbids source-dir paths in INTERFACE includes for installed targets).
    if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "AppleClang|Clang")
        if(TARGET faiss)
            target_include_directories(faiss SYSTEM BEFORE
                PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/omp_shim"
            )
        endif()
    endif()

    # Create our alias target
    if(TARGET faiss)
        add_library(faiss_static ALIAS faiss)
    else()
        message(WARNING "FAISS target not found after add_subdirectory, using stub")
        add_subdirectory(stub)
    endif()

else()
    # ========================================================
    # Mode 2: Build FAISS-compatible stub (brute-force fallback)
    # ========================================================
    message(STATUS "  FAISS: source not found, building stub implementation")
    message(STATUS "         To use real FAISS, run:")
    message(STATUS "         cd thirdparty/faiss && git clone --depth 1 https://github.com/facebookresearch/faiss.git faiss_src")

    add_subdirectory(stub)
endif()
