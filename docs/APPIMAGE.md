# AppImage runtime and source

[Download the single Builder](https://github.com/ladykorine/body-harvest-remastered/releases/download/v0.5.3/Body-Harvest-Builder-x86-64.AppImage) · [Builder source](https://github.com/ladykorine/body-harvest-remastered/tree/v0.5.3) · [Component notices](../licenses/appimage/)

The Linux Builder and the game it creates use the same x86-64 [AppImage type-2 runtime](https://github.com/AppImage/type2-runtime/tree/fedfad51acc2860b2916a1eef32ba4a500ff31ef). The first 944632 bytes of the published 0.5.3 Builder have SHA-256 `617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46`. Run the AppImage with `--appimage-version` to see the runtime revision.

**This runtime statically links libfuse 3.15.0 under LGPL 2.1.** You may modify and relink it for your own use and reverse engineer it to debug those modifications. AppImage’s [patch of 2024-11-24](https://github.com/AppImage/type2-runtime/blob/fedfad51acc2860b2916a1eef32ba4a500ff31ef/patches/libfuse/mount.c.diff) makes libfuse read the mount helper from `FUSERMOUNT_PROG`. We use that runtime unchanged. See the [library terms](../licenses/appimage/libfuse-LGPL2.txt), [file scope](../licenses/appimage/libfuse-LICENSE.txt), [tool terms](../licenses/appimage/libfuse-GPL2.txt) and [authors](../licenses/appimage/libfuse-AUTHORS.txt).

| Component | Credits and terms |
| --- | --- |
| Type-2 runtime `fedfad5` | [probonopd, MIT](../licenses/appimage/type2-runtime.txt) and [runtime.c notices](../licenses/appimage/runtime-c.txt) for Simon Peter, Alexander Larsson, Alexander Peslyak and WaterJuice |
| squashfuse 0.5.2 | [Dave Vasilevsky and Phillip Lougher, BSD-2-Clause](../licenses/appimage/squashfuse.txt) |
| musl 1.2.5 | [Rich Felker and contributors, MIT and additional notices](../licenses/appimage/musl.txt) |
| zstd 1.5.6 | [Meta Platforms, Inc. and affiliates, BSD](../licenses/appimage/zstd.txt) |
| zlib 1.3.2 | [Jean-loup Gailly and Mark Adler, zlib](../licenses/appimage/zlib.txt) |
| mimalloc 2.1.7 | [Microsoft Corporation and Daan Leijen, MIT](../licenses/appimage/mimalloc.txt) |

## Source downloads

The single Builder includes its runtime, project files, MIPS tools and license notices. To inspect these, run `./Body-Harvest-Builder-x86-64.AppImage --appimage-extract` in an empty folder. Look in `squashfs-root/source/` and `squashfs-root/bin/`.

For the four MIPS tools, download [GNU Binutils 2.43.1](https://ftp.gnu.org/gnu/binutils/binutils-2.43.1.tar.xz) or run [the build script](../tools/build_builder_binutils.sh) with `bash tools/build_builder_binutils.sh ./rebuilt-bin` from the project checkout. It verifies the archive, builds the tools and removes temporary files.

For the runtime, get the [type-2 source and build scripts](https://github.com/AppImage/type2-runtime/archive/fedfad51acc2860b2916a1eef32ba4a500ff31ef.tar.gz), [libfuse 3.15.0](https://github.com/libfuse/libfuse/releases/download/fuse-3.15.0/fuse-3.15.0.tar.xz), [squashfuse 0.5.2](https://github.com/vasi/squashfuse/archive/refs/tags/0.5.2.tar.gz) and [remaining inputs](../tools/appimage-sources.txt). To fetch and verify them together, run these commands in the [0.5.3 checkout](https://github.com/ladykorine/body-harvest-remastered/tree/v0.5.3).

```sh
python3 tools/appimage_sources.py
tar xf AppImage-runtime-fedfad5-source.tar
cd AppImage-runtime-fedfad5-source
```

## Rebuild and relink

Run these commands from the extracted runtime source directory on Linux x86-64 with Docker, Bash, GNU tar and coreutils. The kit includes source archives, upstream build scripts, the libfuse patch and [checksums and source URLs](../tools/appimage-sources.txt). The build needs network access for Alpine and its build packages. No game data is needed.

```sh
awk '{print $1 "  " $2}' tools/appimage-sources.txt | sha256sum -c -
mkdir runtime
tar -xzf type2-runtime.tar.gz -C runtime --strip-components=1
cp fuse-3.15.0.tar.xz runtime/
cp squashfuse-0.5.2.tar.gz runtime/0.5.2.tar.gz
cd runtime
echo https://github.com/AppImage/type2-runtime/commit/fedfad5 > src/runtime/version
sed -i '/^WORKDIR/i COPY fuse-3.15.0.tar.xz 0.5.2.tar.gz /tmp/' scripts/docker/Dockerfile
sed -i '/^wget .*libfuse/c cp /tmp/fuse-3.15.0.tar.xz .
/^wget .*squashfuse/c cp /tmp/0.5.2.tar.gz .' scripts/common/install-dependencies.sh
# Edit patches/libfuse/mount.c.diff here to change libfuse before compilation.
mkdir out
(cd out && ARCH=x86_64 ../scripts/docker/build-with-docker.sh)
```

The output is `runtime/out/runtime-x86_64` relative to the kit root. To replace the runtime of your existing Builder without rebuilding the payload, run the following from the kit root. Use a fresh output filename.

```sh
builder=/path/to/Body-Harvest-Builder-x86-64.AppImage
offset=$("$builder" --appimage-offset)
{ cat runtime/out/runtime-x86_64 && tail -c "+$((offset + 1))" "$builder"; } > rebuilt.AppImage
chmod +x rebuilt.AppImage
./rebuilt.AppImage --appimage-extract-and-run --version
```

For source builds, set `BH_APPIMAGE_RUNTIME` to the absolute path of your rebuilt runtime. The upstream Dockerfile selects Alpine 3.21 without locking every package revision. The kit includes [Alpine recipes and patches from the runtime build date](https://github.com/alpinelinux/aports/tree/8f01bd5af18e4f66b7df105bdd7cab10de2ee1fa) in `alpine/` for the four system libraries above. Package updates can change the rebuilt bytes.

## Publishing a Builder

Run `python3 tools/make_builder.py --release` in a clean checkout with the [build dependencies](BUILDING.md#manual-build). Publish the Builder with its SHA-256 digest and the corresponding source links in the release notes. Keep the game AppImage private.
