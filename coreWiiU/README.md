# Wii U core

Runs Wii U games with [Fractal](https://github.com/dfdx047/Fractal), an Android port of
[Cemu](https://github.com/cemu-project/Cemu), pinned at `fe6cb383d46a7bbe2beed58a37e82dd4d78c863c`.
[REVIEW.md](REVIEW.md) tells what was checked before it was taken in.

- `fractal/` the pinned core. Never edited.
- `overlay/` our versions of whole core files, see [its README](overlay/README.md)
- `oracle/` a program that compares the recompiler with the interpreter, see [its README](oracle/README.md)
- `bridge/` our C++ side, the CMake files, the list of libraries
- `../core-wiiu/` the Gradle module: the service, the connection to it, the option table, tests
- `../app/src/main/java/com/sbro/emucored/core/wiiu/WiiUSessionEngine.kt` the engine the app uses

## Build

Needed: NDK 29.0.14206865, SDK CMake 3.30.5, JDK 21, Git, PowerShell, about 10 GB on the drive.

Once, and again when the build says the recipe has changed:

```powershell
coreWiiU\prepare_dependencies.ps1 -InitializeDependencies
```

This fetches the submodules and builds the core's libraries (Boost, OpenSSL, curl and others) with the vcpkg that
the core pins. It is the only step that needs a network. Everything goes to `ecwiiu-build` in the root of the drive:
Boost and OpenSSL run into the Windows path limit in a longer folder. For another place pass `-WorkDir` and set the
Gradle property `emucored.wiiu.workDir`.

Then:

```powershell
.\gradlew :core-wiiu:assembleRelease :core-wiiu:testDebugUnitTest
```

The libraries are built for Android 8.0 (API 26), the app's lowest version, with our own triplet in
`bridge/vcpkg/triplets`; vcpkg's own one starts at API 28.

Both build types compile the core with full optimization, link-time optimization and the port's own optimization
profile (`fractal/src/android/pgo/fractal.profdata`, collected by the port from games on three devices). The debug
type only adds the core's log to the device log. A clean build of the module takes about four minutes with three
jobs, the libraries before it about fifteen. The packaged library has 18 MB, the fonts 27 MB.

## How the source is changed

`bridge/InjectRuntime.cmake` is run by the core's own `project()` call. `bridge/Runtime.cmake` then builds a few
sources from changed copies in the build folder. Each change names the exact text it replaces and stops the build when
that text is gone, so an update of the core cannot drop one silently:

- Console keys are set to zero, see REVIEW.md. The common key is read from the user's `keys.txt` or `otp.bin`.
- A pause also stops the console's clock and its screen refresh. Upstream only holds the threads, and the game
  returns to a jump in time.
- The GPU thread takes over a new or missing window by itself. Upstream gives up on a window that disappears at the
  wrong moment. A paused game shows its last picture on a new window.
- An idle console core rests. Upstream keeps one of the device's cores at 100 % to notice audio, alarms and new threads
  at once; here it stops with the processor's "wait for event", which wakes up within nanoseconds. `idle_rest=0` in
  `perf/tuning.txt` brings the old loop back for comparison.
- Mistakes of the interpreter that the oracle found: `ps_cmpo1` was missing, `mcrxr` wrote the wrong field, the
  multiply-add instructions rounded in between.
- Messages the core would show in a box go to the app. Player builds do not write the core's log to the device log.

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

The core draws in the console's resolution; more comes from a graphic pack made for the game. The option
`resolution` is a factor: the bridge searches the packs on disk for one that belongs to the game and has 16:9 presets
with `$width`, `$height` and `$gameHeight`, takes the preset nearest to the factor and turns it on. The app is told
which one, or that there is none. Packs are never downloaded here. `graphics_packs` turns on any other pack: one per
line, the folder below `graphicPacks`, then `category=preset` pairs, separated by tabs (`WiiUGraphicPack.encode`).

## Options

The table stands in `WiiUOptions.kt` and `bridge/WiiUOptions.cpp`; a test compares them.

| Key | Values | Default | Restart | Meaning |
|---|---|---|---|---|
| `resolution` | 0.5, 0.75, 1, 1.5, 2, 3, 4 | 1 | yes | Factor for the picture's resolution, through a graphic pack |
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
| Cemu, Fractal | MPL-2.0 (`fractal/LICENSE.txt`) |
| Frame generation in `fractal/src/Cafe/HW/Latte/Renderer/Vulkan/FrameGen` | GPL-3.0-or-later |
| `bridge/WiiURuntime.cpp` (follows the port's start code) and the changed copies of core files | MPL-2.0 |
| The rest of `bridge/`, `core-wiiu/`, `WiiUSessionEngine.kt` | GPL-3.0-or-later |
| Noto Sans JP, SC, KR and TC, packaged as the shared fonts of the console; Lato and Font Awesome, inside the library | SIL OFL 1.1 (`bridge/licenses`) |

Libraries from vcpkg keep their notices in `<work folder>/inst/emucored-arm64-android/share/<name>/copyright`.
