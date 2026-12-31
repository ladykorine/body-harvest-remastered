# Third-party notices

The [MIT grant](LICENSE) covers original project code and documentation. Third-party materials keep their own terms. The [game packaging list](tools/third_party_licenses.txt) identifies the license texts copied into local builds. The separate [AppImage runtime](docs/APPIMAGE.md) has its own notices and source kit.

Portions of this software are copyright © The FreeType Project
(www.freetype.org). All rights reserved.

## Port integration

Daniel Gomes Vieira and the following port contributors provided the foundation for this remaster. Each linked local notice preserves the upstream copyright and MIT permission text verbatim.

| Upstream and notice | Material used |
| --- | --- |
| [Body Harvest: Recompiled](https://github.com/danielgomesvieira2000/body-harvest-recomp/blob/711a2b6fe2a3843ecbf31941d439be858948d7f4/LICENSE) · [MIT](licenses/body-harvest-recomp.txt) | Original port, launcher, patches, tools and logo |
| [Wave Race 64: Recompiled](https://github.com/danielgomesvieira2000/wave-race-64-recomp/blob/b7c677a4a9a9c73e4be3ab2c7e29f3fbbf14aaab/LICENSE) · [MIT](licenses/wave-race-64-recomp.txt) | Launch and runtime code, HUD inspector and 11 interface SVGs in `assets/icons/` (all except `Logo.svg`) |
| [Hybrid Heaven: Recompiled](https://github.com/danielgomesvieira2000/hybrid-heaven-recomp/blob/467bd1be98c8759730faf3f96edeca4674c4f2dc/LICENSE) · [MIT](licenses/hybrid-heaven-recomp.txt) | Runtime integration in `src/main.cpp` |
| [Pilotwings 64: Recompiled](https://github.com/danielgomesvieira2000/pilotwings-64-recomp/blob/ce3634ad4be6ee5666dec2cd0bbcc35c4571bf29/LICENSE) · [MIT](licenses/pilotwings-64-recomp.txt) | Frontend, input and runtime setup |

### Rayman 2 provenance

The comments in `src/spin_yield.cpp`, `src/frontend.cpp` and `src/thread_sampler.cpp` credit **Daniel Gomes Vieira and the Rayman 2: Recompiled contributors** for the scheduler wait, autostart and sampling code. [Pilotwings 64’s credits](https://github.com/danielgomesvieira2000/pilotwings-64-recomp/blob/ce3634ad4be6ee5666dec2cd0bbcc35c4571bf29/README.md) identify [the original N64 port](https://github.com/danielgomesvieira2000/rayman-2-the-great-escape-recomp).

The [archived README](https://web.archive.org/web/20260929085420/https://github.com/danielgomesvieira2000/rayman-2-the-great-escape-recomp) described its own code as MIT. The [MIT permission and warranty terms](LICENSE) are included here. The precise revision and verbatim copyright line from that port’s LICENSE remain unverified.

## Runtime, renderer and frontend

| Component | Role | License | Text |
|---|---|---|---|
| [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) (librecomp, ultramodern) | the runtime the recompiled game runs on | **GPL-3.0** | `lib/N64ModernRuntime/COPYING` |
| [N64Recomp](https://github.com/N64Recomp/N64Recomp), RSPRecomp | the recompiler; its runtime headers are linked in | MIT | `lib/N64ModernRuntime/N64Recomp/LICENSE` |
| [RT64](https://github.com/rt64/rt64) and [plume](https://github.com/renderbag/plume) | the renderer | MIT | `lib/RT64/LICENSE`, `lib/RT64/src/contrib/plume/LICENSE` |
| [RecompFrontend](https://github.com/N64Recomp/RecompFrontend) (recompui, recompinput) | launcher, menus, input | [GPL-3.0](https://github.com/N64Recomp/RecompFrontend/blob/2ddbfc8adcfe9ba26520441f14488861fdcefef7/COPYING) | `lib/RecompFrontend/COPYING` |
| [RmlUi](https://github.com/mikke89/RmlUi) | UI toolkit under recompui | MIT | `lib/RecompFrontend/recompui/lib/RmlUi/LICENSE.txt` |
| [FreeType](https://freetype.org) | font rasteriser | FTL | `lib/RecompFrontend/recompui/lib/freetype-windows-binaries/LICENSE.TXT`, `FTL.TXT` |
| [lunasvg](https://github.com/sammycage/lunasvg), plutovg | SVG icons | MIT (plutovg rasteriser: FTL) | `lib/RecompFrontend/recompui/lib/lunasvg/LICENSE` |
| [SDL2](https://libsdl.org) | window, input, audio | Zlib | `lib/RT64/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3/COPYING.txt` |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) (dxcompiler.dll, dxil.dll) | shader compilation, Windows | Microsoft terms, with MIT and LLVM parts | `licenses/dxc-*.txt` |

## Libraries compiled in

| Component | Role | License | Text |
|---|---|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui), [ImPlot](https://github.com/epezent/implot), [im3d](https://github.com/john-chapman/im3d) | RT64's debug menu (F1) | MIT | `lib/RT64/src/contrib/imgui/LICENSE.txt`, `.../implot/LICENSE`, `.../im3d/LICENSE` |
| [hlsl++](https://github.com/redorav/hlslpp) | RT64's shader-style math | MIT | `lib/RT64/src/contrib/hlslpp/LICENSE` |
| [nlohmann/json](https://github.com/nlohmann/json) | settings, texture packs, profiles | MIT | `licenses/nlohmann-json.txt` |
| [stb_image](https://github.com/nothings/stb) (and stb_truetype in plutovg) | texture pack images, SVG fonts | MIT or Unlicense | `lib/RT64/src/contrib/stb/LICENSE` |
| [ddspp](https://github.com/redorav/ddspp) | DDS textures in packs | MIT | `lib/RT64/src/contrib/ddspp/LICENSE` |
| [xxHash](https://github.com/Cyan4973/xxHash) | texture hashing | BSD-2-Clause | `lib/RT64/src/contrib/xxHash/LICENSE` |
| [zstd](https://github.com/facebook/zstd) | compression | BSD-3-Clause (dual GPL-2.0; used under BSD) | `lib/RT64/src/contrib/zstd/LICENSE` |
| [miniz](https://github.com/richgel999/miniz) | zip reading for mods (librecomp's copy, MIT) and RT64 (its copy, Unlicense) | MIT / Unlicense | `lib/N64ModernRuntime/thirdparty/miniz/LICENSE`, `licenses/miniz-rt64.txt` |
| [o1heap](https://github.com/pavel-kirienko/o1heap) | runtime heap | MIT | `lib/N64ModernRuntime/thirdparty/o1heap/LICENSE` |
| [moodycamel::ConcurrentQueue](https://github.com/cameron314/concurrentqueue) | runtime and UI queues | BSD-2-Clause (or Boost 1.0) | `licenses/concurrentqueue.txt` |
| [{fmt}](https://github.com/fmtlib/fmt), [rabbitizer](https://github.com/Decompollaborate/rabbitizer), [sljit](https://github.com/zherczeg/sljit) | LiveRecomp, for code mods | MIT, MIT, BSD-2-Clause | `lib/N64ModernRuntime/N64Recomp/lib/{fmt,rabbitizer,sljit}/LICENSE` |
| [nativefiledialog-extended](https://github.com/btzy/nativefiledialog-extended) | the file picker for the dump | Zlib | `lib/RT64/src/contrib/nativefiledialog-extended/LICENSE` |
| [re-spirv](https://github.com/renderbag/re-spirv), with Khronos SPIRV-Headers | SPIR-V shader specialisation | MIT; SPIRV-Headers under Khronos's MIT-style license | `lib/RT64/src/contrib/re-spirv/LICENSE`, `.../external/SPIRV-Headers/LICENSE` |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers), [volk](https://github.com/zeux/volk), [VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | the Vulkan backend | Apache-2.0, MIT, MIT | `lib/RT64/src/contrib/plume/contrib/{Vulkan-Headers/LICENSE.md, volk/LICENSE.md, VulkanMemoryAllocator/LICENSE.txt}` |
| [D3D12MemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator) | the D3D12 backend, Windows | MIT | `lib/RT64/src/contrib/plume/contrib/D3D12MemoryAllocator/LICENSE.txt` |
| [utf8conv](https://github.com/GiovanniDicanio/UTF8Conv) (Giovanni Dicanio) | UTF-8/UTF-16 conversion in RT64, Windows | MIT | `licenses/utf8conv.txt` (from upstream; the copy in RT64 carries only a copyright line) |
| [ares](https://github.com/ares-emulator/ares) RSP vector unit | librecomp's RSP instruction emulation, compiled with the audio microcode | ISC | `licenses/ares-rsp.txt` |
| [odashi/encoding](https://github.com/odashi/encoding) | EUC-JP conversion in librecomp | MIT | `licenses/odashi-encoding.txt` |
| metal-cpp | the Metal backend, macOS only | Apache-2.0 | `lib/RT64/src/contrib/plume/contrib/metal-cpp/LICENSE.txt` |

## Fonts

| Component | Role | License | Text |
|---|---|---|---|
| Lato, Noto Emoji | menu fonts, from RmlUi's samples | OFL 1.1 | `lib/RecompFrontend/recompui/lib/RmlUi/Samples/assets/LICENSE.txt` |
| [PromptFont](https://github.com/Shinmera/promptfont) | controller glyphs | OFL 1.1 · Copyright 2018–2023, Yukari Hafner · Copyright 2011–2016, Severin Meyer | [OFL and notices](assets/promptfont/LICENSE.txt) |

## Symbol and decompilation sources

| Source | License | Use |
|---|---|---|
| [jaytheham/body-harvest-decompilation](https://github.com/jaytheham/body-harvest-decompilation) | **none published** | The build fetches a pinned checkout into `lib/bh-decomp` to produce the ELF from the user’s dump. This port uses its function names. |
| [12feihu/BodyHarvest-PC-Port](https://github.com/12feihu/BodyHarvest-PC-Port) | MIT | findings only (RT64's L3DEX 1.x mapping, `aspMain` load address, hand-coded libultra leaves, the cull addresses), each re-derived in this port; no code copied |

## Builder and locally compiled game

The [0.5.3 Builder](https://github.com/ladykorine/body-harvest-remastered/releases/tag/v0.5.3) includes the project build inputs, the [AppImage runtime](docs/APPIMAGE.md) and four MIPS tools. It builds [RecompFrontend at `2ddbfc8`](https://github.com/N64Recomp/RecompFrontend/commit/2ddbfc8adcfe9ba26520441f14488861fdcefef7) locally. That commit added the [GPLv3 text](licenses/RecompFrontend-GPL-3.0.txt) without changing the frontend code.

The MIPS assembler, linker, objcopy and readelf come from [GNU Binutils 2.43.1](https://ftp.gnu.org/gnu/binutils/binutils-2.43.1.tar.xz), Free Software Foundation, Inc. and contributors, under [GPLv3](licenses/RecompFrontend-GPL-3.0.txt) or later. See the [source downloads](docs/APPIMAGE.md#source-downloads) and [build script](tools/build_builder_binutils.sh).

The game links N64ModernRuntime and RecompFrontend under [GPLv3](https://www.gnu.org/licenses/gpl-3.0.html). Distribution of a linked build would require GPLv3 compliance, including corresponding source, modifications and build scripts, plus independent permission for game material. The public tree omits ROM-derived code and data. Keep the resulting game private. Windows is unsupported and redistribution of the DirectX Shader Compiler DLLs requires a separate review.

## Artwork and screenshots

The original port’s `assets/icons/Logo.svg` and `assets/AppIcon.ico` are MIT-licensed. Lady Korine directed OpenAI Astra in creating the remaster’s HD textures, portrait and model work based on DMA Design’s characters. The build uses your dump for rigs, poses and geometry. The MIT grant excludes these character assets, the original game IP and every gameplay screenshot in `docs/screenshots/`. Screenshots illustrate the project. AI assistance does not confer permission to reuse underlying designs.

## Daisy’s voice

Daisy’s death scream, `assets/audio/female-scream.vadpcm`, is a conversion of **[Girl_Scream.wav](https://freesound.org/people/tcrocker68/sounds/235592/)** by **tcrocker68**, dedicated under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/). The source was `2.ogg` in [Female screams](https://opengameart.org/content/female-screams), collected by **congusbongus**. Entry 2 of the [archive](https://opengameart.org/sites/default/files/female_screams.zip)’s `license.txt` identifies Freesound recording 235592. Other recordings have their own terms.
