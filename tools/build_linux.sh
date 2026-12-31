#!/usr/bin/env bash
# First build takes a big-endian US dump. Later source builds can reuse generated code.
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO"

if [ "$(uname -s)" != Linux ] || [ "$(uname -m)" != x86_64 ]; then
    echo "This script targets Linux x86-64." >&2
    exit 1
fi

BUILD_DIR="${BH_BUILD_DIR:-build-hd}"
JOBS="${BH_JOBS:-$(nproc)}"

for tool in git cmake ninja python3 mksquashfs strip; do
    command -v "$tool" > /dev/null || {
        echo "$tool is not on PATH. See README.md for build dependencies." >&2
        exit 1
    }
done

# Which Clang: an explicit choice, then the plain names, then the highest
# versioned clang-NN present (Debian and Ubuntu often lack the unversioned names).
if [ -n "${BH_CC:-}" ] && [ -n "${BH_CXX:-}" ]; then
    CC="$BH_CC"
    CXX="$BH_CXX"
elif command -v clang > /dev/null && command -v clang++ > /dev/null; then
    CC=clang
    CXX=clang++
else
    CC=""
    for candidate in $(ls /usr/bin/clang-[0-9]* 2> /dev/null | sort -V -r); do
        version="${candidate##*/clang-}"
        case "$version" in
            *[!0-9]*) continue ;;   # clang-format-21, clang-tidy-21, and friends
        esac
        if [ -x "/usr/bin/clang++-$version" ]; then
            CC="$candidate"
            CXX="/usr/bin/clang++-$version"
            break
        fi
    done
    if [ -z "$CC" ]; then
        echo "No Clang found. Install one -- apt install clang -- or set BH_CC" >&2
        echo "and BH_CXX to the compiler you want to use." >&2
        exit 1
    fi
fi
echo "compiler: $CC / $CXX"

if [ "$#" -eq 0 ] && [ ! -f RecompiledFuncs/funcs.h ]; then
    set -- rom.z64
fi
if [ "$#" -gt 0 ]; then
    if [ ! -f "$1" ] || [ "$(sha1sum < "$1" | cut -d' ' -f1)" != bbb6666f5014a473747ee4145f036d9fb25d7348 ]; then
        echo "Provide the USA .z64 dump as the first argument or place it at rom.z64." >&2
        exit 1
    fi
    for tool in rsync make mips-linux-gnu-as mips-linux-gnu-ld mips-linux-gnu-objcopy mips-linux-gnu-readelf; do
        command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
    done
fi
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-$JOBS}"
python3 tools/dependencies.py

# Idempotent, and re-applied on every build: they patch submodules, and a
# submodule update reverts them silently.
echo "=== submodule patches ==="
python3 tools/patch_all.py

# ------------------------------------------------------- generated sources ----
if [ $# -gt 0 ]; then
    dump="$(realpath "$1")"
    if [ "$dump" != "$REPO/rom.z64" ]; then
        cp "$dump" "$REPO/rom.z64"      # git-ignored; the RSP config reads it from here
    fi
    echo
    echo "=== decomp ELF, recompilers, recompile ==="
    bash tools/build_elf.sh rom.z64
    bash tools/recompile.sh
    echo "=== HD characters ==="
    "${BH_DECOMP_WORKDIR:-$REPO/build-decomp}/.venv/bin/python3" tools/models/generate.py rom.z64
fi

# ------------------------------------------------------------ configure ----
# CMAKE_POLICY_VERSION_MINIMUM is for CMake 4, which refuses the
# cmake_minimum_required(VERSION <3.5) still declared under lib/RT64/src/contrib.
echo
echo "=== configure ==="
cmake -S . -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DBH_WITH_RUNTIME=ON -DBH_WITH_RECOMPILED=ON -DBH_WITH_FRONTEND=ON

echo
echo "=== build ==="
cmake --build "$BUILD_DIR" --target body-harvest-recomp -j "$JOBS"

echo
echo "Built: $BUILD_DIR/body-harvest-hd"
python3 tools/appimage.py
