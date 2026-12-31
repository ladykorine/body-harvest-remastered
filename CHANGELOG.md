# Changelog

## 0.5.3 — Licensing, credits and compliance

The first available release and the new Git baseline. Gameplay and save formats are unchanged.

- Pin RecompFrontend to its GPLv3-licensed revision and include its license in the Builder and locally built game.
- Restore upstream MIT notices, credit both PromptFont authors and document the origin of Daisy’s CC0 recording.
- Clarify the exclusions for game IP, screenshots and HD character artwork.
- Bundle the runtime, project inputs, four MIPS tools and notices in a single Builder AppImage. Source downloads are linked separately for anyone rebuilding the tools.

Earlier entries document development history. Older downloads and tags have been retired.

## 0.5.2 — Restored projectile trails

- Build the remastered menu, launcher, HUD and overlay hooks directly from the C++ sources.
- Restore L3DEX lines and projectile trails in both the Linux builder and manual builds.
- Pin the 0.5.2 builder to the same source revision as the release tag.

## 0.5.1 — Camera and graphics defaults

- New profiles start with Over-the-Shoulder Camera and Camera-Guided Vehicle Steering enabled under General.
- Disable LOD starts enabled under Graphics. Existing preferences carry over, including the old shoulder camera setting.
- The Linux builder checks for newer versions and points to Releases.

## 0.5.0 — Body Harvest Remastered

- Choose Adam or Daisy, switch aboard Alpha One and use HD character models.
- Customize mouse aiming, vehicle controls, cameras, draw distance and the HUD.
- Use ten outdoor savestate slots and a new cheats menu.
- Build a Linux AppImage from your own dump. See the [build guide](docs/BUILDING.md).

[Original port release notes](https://github.com/danielgomesvieira2000/body-harvest-recomp/blob/711a2b6fe2a3843ecbf31941d439be858948d7f4/docs/releases/0.1.0.md)
