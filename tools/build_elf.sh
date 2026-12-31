#!/usr/bin/env bash
# Build the decompilation's matching ROM and ELF from the pinned submodule, then
# post-process and verify the ELF N64Recomp reads.
#
#   bash tools/build_elf.sh [rom.z64]
#
# Mirror lib/bh-decomp to a dedicated build folder. The

# user's dump is placed as baserom.us.z64, and `make extract && make` must end
# with "build/bh.us.z64: OK" -- a ROM that matches byte for byte -- before its
# ELF is taken. The decomp is never modified; everything this port needs from
# the ELF is done afterwards by tools/fix_elf.py, and tools/verify_elf.py checks
# the result against the dump.
#
# Output (git-ignored): elf/bh.us.elf (as built), elf/bh.us.fixed.elf (what
# N64Recomp reads), elf/bh.us.yaml (the splat config the verifier reads).
#
# Env: BH_DECOMP_WORKDIR (default build-decomp), BH_JOBS.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${1:-$REPO/rom.z64}"
WORK="${BH_DECOMP_WORKDIR:-$REPO/build-decomp}"
JOBS="${BH_JOBS:-$(nproc)}"
SRC="$REPO/lib/bh-decomp"

if [ ! -f "$SRC/Makefile" ]; then
    echo "lib/bh-decomp is missing: python3 tools/dependencies.py" >&2
    exit 1
fi
if [ ! -f "$ROM" ]; then
    echo "no dump at $ROM" >&2
    exit 1
fi
# Absolute from here on: the build below runs in $WORK, and a relative path (build_linux.sh passes
# `rom.z64`) then reached verify_elf.py pointing at nothing. Found by the first clean-clone build.
ROM="$(realpath "$ROM")"
SHA=$(sha1sum "$ROM" | cut -d' ' -f1)
if [ "$SHA" != "bbb6666f5014a473747ee4145f036d9fb25d7348" ]; then
    echo "this is not Body Harvest (USA): sha1 $SHA" >&2
    exit 2
fi

echo "== mirror lib/bh-decomp -> $WORK"
mkdir -p "$WORK"
# The submodule's .git is a file pointing into this repository; the mirror does
# not need it. Build products and the venv in the mirror are kept.
rsync -a \
    --exclude=.git --exclude=build/ --exclude=asm/ --exclude=assets/ --exclude=.venv/ \
    --exclude=baserom.us.z64 --exclude='*.o' --exclude='*.so' \
    --exclude=tools/rnc_propack_source/rnc64 \
    "$SRC/" "$WORK/"
cp "$ROM" "$WORK/baserom.us.z64"

cd "$WORK"
if [ ! -x .venv/bin/python3 ]; then
    echo "== python venv"
    "${BH_PYTHON:-python3}" -m venv .venv
fi
if [ ! -f .venv/.bh-models-ready ]; then
    grep -v tree-sitter requirements.txt > .venv/requirements.build.txt
    .venv/bin/pip install -q -r .venv/requirements.build.txt numpy==2.4.6
    touch .venv/.bh-models-ready
fi
# shellcheck disable=SC1091
. .venv/bin/activate

echo "== make extract"
make extract > "$WORK/extract.log" 2>&1 || { tail -30 "$WORK/extract.log"; exit 1; }
# New Clang treats legacy pointer conversions as errors during the host syntax check.
# IDO produces the final code, which must still pass the exact ROM check.
echo "== make -j$JOBS"
make -j"$JOBS" HOSTCC_CHECK_FLAGS="--target=i686-linux-gnu -Wno-error=incompatible-pointer-types -Wno-error=int-conversion -Wno-error=implicit-function-declaration" > "$WORK/make.log" 2>&1 || { tail -30 "$WORK/make.log"; exit 1; }
if ! grep -q "build/bh.us.z64: OK" "$WORK/make.log"; then
    tail -20 "$WORK/make.log"
    echo "the decomp build does not match the dump; refusing its ELF" >&2
    exit 1
fi
echo "   build/bh.us.z64: OK"

mkdir -p "$REPO/elf"
cp build/bh.us.elf "$REPO/elf/bh.us.elf"
cp bh.us.yaml "$REPO/elf/bh.us.yaml"

echo "== fix_elf.py"
python3 "$REPO/tools/fix_elf.py" "$REPO/elf/bh.us.elf" "$REPO/elf/bh.us.fixed.elf"
echo "== verify_elf.py"
python3 "$REPO/tools/verify_elf.py" "$REPO/elf/bh.us.fixed.elf" "$ROM" "$REPO/elf/bh.us.yaml"
