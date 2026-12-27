# EmuCoreD

[![Get EmuCoreD on Google Play](https://img.shields.io/badge/Google_Play-Get%20it%20on%20Google%20Play-414141?logo=googleplay&logoColor=white)](https://play.google.com/store/apps/details?id=com.sbro.emucored)
[![Support EmuCoreD on Patreon](https://img.shields.io/badge/Patreon-Support%20EmuCoreD-ff424d?logo=patreon&logoColor=white)](https://www.patreon.com/c/emucore/membership)
[![Join the EmuCoreD Discord](https://img.shields.io/badge/Discord-Join%20the%20server-5865F2?logo=discord&logoColor=white)](https://discord.com/invite/c5EBeNRpz2)
[![Website](https://img.shields.io/badge/Website-emucored.web.app-1f6feb?logo=googlechrome&logoColor=white)](https://emucored.web.app/)

EmuCoreD is a Nintendo library, launcher, and emulator frontend for Android. It supports twelve console families — Nintendo 3DS, Nintendo DS, Nintendo 64, GameCube, Wii, Wii U, Game Boy Advance, Game Boy, Game Boy Color, NES/Famicom, SNES/Super Famicom, and Virtual Boy — with ten ECD cores of its own line. The cores are part of the app, so no separate core download is needed.

## Supported Consoles

| Console | Core |
|---|---|
| Nintendo 3DS | ECD 3DS |
| Nintendo DS | ECD DS |
| Nintendo 64 | ECD N64 |
| GameCube and Wii | ECD GC/Wii |
| Wii U | ECD Wii U |
| Game Boy Advance | ECD GBA |
| Game Boy and Game Boy Color | ECD GB |
| NES / Famicom | ECD NES |
| SNES / Super Famicom | ECD SNES |
| Virtual Boy | ECD VB |

Official website: [https://emucored.web.app/](https://emucored.web.app/)

![Status](https://img.shields.io/badge/Status-Active%20Development-blue)

The project is under active development. Use your own legally obtained games.

## Highlights

- Twelve supported console families with ten ECD cores for ARM64 devices
- Vulkan, OpenGL ES, and software rendering where supported, with internal resolution up to 10x where the core supports it
- Unified game library with platform filters, metadata and title-ID extraction, IGDB cover art, search, and per-game settings
- GameCube and Wii disc support, including ISO, RVZ, WIA, GCZ, CISO, WBFS, and related formats
- ZIP archive scanning and launch for supported GBA, GB, GBC, NES, SNES, and Virtual Boy games; individual entries keep separate library and save identities
- A custom Vulkan driver catalog and file installation for compatible Adreno devices when using supported 3DS, DS, GameCube, Wii, and Wii U Vulkan renderers
- Home screen with shelves, recently played titles, and quick resume
- Screen layout controls for the dual-screen 3DS and DS displays, and the Wii U GamePad picture on a second screen
- In-game overlay with rendering, speed, and save-state controls
- Touch controls with a per-console layout editor and physical gamepad support
- Save states, plus 3DS SD card (sdmc) and NAND managers
- Still-image camera emulation for the outer and inner 3DS cameras
- Cheat catalogs for 3DS, Wii U, and retro consoles, and replacement texture catalogs for 3DS, GameCube, and Wii
- RetroAchievements and optional Discord integration
- Localized interface in 18 languages for phones, tablets, and Android TV

## What This Repository Contains

This repository contains the Android application, its Kotlin UI, the JNI frontend, the sources of the ECD cores, and the Gradle modules that build them for Android. No games, save data, or account credentials are included.

## Tech Stack

- Kotlin + Jetpack Compose
- Android DataStore and Room
- JNI bridge to native C++ built with CMake and the Android NDK
- Ten ECD cores in C++ driven by the app's own frontend
- Vulkan and OpenGL ES rendering paths with a shader chain runtime
- RetroAchievements integration through rcheevos
- Optional Discord Social SDK integration

## Current App Scope

EmuCoreD version `0.1.0` currently targets Android with:

- `minSdk 26` (Android 8.0)
- `targetSdk 37`
- package id `com.sbro.emucored`
- `versionCode 44`
- ARM64 devices only

## Building Locally

### Requirements

- Android Studio with Android SDK and NDK configured
- JDK 17 or newer to start Gradle; the build itself runs on JDK 25, which Gradle downloads when it is missing
- Android SDK 37 and Android NDK `29.0.14206865`
- CMake `3.30.5`
- The libraries of the Wii U core, built once with `core\wiiu\prepare_dependencies.ps1` (see [core/wiiu/README.md](core/wiiu/README.md))
- A Firebase configuration for this application at `app/google-services.json`

The optional RetroArch shader-chain runtime requires Rust and Cargo; without them, the built-in shader presenter remains available.

### Debug Build

```powershell
.\gradlew :app:assembleDebug
```

### Release Build

```powershell
.\gradlew :app:assembleRelease
```

Install `app/build/outputs/apk/debug/app-debug.apk` on an ARM64 Android device. The release APK is written to `app/build/outputs/apk/release/`. To produce a signed release, configure `emucored.release.storeFile`, `emucored.release.storePassword`, `emucored.release.keyAlias`, and `emucored.release.keyPassword` in `local.properties`. Keep signing credentials private.

### Optional Discord SDK

Discord support is built when a compatible Discord Social SDK directory is supplied through `emucored.discord.sdkDir` in `local.properties`, a Gradle property with the same name, or `DISCORD_SDK_DIR`. The directory must contain `include/discordpp.h`, `arm64-v8a/libdiscord_partner_sdk.so`, and `discord_partner_sdk.aar`. The SDK is not included in this repository.

## Project Structure

- `app/` Android application, Kotlin UI, and JNI frontend sources
- `app/src/main/cpp` Native bridge and core integration
- `app/src/main/res` Android resources and translations
- `core/` All ECD cores, see [core/README.md](core/README.md)
- `core/n3ds`, `core/nds`, `core/n64`, `core/gcwii`, `core/wiiu`, `core/gba`, `core/gb`, `core/nes`, `core/snes`, `core/vb` One core each: the engine in `ecd/`, our native side in `bridge/`, the Gradle module in `android/`
- `core/common` Native code shared by the cores
- `core/tests` Checks that run on a device
- `IGDB/` Local catalog tooling (not part of the app build)

All twelve console families are integrated into the app and launchable.

## Supported Content

- **Nintendo 3DS:** The library discovers 3DS, CCI, CXI, APP, CIA, Z3DS, ZCCI, ZCXI, ZCIA, 3DSX, Z3DSX, ELF, and AXF files. Launch compatibility depends on the format and encryption; use decrypted game images, and note that compressed ZCCI and ZCXI are not accepted by the core. CIA packages are installed to the emulated system; encrypted packages require appropriate system keys or decrypted content.
- **Nintendo DS:** `.nds`, `.srl`, and `.dsi` images, including DS save states, on-screen controls, screen swapping, and DS cover art. DSi catalog entries are listed for discovery; DSi-mode execution is not implemented yet and requires DSi BIOS/NAND files.
- **Nintendo 64:** `.n64`, `.z64`, and `.v64` cartridge images.
- **GameCube:** GCM, ISO, RVZ, WIA, GCZ, CISO, and TGC images, plus DOL and ELF homebrew.
- **Wii:** ISO, RVZ, WIA, GCZ, CISO, WBFS, and WAD images, plus DOL and ELF homebrew. Split ISO and WBFS sets are supported.
- **Wii U:** WUA archives, game folders with `code`, `content`, and `meta`, WUHB and RPX homebrew, and WUD and WUX disc images. Encrypted disc images need a `keys.txt` with the keys of your own discs, titles in installation format the `otp.bin` of your own console; the app contains neither. Quick saves hold the whole memory of the console, so one can take several hundred megabytes; a newer version of the core may refuse an older quick save, while the games' own saves always stay.
- **Game Boy Advance:** `.gba` and `.agb`.
- **Game Boy:** `.gb` and `.sgb`.
- **Game Boy Color:** `.gbc` and `.cgb`.
- **NES/Famicom:** `.nes`, `.unf`, `.unif`, and `.fds`.
- **SNES/Super Famicom:** `.sfc`, `.smc`, `.swc`, and `.fig`.
- **Virtual Boy:** `.vb` and `.vboy`. The picture is for one eye by default, and the core options offer both eyes side by side and coloured glasses. A game with a colour pack in the app is shown in colour, any other in the red of the console.

ZIP archives are supported for GBA, GB, GBC, NES, SNES, and Virtual Boy game entries; support for ZIP archives does not extend to every console or archive format. Compatibility and performance vary by game, device, renderer, and driver stack. No games, save data, or account credentials are included here.

## Content Catalogs

- [Cheat catalogs](https://github.com/sashkinbro/EmuCoreD-Cheat) for Nintendo 3DS, Wii U, and the supported retro consoles
- [Texture packs](https://github.com/sashkinbro/EmuCoreD-Textures) for Nintendo 3DS, GameCube, and Wii

The catalogs credit the original sources. Redistributable files are mirrored in their respective catalog releases; entries without redistribution permission link to their authors' downloads.

## Notes

- Game images, save data, and account credentials are not distributed with this project.
- Compatibility, performance, and graphics behavior vary by game, device, renderer, and driver stack.
- Releases marked as "parallel" are identical to the primary build but use an alternate package ID, so they can be installed side by side.

## Support

If you want to support ongoing development:

- Google Play: [Get EmuCoreD](https://play.google.com/store/apps/details?id=com.sbro.emucored)
- Website: [https://emucored.web.app/](https://emucored.web.app/)
- Patreon: [https://www.patreon.com/c/emucore/membership](https://www.patreon.com/c/emucore/membership)
- Discord: [https://discord.com/invite/c5EBeNRpz2](https://discord.com/invite/c5EBeNRpz2)
- More apps by the author: [Google Play developer page](https://play.google.com/store/apps/dev?id=7136622298887775981)

## License and trademarks

The root [LICENSE.TXT](LICENSE.TXT) is the GNU GPL, version 2 or later. A file that names another license is under that one; every core keeps its license texts and copyright lines in its folder.

EmuCoreD is independent of Nintendo, IGDB, Discord, RetroAchievements, and the projects listed below. Nintendo 3DS, Nintendo DS, Nintendo 64, GameCube, Wii, Wii U, Game Boy Advance, Game Boy, Game Boy Color, NES, SNES, and Virtual Boy are trademarks of Nintendo. Game artwork and game data belong to their respective owners.

## Where we started

We did not write the ECD cores from nothing. Each one began as a copy of an open source emulator. From there on we changed them for this app: Android integration, input, renderers, recompilers, speed, and fixes. Problems in ECD cores are ours, so please report them here and not to these projects.

| ECD core | Started from | Revision | License |
|---|---|---|---|
| 3DS | [Azahar](https://github.com/azahar-emu/azahar), which is based on Citra | vendored copy | GPL-2.0-or-later |
| DS | [melonDS](https://github.com/melonDS-emu/melonDS) | 1.1, vendored copy | GPL-3.0-or-later |
| N64 | [Mupen64Plus-Next](https://github.com/libretro/mupen64plus-libretro-nx) with GLideN64 and ParaLLEl | `15bada8590` | GPL-2.0-or-later, parts under LGPL and MIT |
| GC/Wii | [Dolphin](https://github.com/dolphin-emu/dolphin) | `413bd3dad0` | GPL-2.0-or-later, as a whole GPL-3.0 |
| Wii U | [Cemu](https://github.com/cemu-project/Cemu) through its Android port [Fractal](https://github.com/dfdx047/Fractal) | `fe6cb383d4` | MPL-2.0, frame generation GPL-3.0-or-later |
| GBA | [mGBA](https://github.com/mgba-emu/mgba) | `ebad43b94f` | MPL-2.0 |
| GB | [SameBoy](https://github.com/LIJI32/SameBoy) | `ea667ad79a` | MIT (Expat) |
| NES | [Nestopia JG](https://gitlab.com/jgemu/nestopia) | `953bc5a8f6` | GPL-2.0-or-later |
| SNES | [bsnes](https://github.com/bsnes-emu/bsnes) | `11fa5e7608` | GPL-3.0-or-later |
| VB | [Beetle VB](https://github.com/libretro/beetle-vb-libretro), which is based on Mednafen, with colours from [VBoyColor](https://github.com/yuk27/VBoyColor) | `3d8052c`, `9d1e517` | GPL-2.0-or-later, as a whole GPL-3.0, sound buffer LGPL-2.1-or-later |

Achievements use [rcheevos](https://github.com/RetroAchievements/rcheevos) (MIT). Thank you to everyone who worked on these projects.
