# ============================================================
# NeuroMem-AI Ultimate — Third-party Dependencies
# ============================================================
# All dependencies are built from source for cross-platform
# compatibility (Linux x86/ARM, macOS, QNX).
#
# Usage: add_subdirectory(thirdparty) in the root CMakeLists.txt
# ============================================================

message(STATUS "=== Building third-party dependencies from source ===")

# 1. SQLite3 amalgamation
add_subdirectory(sqlite3)

# 2. nlohmann/json (header-only)
add_subdirectory(nlohmann_json)

# 3. spdlog (header-only mode)
add_subdirectory(spdlog)

# 4. FAISS CPU (IVF-PQ only, no GPU/Python)
add_subdirectory(faiss)

message(STATUS "=== Third-party dependencies configured ===")
