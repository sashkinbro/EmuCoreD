# Checks of the core

`ecd_vb_oracle` is a program for the device's shell. It is never part of the app. The games it plays are its own
(`test_rom.cpp`), so it needs no files.

| Suite | What it does |
|---|---|
| `cpu` | Random V810 programs: arithmetic, memory, branches, floating point, bit strings, system registers, code that changes itself, and noise. The reference runs a program in one go, the tested processor in many short pieces and from save states taken in the other one. Registers, memory, clock, save state and every access to the chips, with the registers and the time at that moment, must be equal. A program that differs is cut down to the instructions that matter and printed with its seed |
| `fpu` | Two million floating-point operations with awkward operands, compared with softfloat |
| `golden` | 600 frames of our games, picture and sound, against hashes written down when they were equal to those of the plain core we started from (`halt` is not: HALT stops at once here, there it ran on to the next event) |
| `games` | Our games, or a file: the same twice, the same after a save state in this console and in a new one, the same when nobody looks at some frames, the same whatever the colours are, and plain grey without colours |
| `all` | All of the above |
| `bench` | Milliseconds per frame, one part of the work after the other. `pack=<file>` for a colour pack |
| `load` | The console's own speed, asleep between the frames: percent of a core and processor time per frame |
| `list` | Hashes of every frame, to compare with another core |
| `shot` | A picture as the app shows it: `frame=100 to=shot.ppm colour_mode=auto view_mode=red_cyan` |
| `rom` | Writes one of our games to a file: `rom flag to=flag.vb` |

Our games are `poll`, `flag` and `halt`, which wait for the next frame in the three ways games do, and `noise1`, `noise2` and
so on, random instructions and data. A path plays a file. Options: `count=<programs of each kind>`, `seed=`, `only=<kind>`,
`examples=<n>`, `frames=`, `seconds=`, and `skip=<frames>` for `bench` and `load`: measure in play, not on a title screen.

`emucored_vb_session_contract <folder> [folder of the colour packs]` checks the bridge, and
`emucored_vb_run_ahead_contract flag <folder>` run-ahead.

```
bash core/vb/oracle/build.sh
adb push <folder>/ecd_vb_oracle /data/local/tmp/
adb shell "cd /data/local/tmp && chmod 755 ecd_vb_oracle && ./ecd_vb_oracle all"
```

A change to the core goes in only when `all` passes. Compare `bench` before and after on the same device, more than once: a
warm phone is slower.
