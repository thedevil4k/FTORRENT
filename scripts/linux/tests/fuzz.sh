#!/bin/bash
# Builds and runs the libFuzzer harnesses for a bounded time.
#
#   bash scripts/linux/tests/fuzz.sh              # 60 s per target
#   FUZZ_SECONDS=300 bash scripts/linux/tests/fuzz.sh
#
# Needs Clang (libFuzzer is part of it) and the normal Linux build dependencies.
set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$ROOT"

BUILD_DIR="${BUILD_DIR:-build_fuzz}"
FUZZ_SECONDS="${FUZZ_SECONDS:-60}"

cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Debug \
    -DFTORRENT_BUILD_FUZZERS=ON -DFTORRENT_SANITIZE=address,undefined
cmake --build "$BUILD_DIR" -j"$(nproc)"

mkdir -p "$BUILD_DIR/corpus"
for target in search_parse magnet_decoder security_analyzer archive_windows; do
    corpus="$BUILD_DIR/corpus/$target"
    mkdir -p "$corpus"
    # Committed seeds are copied in; libFuzzer writes its new units only to the
    # build directory, so a run never dirties the source tree.
    if [ -d "fuzz/corpus/$target" ]; then
        cp -n "fuzz/corpus/$target"/* "$corpus"/ 2>/dev/null || true
    fi
    if [ "$target" = "archive_windows" ] && [ -d tests/fixtures/archives ]; then
        cp -n tests/fixtures/archives/*.zip tests/fixtures/archives/*.rar \
            "$corpus"/ 2>/dev/null || true
    fi
    echo
    echo "== fuzz_$target for ${FUZZ_SECONDS}s =="
    "$BUILD_DIR/fuzz/fuzz_$target" -max_total_time="$FUZZ_SECONDS" "$corpus"
done
