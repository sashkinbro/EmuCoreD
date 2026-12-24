# Wii U core

- `ecd/` the engine
- `bridge/` our C++ side, the CMake files, the list of libraries
- `android/` the Gradle module `:core-wiiu`: the service, the connection to it, the option table, tests
- `oracle/` a program that compares the recompiler with the interpreter, see [its README](oracle/README.md)
- `../../app/src/main/java/com/sbro/emucored/core/wiiu/WiiUSessionEngine.kt` the engine the app uses

## Build

Needed: NDK 29.0.14206865, SDK CMake 3.30.5, JDK 21, Git, PowerShell, about 10 GB on the drive.

Once, and again when the build says the recipe has changed:

```powershell
core\wiiu\prepare_dependencies.ps1
```

This fetches vcpkg at a fixed version and builds the core's libraries (Boost, OpenSSL, curl and others) with it. It is
the only step that needs a network. Everything goes to `ecwiiu-build` in the root of the drive:
Boost and OpenSSL run into the Windows path limit in a longer folder. For another place pass `-WorkDir` and set the
Gradle property `emucored.wiiu.workDir`.

Then:

```powershell
.\gradlew :core-wiiu:assembleRelease :core-wiiu:testDebugUnitTest
```

The libraries are built for Android 8.0 (API 26), the app's lowest version, with our own triplet in
`bridge/vcpkg/triplets`; vcpkg's own one starts at API 28.

Both build types compile the core with full optimization, link-time optimization and an optimization
profile (`ecd/pgo/wiiu.profdata`, collected from games on three devices). The debug
type only adds the core's log to the device log. A clean build of the module takes about four minutes with three
jobs, the libraries before it about fifteen. The packaged library has 18 MB, the fonts 27 MB.

`bridge/InjectRuntime.cmake` is run by the engine's own `project()` call, `bridge/Runtime.cmake` at the end of its
CMake file. The second one adds the parts of the bridge that the engine calls and links the library of the app.

## What we changed in the engine

- **No console keys.** The keys of the console, of amiibo and of online services are zero in the source. The common key
  is read from the user's `keys.txt` or `otp.bin`; amiibo and online play are not offered.
- **Pause.** It also stops the console's clock and its screen refresh, so a game does not return to a jump in time.
- **Windows.** The GPU thread takes over a new or missing window by itself, also while the game is paused, and lets go
  of the old one first: Android does not let two surfaces use one window. A paused game shows its last picture on it.
- **Idle cores rest.** The main core has to notice audio, alarms and new threads at once and used to spin for that. Now
  it stops with the processor's "wait for event", which wakes up within nanoseconds when the watched word is written
  and at the latest after about 100 us. An alarm due sooner is awaited with `isb`.
- **Short waits.** Some games poll with waits far shorter than the console could do (29 ns, 1.5 million times a second).
  A wait that times out lasts at least `short_wait_us`; an event still ends it at once.
- **Refresh.** The console's refresh follows the one of the display (`DisplayPhase.cpp`).
- **Resolution.** The pictures a game draws its screens on can be up to ten times larger, without a pack (`ResolutionScale.h`).
- **Less work for the GPU.** The picture of a screen that nobody sees is not drawn (`HiddenScreen.h`), and clears become
  part of the render pass that draws on the picture (`PendingClears.h`).
- **Exact positions.** A game often draws an object twice, its depth first and its colour later with another shader.
  `invariant precise` makes a phone's driver compute both positions alike. Without it pieces were missing.
- **Shaders.** Targets without a value from the shader, and vertex shaders replaced in place (`ShaderFixes.h`).
- **Recompiler.** Translated functions call each other directly (`DirectLinks.h`), paired singles use NEON.
- **Interpreter.** It is the reference for the recompiler. `ps_cmpo1` was missing, `mcrxr` wrote the wrong field, the
  multiply-add instructions rounded in between.
- **Also:** the tiling aperture of GX2, more volume functions (`SoundMixes.cpp`), data of a host thread
  (`ThreadData.h`), names of a pack's shader files read alike on every Android version.
- **Messages** the core would show in a box go to the app. Player builds do not write the log to the device log.

The switches named here are lines like `idle_rest=0` in `perf/tuning.txt`; they exist to compare old and new.

Frame generation is compiled in, because taking it out would touch the renderer in many places. It is switched off on
every start and not offered.

## Architecture

```
app process                                   ":wiiu" process
WiiUSessionEngine -> WiiUSession --AIDL--> WiiUService -> WiiUNative -> bridge -> core
```

The core cannot free everything it takes, and ends its process on fatal errors. So each game gets a process of its
own. `WiiUService` is not exported.

- **Start.** `WiiUAndroidHost` binds the service. A process that has already played is ended first. The bridge looks
  at the file before the slow part of the start, so missing keys show at once.
- **Stop.** The core writes and closes the game's files, reports it, the app lets go and the process ends. If it does
  not answer for ten seconds the app ends it.
- **Death of the process.** Seen through the binder. A start fails with `wiiu_process_died`; a running game turns to
  "not running" with that reason. Calls into a dead process do nothing.
- **Death of the app.** The service stops the game properly and then ends.
- **Input** goes one way, without waiting. The service reads the motion sensors itself.
- **Windows.** While there is no TV surface the core draws into a small image reader whose pictures are dropped.
- **Java from the core.** The game's threads are fibers that move between system threads, so the bridge never enters
  Java from them. Two threads of its own do that: one for events, one for files.
- **Chosen files.** The core opens `content://` addresses itself. Permissions for them belong to the whole app, so
  they hold in this process too.

`WiiUSessionState` holds the phases of a session and is tested without Android, as is `WiiUSession` against a
stand-in process.

## Files of the user

All below the folder given at the start:

| Path | Content |
|---|---|
| `keys.txt` | keys of disc images (WUD, WUX), one per line, `#` starts a comment |
| `otp.bin` | dump of the user's own console, only for titles in installation format |
| `mlc01/` | the console's storage: saves in `usr/save`, updates and add-ons in `usr/title` |
| `graphicPacks/` | community graphic packs |
| `config/`, `cache/`, `log.txt` | the core's settings, compiled shaders, log |

EmuCoreD ships no keys and no Nintendo files.

Formats: WUA, a folder with `code`, `content` and `meta`, WUD, WUX, `title.tmd` with its files, WUHB, RPX and ELF.

## Resolution

The option `resolution` is a factor for the pictures a game draws its screens on. Games with a graphic pack of their own for the
resolution can use that instead: `graphics_packs` turns on packs on disk, one per line, the folder below
`graphicPacks`, then `category=preset` pairs, separated by tabs (`WiiUGraphicPack.encode`). The app is told the factor
that is in use; a device without enough memory gets a smaller one.

## Options

The table stands in `WiiUOptions.kt` and `bridge/WiiUOptions.cpp`; a test compares them.

| Key | Values | Default | Restart | Meaning |
|---|---|---|---|---|
| `resolution` | 0.5, 0.75, 1, 1.5, 2 to 10 | 1 | yes | Factor for the picture's resolution |
| `graphics_packs` | text | empty | yes | Other graphic packs, see above |
| `aspect_ratio` | auto, stretch | auto | no | Keep 16:9 or fill the surface |
| `main_screen` | tv, gamepad | tv | no | Which screen the main surface shows; a second surface shows the other |
| `upscale_filter` | linear, bicubic, hermite, nearest, fsr, sgsr, sgsr_edge | bicubic | no | How a smaller picture is enlarged |
| `downscale_filter` | linear, bicubic, hermite, nearest | linear | no | How a larger picture is reduced |
| `upscale_sharpness` | 0 to 100 in tens | 100 | no | Sharpening of FSR and SGSR |
| `vsync` | true, false | false | no | Wait for the display's refresh |
| `async_shaders` | true, false | true | no | Compile shaders in the background: less stutter, objects may appear late |
| `accurate_barriers` | true, false | true | no | Exact order of GPU work; off is faster and can cause graphics errors. Mali devices skip most of it anyway |
| `gpu_sync` | auto, full, fast | auto | yes | Whether the game waits for the GPU as on the console; auto follows the game's profile |
| `accurate_shader_math` | auto, true, false | auto | yes | The console's special multiplication rules; auto follows the game's profile |
| `turnip_sysmem` | true, false | true | yes | Turnip drivers only: draw in system memory instead of tiles |
| `custom_driver_path` | text | empty | yes | Folder of a GPU driver with its `meta.json` |
| `cpu_backend` | auto, multicore, singlecore, interpreter | auto | yes | How the console's processor is run; the interpreter is very slow |
| `thread_quantum` | auto, 20000, 45000, 60000, 80000, 100000 | auto | yes | Time slice of the game's threads in cycles; for single games that hang |
| `power_saving` | true, false | false | no | Let idle cores sleep and stay off the fastest one |
| `language` | japanese, english, french, german, italian, spanish, chinese, korean, dutch, portuguese, russian, taiwanese | english | yes | Language of the console |
| `boot_sound` | true, false | false | yes | The game's start sound while its shaders load |
| `audio_enabled` | true, false | true | no | Sound of both screens |
| `volume` | 0 to 100 | 100 | no | Volume of the TV |
| `gamepad_volume` | 0 to 100 | 50 | no | Volume of the GamePad's speakers; many games play the same on both |
| `audio_latency` | 12, 24, 36, 48, 72, 96 | 24 | no | Sound kept ready, in milliseconds; more is steadier and later |
| `controller` | gamepad, pro | gamepad | no | What the first player holds; the others get Pro Controllers |
| `motion` | true, false | true | no | The device's sensors as the GamePad's |
| `rumble` | true, false | true | no | Vibration |

## Errors

`WiiUErrors.kt` lists the codes with their meaning.

## Limits

No save states: the core has none. No online play and no amiibo. No OpenGL. Speed can be set to 0.5, 1, 2 and 4 only,
and the core does not measure how close to full speed it runs.

## Licences

| Part | Licence |
|---|---|
| The engine in `ecd/` | MPL-2.0 (`ecd/LICENSE.txt`), where a file names no other |
| Frame generation in `ecd/src/Cafe/HW/Latte/Renderer/Vulkan/FrameGen` | GPL-3.0-or-later |
| `bridge/WiiURuntime.cpp` (follows the engine's start code) | MPL-2.0 |
| The rest of `bridge/`, `android/`, `WiiUSessionEngine.kt` | GPL-3.0-or-later |
| Noto Sans JP, SC, KR and TC, packaged as the shared fonts of the console; Lato and Font Awesome, inside the library | SIL OFL 1.1 (`bridge/licenses`) |

Libraries from vcpkg keep their notices in `<work folder>/inst/emucored-arm64-android/share/<name>/copyright`.
