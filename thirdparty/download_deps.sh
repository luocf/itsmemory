#!/bin/bash
# ============================================================
# NeuroMem-AI Ultimate — Download Third-party Dependencies
# ============================================================
# Usage: cd thirdparty && bash download_deps.sh
# ============================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
echo "=== Downloading third-party dependencies ==="
echo "Target directory: $SCRIPT_DIR"

# ============================================================
# 1. SQLite3 Amalgamation
# ============================================================
echo ""
echo "--- [1/4] SQLite3 Amalgamation ---"
SQLITE_DIR="$SCRIPT_DIR/sqlite3"
SQLITE_URL="https://www.sqlite.org/2024/sqlite-amalgamation-3470200.zip"

if [ -f "$SQLITE_DIR/sqlite3.c" ] && [ "$(wc -l < "$SQLITE_DIR/sqlite3.c")" -gt 50000 ]; then
    echo "SQLite3 already downloaded ($(wc -l < "$SQLITE_DIR/sqlite3.c") lines), skipping."
else
    echo "Downloading SQLite3 amalgamation..."
    cd "$SQLITE_DIR"
    curl -L -o sqlite-amalgamation.zip "$SQLITE_URL"
    unzip -o sqlite-amalgamation.zip
    SQLITE_EXTRACT_DIR=$(ls -d sqlite-amalgamation-* 2>/dev/null | head -1)
    if [ -n "$SQLITE_EXTRACT_DIR" ]; then
        cp "$SQLITE_EXTRACT_DIR/sqlite3.c" .
        cp "$SQLITE_EXTRACT_DIR/sqlite3.h" .
        cp "$SQLITE_EXTRACT_DIR/sqlite3ext.h" . 2>/dev/null || true
        rm -rf "$SQLITE_EXTRACT_DIR" sqlite-amalgamation.zip
        echo "SQLite3 amalgamation installed: $(wc -l < sqlite3.c) lines"
    else
        echo "ERROR: Failed to extract SQLite3 amalgamation"
        exit 1
    fi
fi

# ============================================================
# 2. nlohmann/json (single header)
# ============================================================
echo ""
echo "--- [2/4] nlohmann/json ---"
JSON_DIR="$SCRIPT_DIR/nlohmann_json/include/nlohmann"
JSON_URL="https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp"

if [ -f "$JSON_DIR/json.hpp" ] && [ "$(wc -l < "$JSON_DIR/json.hpp")" -gt 1000 ]; then
    echo "nlohmann/json already downloaded, skipping."
else
    echo "Downloading nlohmann/json v3.11.3..."
    mkdir -p "$JSON_DIR"
    curl -L -o "$JSON_DIR/json.hpp" "$JSON_URL"
    echo "nlohmann/json installed: $(wc -l < "$JSON_DIR/json.hpp") lines"
fi

# ============================================================
# 3. spdlog (header-only)
# ============================================================
echo ""
echo "--- [3/4] spdlog ---"
SPDLOG_DIR="$SCRIPT_DIR/spdlog"
SPDLOG_URL="https://github.com/gabime/spdlog/archive/refs/tags/v1.15.1.tar.gz"

if [ -d "$SPDLOG_DIR/include/spdlog/sinks" ]; then
    echo "spdlog already downloaded, skipping."
else
    echo "Downloading spdlog v1.15.1..."
    cd "$SPDLOG_DIR"
    curl -L -o spdlog.tar.gz "$SPDLOG_URL"
    tar xzf spdlog.tar.gz
    SPDLOG_EXTRACT_DIR=$(ls -d spdlog-* 2>/dev/null | head -1)
    if [ -n "$SPDLOG_EXTRACT_DIR" ]; then
        rm -rf include/spdlog
        cp -r "$SPDLOG_EXTRACT_DIR/include/spdlog" include/
        rm -rf "$SPDLOG_EXTRACT_DIR" spdlog.tar.gz
        echo "spdlog installed: $(find include/spdlog -name '*.h' | wc -l) header files"
    else
        echo "ERROR: Failed to extract spdlog"
        exit 1
    fi
fi

# ============================================================
# 4. FAISS (CPU-only source)
# ============================================================
echo ""
echo "--- [4/4] FAISS ---"
FAISS_DIR="$SCRIPT_DIR/faiss"
FAISS_SRC="$FAISS_DIR/faiss_src"

if [ -d "$FAISS_SRC/faiss" ]; then
    echo "FAISS already downloaded, skipping."
else
    echo "Cloning FAISS (CPU-only, shallow clone)..."
    cd "$FAISS_DIR"
    git clone --depth 1 --branch v1.9.0 https://github.com/facebookresearch/faiss.git faiss_src 2>&1 || {
        echo "WARNING: FAISS clone failed. Using stub implementation."
        echo "You can retry manually: cd $FAISS_DIR && git clone --depth 1 https://github.com/facebookresearch/faiss.git faiss_src"
    }
    if [ -d "$FAISS_SRC/faiss" ]; then
        echo "FAISS installed: $(find faiss_src/faiss -name '*.cpp' | wc -l) source files"
    fi
fi

# ============================================================
# Summary
# ============================================================
echo ""
echo "=== Download Summary ==="
echo -n "  SQLite3:       "; [ -f "$SQLITE_DIR/sqlite3.c" ] && [ "$(wc -l < "$SQLITE_DIR/sqlite3.c")" -gt 50000 ] && echo "OK ($(wc -l < "$SQLITE_DIR/sqlite3.c") lines)" || echo "STUB (need real amalgamation!)"
echo -n "  nlohmann/json: "; [ -f "$JSON_DIR/json.hpp" ] && [ "$(wc -l < "$JSON_DIR/json.hpp")" -gt 1000 ] && echo "OK" || echo "STUB"
echo -n "  spdlog:        "; [ -d "$SPDLOG_DIR/include/spdlog/sinks" ] && echo "OK" || echo "STUB"
echo -n "  FAISS:         "; [ -d "$FAISS_SRC/faiss" ] && echo "OK (source)" || echo "STUB (brute-force)"
echo ""
echo "=== Done! Run cmake to build: ==="
echo "  cd build && cmake .. -DNEUROMEM_ENABLE_INTROSPECTION=ON && make -j\$(nproc)"
