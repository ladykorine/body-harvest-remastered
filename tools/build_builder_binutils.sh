#!/usr/bin/env bash
# Build only the four MIPS tools for the Builder. Keep downloads and builds temporary.
set -euo pipefail
out=$(realpath -m "${1:?Pass an output directory}")
archive=binutils-2.43.1.tar.xz
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
curl --retry 3 -fsSL "https://ftp.gnu.org/gnu/binutils/$archive" -o "$archive"
echo "13f74202a3c4c51118b797a39ea4200d3f6cfbe224da6d1d95bb938480132dfd  $archive" | sha256sum -c -
tar -xJf "$archive" -C "$work"
mkdir "$work/build"
cd "$work/build"
export CFLAGS="-std=gnu17 -O2 -g0 -ffile-prefix-map=$work=."
export CXXFLAGS="-O2 -g0 -ffile-prefix-map=$work=."
../binutils-2.43.1/configure --target=mips-linux-gnu --prefix=/usr \
    --disable-nls --disable-werror --disable-gdb --disable-gprofng \
    --disable-sim --without-debuginfod --without-zstd --disable-plugins
make -j"${BH_JOBS:-4}" MAKEINFO=true all-binutils all-gas all-ld
mkdir -p "$out"
install -s gas/as-new "$out/mips-linux-gnu-as"
install -s ld/ld-new "$out/mips-linux-gnu-ld"
for name in objcopy readelf; do
    install -s "binutils/$name" "$out/mips-linux-gnu-$name"
done
