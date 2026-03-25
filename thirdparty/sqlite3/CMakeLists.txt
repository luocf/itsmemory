# ============================================================
# SQLite3 Amalgamation — Source Build
# ============================================================
# Single-file build from the official SQLite amalgamation.
# Download from: https://www.sqlite.org/download.html
#   → sqlite-amalgamation-3490100.zip (or latest)
#   → Extract sqlite3.c and sqlite3.h into this directory
#
# Provides target: sqlite3_static
# ============================================================

cmake_minimum_required(VERSION 3.16)

# SQLite3 is pure C — ensure C language is enabled
enable_language(C)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sqlite3.c")
    message(WARNING "SQLite3 amalgamation not found in thirdparty/sqlite3/")
    message(WARNING "Please download from https://www.sqlite.org/amalgamation.html")
    message(WARNING "and place sqlite3.c + sqlite3.h in thirdparty/sqlite3/")
    return()
endif()

add_library(sqlite3_static STATIC sqlite3.c)

target_include_directories(sqlite3_static
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
)

# Recommended compile definitions for embedded use
target_compile_definitions(sqlite3_static PRIVATE
    SQLITE_DQS=0                    # Disallow double-quoted strings
    SQLITE_THREADSAFE=1             # Full thread safety (serialized mode)
    SQLITE_DEFAULT_MEMSTATUS=0      # Disable memory status tracking
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1  # WAL mode: NORMAL sync
    SQLITE_LIKE_DOESNT_MATCH_BLOBS=1  # LIKE does not match BLOBs
    SQLITE_OMIT_DECLTYPE=1          # Omit column decltype API
    SQLITE_OMIT_DEPRECATED=1        # Omit deprecated APIs
    SQLITE_OMIT_PROGRESS_CALLBACK=1 # Omit progress callback
    SQLITE_OMIT_SHARED_CACHE=1      # Omit shared cache mode
    SQLITE_USE_ALLOCA=1             # Use alloca() for temp allocations
    SQLITE_ENABLE_FTS5=1            # Enable FTS5 full-text search
    SQLITE_ENABLE_JSON1=1           # Enable JSON1 extension
)

# Suppress warnings in third-party code
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(sqlite3_static PRIVATE -w)
endif()

# Alias to match find_package(SQLite3) target name
add_library(SQLite::SQLite3 ALIAS sqlite3_static)

message(STATUS "  SQLite3: amalgamation (source build, FTS5 enabled)")
