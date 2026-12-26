# ECD cores

Ten cores run twelve consoles. Each has a folder of its own:

| Folder | Consoles |
|---|---|
| `n3ds/` | Nintendo 3DS |
| `nds/` | Nintendo DS |
| `n64/` | Nintendo 64 |
| `gcwii/` | GameCube and Wii |
| `wiiu/` | Wii U, see [its README](wiiu/README.md) |
| `gba/` | Game Boy Advance |
| `gb/` | Game Boy and Game Boy Color |
| `nes/` | NES / Famicom |
| `snes/` | SNES / Super Famicom |
| `vb/` | Virtual Boy, see [its checks](vb/oracle/README.md) |

Inside a console's folder:

- `ecd/` the engine
- `bridge/` our C++ side: JNI, picture, sound, input, save states
- `android/` the Gradle module `:core-<folder>` that builds the library
- `tests/` checks that run on a device, where there are any

The 3DS engine keeps its bridge inside, in `n3ds/ecd/src/android/app/src/main/jni`.

Shared parts: `common/` holds frame pacing, picture geometry, rewind, run-ahead and cheat types with their tests,
`tests/` the script that runs the engine checks on a device:

```powershell
.\core\tests\run_android_contracts.ps1 -DeviceSerial '<adb serial>' -Core all
```

## Build

Android Studio's NDK 29.0.14206865 and SDK CMake 3.30.5 build everything for ARM64, Android 8.0 and up. A single core:

```powershell
.\gradlew :core-gba:assembleRelease
```

Only the Wii U core needs a step before that, described in its README.

`-DEMUCORED_DIAGNOSTICS=ON`, the setting of debug builds, turns on logs and dumps for development. Release builds
leave them out.

## Licences

The cores grew out of open source projects. The [README of the repository](../README.md#where-we-started) lists them at
its end. Their licence texts and copyright lines stay in the `ecd/` folders, and the licence of a file is the one it names.
