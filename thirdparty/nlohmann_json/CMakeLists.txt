# ============================================================
# nlohmann/json — Header-Only Integration
# ============================================================
# Single-header JSON library for Modern C++.
# Download from: https://github.com/nlohmann/json/releases
#   → json.hpp (single include)
#   → Place in thirdparty/nlohmann_json/include/nlohmann/json.hpp
#
# Provides target: nlohmann_json_static
# ============================================================

cmake_minimum_required(VERSION 3.16)

set(NLOHMANN_JSON_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")

if(NOT EXISTS "${NLOHMANN_JSON_INCLUDE_DIR}/nlohmann/json.hpp")
    message(WARNING "nlohmann/json not found in thirdparty/nlohmann_json/include/nlohmann/")
    message(WARNING "Please download json.hpp from https://github.com/nlohmann/json/releases")
    message(WARNING "and place it at thirdparty/nlohmann_json/include/nlohmann/json.hpp")
    return()
endif()

# Interface library (header-only, no compilation needed)
add_library(nlohmann_json_static INTERFACE)

target_include_directories(nlohmann_json_static
    INTERFACE ${NLOHMANN_JSON_INCLUDE_DIR}
)

# Alias to match find_package(nlohmann_json) target name
add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json_static)

message(STATUS "  nlohmann/json: header-only (from thirdparty)")
