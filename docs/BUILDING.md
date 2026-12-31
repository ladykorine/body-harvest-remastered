# Building Body Harvest Remastered on Linux

## Requirements

Use Linux x86-64, a Vulkan-capable GPU, Python 3.12 with venv support, several GB of free space and an internet connection. Both methods use your system’s build tools. Supply your own big-endian **Body Harvest (USA)** dump with SHA-1 `bbb6666f5014a473747ee4145f036d9fb25d7348`.

On Ubuntu 24.04 or a Debian-based system with equivalent packages, install the following.

```sh
sudo apt update
sudo apt install build-essential clang lld cmake ninja-build pkg-config git rsync \
  python3 python3-venv squashfs-tools zenity \
  libsdl2-dev libfreetype-dev libgtk-3-dev libvulkan-dev libx11-dev
```

**Manual builds only** also require `sudo apt install binutils-mips-linux-gnu`. The release Builder includes these tools.

## Builder AppImage

Download **Body-Harvest-Builder-x86-64.AppImage** from [Releases](https://github.com/ladykorine/body-harvest-remastered/releases/latest) into a writable folder. This is the only release file you need. To verify it, compare `sha256sum Body-Harvest-Builder-x86-64.AppImage` with the digest in the release notes. Open a terminal in that folder.

```sh
chmod +x Body-Harvest-Builder-x86-64.AppImage
./Body-Harvest-Builder-x86-64.AppImage
```

Pick the dump in the file dialog. If `rom.z64` is already beside the builder, it uses that copy. You can also pass a path from the terminal.

```sh
./Body-Harvest-Builder-x86-64.AppImage "/path/to/Body Harvest (USA).z64"
```

The builder checks GitHub for updates, verifies the dump, uses the bundled project files and MIPS tools, fetches the pinned dependencies, recompiles the game and generates both HD characters. It creates the game AppImage and a private copy of `rom.z64` beside the builder. Use `--output-dir PATH` to choose a different folder.

The Builder includes the runtime. See [source downloads and notices](APPIMAGE.md) for the runtime and MIPS tools. It gets the GPLv3 revision of RecompFrontend and other [pinned dependencies](../tools/dependencies.py) online. You do not need to unpack anything to run it.

## Manual build

The full build runs directly from a clean checkout. You only need the [dependencies](#requirements) and your own dump. Choose a writable checkout path without spaces and keep quotes around the path to the dump. No prior AppImage, ELF or generated model files are needed.

```sh
git clone https://github.com/ladykorine/body-harvest-remastered.git
cd body-harvest-remastered
bash tools/build_linux.sh "/path/to/Body Harvest (USA).z64"
```

The first build fetches the [pinned projects](../tools/dependencies.py) and their submodules into `lib/`, installs Python packages in an isolated environment and downloads a checksum-verified AppImage runtime. The script verifies a byte-matching ROM and the corrected ELF, runs N64Recomp and RSPRecomp, and generates the HD models and poses locally.

The build writes `rom.z64` and `Body-Harvest-Remastered-x86-64.AppImage` to the project root. To check the linked components without starting the game, run `./Body-Harvest-Remastered-x86-64.AppImage --appimage-extract-and-run --version`.

For incremental C++ builds, rerun `bash tools/build_linux.sh`. Pass the dump again after changing models or recompilation settings. The launcher, menu, HUD and overlay hooks are regular C++ files in `src/`. The L3DEX patch connects RT64 to [the line renderer](../src/hd_line_renderer.cpp).

To recreate the single-file release Builder from a clean Git checkout, install `curl`, `xz-utils`, `bison` and `flex` in addition to the shared requirements. Run `python3 tools/make_builder.py --release`. This bundles four MIPS tools with the [reviewed project files](../tools/builder-files.txt). If the tools are already built, use `python3 tools/make_builder.py --binutils /path/to/bin` instead. Source archives stay out of the AppImage.

See [AppImage licensing and source](APPIMAGE.md) to rebuild the runtime, relink libfuse or get the corresponding sources.

## Play

```sh
./Body-Harvest-Remastered-x86-64.AppImage
```

Keep the game, `rom.z64` and the hidden `.daisy-user-data/` folder together. The profile holds your saves and preferences. Existing profiles keep saved choices. Press **Esc** to change both camera options under **General** and **Disable LOD** under **Graphics**.

## Updates

**Moving to the 0.5.3 baseline** — For an older Git checkout, clone into a new directory using the [manual build instructions](#manual-build). Keep the previous directory until you have transferred any local edits, `rom.z64` and `.daisy-user-data/`. The new history starts at 0.5.3, so a fast-forward from an older version will fail. Builder users can replace the Builder in their existing game folder.

```sh
./Body-Harvest-Builder-x86-64.AppImage --check-updates
```

The check reads [VERSION](../VERSION) on `main`. It sends no ROM or profile data. Download the newer builder from Releases and run it in the same folder to replace the game. For manual builds already on the new history, run `git pull --ff-only` and repeat the build with your dump. The `--offline` option skips the version check only. Dependencies may still need a connection.

## Troubleshooting

- **Updating an existing checkout** — If the build reports an unexpected checkout at `lib/RecompFrontend`, move that directory outside the project and rerun the build. Keep any local edits. The new pin adds the GPLv3 text.
- **No FUSE** — Pass `--appimage-extract-and-run` immediately after either AppImage name.
- **Python or memory errors** — Set `export BH_PYTHON=/path/to/python3.12` before the first build or reduce parallelism with `export BH_JOBS=4` before building.
- **Build failed** — Check `Body-Harvest-Builder.log` in the output folder. If the runtime checksum changed during a source build, set `BH_APPIMAGE_RUNTIME` to a trusted x86-64 type-2 runtime file.
- **Projectile trails** — The Builder and manual builds include the enhanced line renderer. Launch the game with `BH_NO_L3DEX_LINES=1` to compare the older behavior.

## Asset sources

The character texture tiles and portrait are new remaster artwork. Daisy’s [CC0 voice clip](../THIRD_PARTY_NOTICES.md#daisys-voice) is by tcrocker68. The model generators in `tools/models/` read the player’s own dump for Adam’s opening cinematic geometry, character rigs and seated poses. Keep generated headers, extracted assets, AppImages, dumps, logs, settings and saves off GitHub.
