# Body Harvest Remastered 0.5.3

Body Harvest with enhanced visuals, modernized controls, and some new features. Play as Adam or Daisy and swap roles aboard Alpha One. This unofficial Linux remaster builds on Daniel Gomes Vieira’s [Body Harvest: Recompiled](https://github.com/danielgomesvieira2000/body-harvest-recomp), a native port powered by [N64Recomp](https://github.com/N64Recomp/N64Recomp).

[**Linux builder**](https://github.com/ladykorine/body-harvest-remastered/releases/latest) · [Build from source](docs/BUILDING.md#manual-build) · [Screenshots](#screenshots)

<p>
  <img src="docs/screenshots/outskirts.webp" width="49%" alt="Daisy outside Alpha One facing the village and its raised bridge">
  <img src="docs/screenshots/sunset.webp" width="49%" alt="Daisy exploring a city at sunset in widescreen">
</p>

## Features

Choose an operative when starting or resuming a save. Inside the Alpha One, press **E** near your partner to **Talk** or **Swap Character**. The map, dialogue and comms portraits follow your choice. You may also select character when starting the game / loading save. 

| Operative | Health on foot | Walk speed | Starting weapon |
| --- | ---: | ---: | --- |
| Adam | 100% | 100% | Laser Pistol |
| Daisy | 70% | 115% | Laser Rifle |

Both lasers have unlimited ammo. Press **Esc** for settings. Turn off **General → Use New Starting Weapons** for the original pistol.

- **Combat** — Move with **WASD** while aiming (right-click) or firing (left-click). **Q/R** cycle weapons. **F2** toggles mouse capture.
- **Vehicles** — Hold **E** and walk up to a vehicle to enter. **General → Camera-Guided Vehicle Steering** starts on. Steer manually to override it. Remap mouse, keyboard and gamepad actions by vehicle type under **Controls**.
- **Cameras** — Press **V** indoors for overhead or shoulder view. Outdoors, **General → Over-the-Shoulder Camera** starts on.
- **Graphics** — Switch between HD and original characters with **HD Models**. Enable **HD Distant Scenery** and raise **Draw Distance** from 800% to 3200% to see the whole level. **Object Draw Distance → 0** removes the separate limit on loaded objects.
- **Display** — Choose **Aspect Ratio → Expand** for widescreen and **Framerate → Display** to match your monitor. **Graphics → Disable LOD** starts on for full mesh detail at a distance. **F1** opens the HUD editor.
- **Savestate** — Save or load any of 10 slots during outdoor gameplay. Regular saves still work.
- **Cheats** — Unlock worlds, spawn vehicles, get weapons, restore health and fuel, or toggle invincibility and infinite ammo or fuel. Use **Noclip Flight** outdoors on foot with **WASD**, **Space/Ctrl** for height and **Shift** to boost.
- **Playable Daisy** - Daisy is now a playable character, with art assets based on her concept art and original in-game art. When sitting on the ship, she will wear her original skimpy outfit. During gameplay, she will wear a combat suit. Some dialog and story tidbits take playing as Daisy into account but she is NOT FULLY TESTED yet. 
- **New Weapons** - Adam starts with an enhanced laser pistol, Daisy starts with a powerful laser rifle. This can be toggled off even during live gameplay to revert to original pistol.  

## Getting started

**0.5.3 is the licensing, credits and compliance baseline.** Gameplay is unchanged. If you cloned an earlier version, [start with a fresh checkout](docs/BUILDING.md#updates).

You’ll need **Linux x86-64**, a Vulkan-capable GPU, the [build dependencies](docs/BUILDING.md#requirements) and your own **Body Harvest (USA)** `.z64` dump. One Builder download includes the AppImage runtime, MIPS tools and project files. It fetches pinned dependencies and compiles the game on your machine.

1. Download [Body-Harvest-Builder-x86-64.AppImage](https://github.com/ladykorine/body-harvest-remastered/releases/latest/download/Body-Harvest-Builder-x86-64.AppImage) into a writable folder.
2. Run these commands there and choose your dump, or put `rom.z64` beside the builder first.

   ```sh
   chmod +x Body-Harvest-Builder-x86-64.AppImage
   ./Body-Harvest-Builder-x86-64.AppImage
   ```

3. Launch **`Body-Harvest-Remastered-x86-64.AppImage`** to play. Keep `rom.z64` and `.daisy-user-data/` beside it.

<details>
<summary>Build manually from source</summary>

Install the [Linux dependencies](docs/BUILDING.md#requirements), including MIPS binutils for a manual build, then run the following.

```sh
git clone https://github.com/ladykorine/body-harvest-remastered.git
cd body-harvest-remastered
bash tools/build_linux.sh "/path/to/Body Harvest (USA).z64"
./Body-Harvest-Remastered-x86-64.AppImage
```

</details>

[Build guide](docs/BUILDING.md) · [Updates](docs/BUILDING.md#updates) · [Troubleshooting](docs/BUILDING.md#troubleshooting)

**Windows is currently unsupported.** For a native build, ask a coding agent to adapt the [upstream guide](https://github.com/danielgomesvieira2000/body-harvest-recomp/blob/main/docs/BUILDING.md) using WSL2 for recompilation and CMake with clang-cl for Windows.

## Screenshots

<p align="center">
  <img src="docs/screenshots/Screenshot_20261231_104635.png" width="78%" alt="Select Your Operative screen with Adam and Daisy. Daisy is selected with 115 speed and 70 health.">
</p>

<p>
  <img src="docs/screenshots/rain.webp" width="60%" alt="Daisy by Alpha One in the rain">
  <img src="docs/screenshots/daisy.webp" width="38%" alt="Close-up of Daisy’s HD field armor">
  <img src="docs/screenshots/alpha-one.webp" width="49%" alt="Daisy standing beside Adam aboard Alpha One">
  <img src="docs/screenshots/comms.webp" width="49%" alt="Adam calling Daisy on the comms display">
  <img src="docs/screenshots/landing.webp" width="49%" alt="Alpha One at the edge of the blue barrier">
  <img src="docs/screenshots/valley.webp" width="49%" alt="Daisy looking across a mountain valley">
</p>

## Documentation

- [Linux build guide](docs/BUILDING.md)
- [Original port internals](https://github.com/danielgomesvieira2000/body-harvest-recomp/blob/711a2b6fe2a3843ecbf31941d439be858948d7f4/docs/PORTING.md)
- [Game internals](https://github.com/danielgomesvieira2000/body-harvest-recomp/blob/711a2b6fe2a3843ecbf31941d439be858948d7f4/docs/GAME-INTERNALS.md)
- [Changelog](CHANGELOG.md) · [Licenses and credits](THIRD_PARTY_NOTICES.md) · [AppImage sources](docs/APPIMAGE.md)

## Credits

- [Body Harvest](https://en.wikipedia.org/wiki/Body_Harvest) - Developed by DMA Design and published by Midway Games, released October 20 1998. 
- [Body-Harvest-Recomp](https://github.com/danielgomesvieira2000/body-harvest-recomp) by danielgomesvieira2000
- [N64Recomp and N64ModernRuntime](https://github.com/N64Recomp) by Mr-Wiseguy and contributors
- [RT64](https://github.com/rt64/rt64) by Dario and contributors
- [RecompFrontend](https://github.com/N64Recomp/RecompFrontend) by the N64Recomp contributors
- [PromptFont](https://github.com/Shinmera/promptfont) by Yukari "Shinmera" Hafner and Severin Meyer, for the controller glyphs
- [body-harvest-decompilation](https://github.com/jaytheham/body-harvest-decompilation) by jaytheham and
  contributors: its matching build is what the recompiler reads, and its names are used throughout
- [BodyHarvest-PC-Port](https://github.com/12feihu/BodyHarvest-PC-Port) by 12feihu, whose notes on RT64's
  L3DEX handling, the audio microcode and the game's culling pointed this port in the right direction
- Daniel Gomes Vieira and the [Wave Race 64, Hybrid Heaven, Pilotwings 64 and Rayman 2 port contributors](THIRD_PARTY_NOTICES.md#port-integration) for the launcher, controls, tools and interface
- Daisy’s death scream — [Girl_Scream.wav](https://freesound.org/people/tcrocker68/sounds/235592/) by **tcrocker68**, [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/), via [congusbongus on OpenGameArt](https://opengameart.org/content/female-screams)
- HD character art and models — Lady Korine with OpenAI Astra, based on DMA Design’s original designs

## AI use

The original Body Harvest: Recompiled port was built with Claude Code. Its code, patches, tools, documentation and artwork were written
by Claude (Anthropic), directed and tested by Daniel Gomes Vieira. The libraries and research it builds
on are the work of the people credited above.

The Remaster was developed using OpenAI Astra directed by Lady Korine. Replacement artwork and textures were created specifically for this project using AI-assisted development tools. No ownership of the original Body Harvest characters, designs, trademarks or intellectual property is claimed. All rights in the underlying game remain with their respective rights holders.

## License

The project’s original code is [MIT-licensed](LICENSE). **Game IP, screenshots and HD character artwork are excluded.** AI assistance grants no rights to the underlying designs.

The locally built game links GPLv3 software and contains code from your dump. Keep the game and ROM private. See [credits and license texts](THIRD_PARTY_NOTICES.md) and [AppImage runtime source and relinking](docs/APPIMAGE.md).
