# ============================================================
# spdlog — Header-Only Integration
# ============================================================
# Fast C++ logging library.
# Download from: https://github.com/gabime/spdlog/releases
#   → Extract the include/spdlog directory
#   → Place in thirdparty/spdlog/include/spdlog/
#
# Provides target: spdlog_static
# ============================================================

cmake_minimum_required(VERSION 3.16)

set(SPDLOG_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")

if(NOT EXISTS "${SPDLOG_INCLUDE_DIR}/spdlog/spdlog.h")
    message(WARNING "spdlog not found in thirdparty/spdlog/include/spdlog/")
    message(WARNING "Please download from https://github.com/gabime/spdlog/releases")
    message(WARNING "and place the include/spdlog directory at thirdparty/spdlog/include/spdlog/")
    return()
endif()

# Interface library (header-only, no compilation needed)
add_library(spdlog_static INTERFACE)

target_include_directories(spdlog_static
    INTERFACE ${SPDLOG_INCLUDE_DIR}
)

# Use header-only mode
target_compile_definitions(spdlog_static
    INTERFACE SPDLOG_HEADER_ONLY=1
)

# Alias to match find_package(spdlog) target name
add_library(spdlog::spdlog ALIAS spdlog_static)

message(STATUS "  spdlog: header-only (from thirdparty)")
