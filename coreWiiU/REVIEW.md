# Safety review of the Wii U core

Reviewed 2026-12-23, before anything was built or run.

- Core: https://github.com/dfdx047/Fractal at `fe6cb383d46a7bbe2beed58a37e82dd4d78c863c` (v0.3-beta).
- Compared with: upstream Cemu `3b103161` (the last upstream commit it merged) and the Android port
  SSimco/Cemu `8759323e` (its fork point). Both commits were fetched from their own repositories and
  are really part of the core's history.
- Method: the repository was cloned without running any of its files, then the difference was read and
  searched. This is a review by reading and searching, not a proof. The large emulation files
  (recompiler, renderer) were searched for system calls, files, network and process use, not read line
  by line.

**Result: nothing hostile and nothing unexplained was found. The build may go ahead.**

## What was checked

| Question | Finding |
|---|---|
| Who wrote the difference | About 400 commits, nearly all by the maintainer (two names, one address), 2 by the author of Cemu Plus, 3 by upstream's Exzap |
| Submodules | All seven point to their original projects, and every pinned commit is in that project's main branch. Each pin is also the one used by upstream Cemu or by SSimco |
| Downloads or programs run by CMake | Only `git log` (for a version string), and `git fetch --unshallow` in vcpkg. We do not use that branch of the script, see below |
| Programs in the tree | None used by us. `gradle-wrapper.jar` belongs to their app, which we do not build |
| Opaque files | One: `src/android/pgo/fractal.profdata`, an LLVM optimisation profile. The NDK's own tool reads it as a normal profile of 21,065 functions. It holds counters, not code |
| Long encoded strings or hidden code | None |
| Network code in the core | Only Cemu's own: Nintendo and Pretendo addresses for online play, and the network functions games call. The fork added no address to the native code |
| Network code in their app | An updater, a driver list, graphic packs and a "community shaders" service. All of it is Kotlin in `src/android/app/src/main/java`, which we do not build or package |
| Files outside emulation | Only its own data folder, plus reading `/proc/self`, `/sys/devices/system/cpu` and the names of the GPU devices in `/dev` |
| Loading other code | `libvulkan.so`, a GPU driver chosen by the user, `libandroid.so` for performance hints |
| Starting programs, root, tracing | None. The crash handler writes a report to the log and hands the signal back to Android |

## Things worth knowing

- **Frame generation** (`FrameGen/`, GPL-3.0-or-later) reads the shaders out of a `Lossless.dll` that a
  user would have to supply. We never switch it on and never look for that file.
- **Developer hooks.** Text files in the core's `perf` folder can set environment variables for the GPU
  driver, replay input and take pictures. The folder is private to the app, so only the app could put
  them there. The core also keeps a small performance log of the last sessions in that folder.
- **The core's crash report** contains a piece of the game's memory around the crash. It goes to the
  device log and to `log.txt` in private storage. Nothing sends it anywhere.
- **Games can open network connections themselves**, as on a console. EmuCoreD does not offer online play
  and does not configure an online account.
- **The maintainer is one person and the project is six weeks old.** The pin protects us from later
  changes, but not from the repository disappearing. A mirror is advisable.

## Console keys in the source

The core's source holds keys of the console and of online services, all of them already present in upstream
Cemu. They are not a danger to anyone's device, but they must not ship with EmuCoreD, so our build works on
copies of these files with the key bytes set to zero (`bridge/Runtime.cmake`):

| File in `src` | What was in it | Effect of leaving it out |
|---|---|---|
| `Cemu/ncrypto/ncrypto.cpp` | the console's common key | read from the user's own `otp.bin` instead; needed only for titles in installation format (`title.tmd`, `title.tik`) |
| `Cafe/IOSU/ccr_nfc/iosu_ccr_nfc.cpp`, `Cafe/OS/libs/nn_nfp/AmiiboCrypto.h` | amiibo keys | figures cannot be read; not offered in this version |
| `Cafe/OS/libs/nn_idbe/nn_idbe.cpp`, `Cemu/napi/napi_idbe.cpp`, `Cafe/IOSU/nn/boss/boss_service.cpp`, `Cemu/napi/napi_act.cpp` | keys and identifiers of online services | online play is not offered |
| `Cafe/Filesystem/FST/KeyCache.cpp` | an example line written to a new `keys.txt` | none |

The submodule itself still points to the original files. Two public identifiers of online services
(`nn_act.cpp`, `nn_olv_Common.h`) stay in: they are not secret and nothing uses them without an account.

After the build the finished library was searched for the original bytes of every key: none is in it.

## Build tools

The core needs libraries from vcpkg (https://github.com/microsoft/vcpkg, pinned by the core). Its first
use downloads `vcpkg.exe` from Microsoft's release page and then the library sources and a few build
tools; vcpkg checks the checksum of each source and tool. We use our own package list in
`bridge/vcpkg/`, so no package list or script of the fork takes part.

## Fonts

`bin/resources/sharedFonts` has four fonts named `CafeStd`, `CafeCn`, `CafeKr` and `CafeTw`. They are
Google/Adobe Noto Sans JP, SC, KR and TC (Medium, 1.004), converted to TrueType, under the SIL Open
Font License 1.1 according to their own name tables. They are not Nintendo's fonts. They may be shipped
with the licence text and the Adobe copyright line. All four came with upstream Cemu's first public
commit and the fork has not changed them.

Two more fonts are compiled into the library: Lato Medium 2.015 (Copyright 2011-2015 tyPoland Lukasz Dziedzic),
which stands in when the shared fonts are missing, and Font Awesome (Copyright Dave Gandy) for symbols. Both are
under the SIL Open Font License 1.1 too.
