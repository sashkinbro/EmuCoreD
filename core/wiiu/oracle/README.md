# Checks of the core

`wiiu_oracle` is a program for the device's shell. It is never part of the app.

| Suite | What it does |
|---|---|
| `ops` | Runs every guest instruction, alone and six in a row, with random operands |
| `random` | Runs whole random functions: branches, loops, calls, short time slices. `only=flags`: flags that are taken out of `mfcr` after later compares |
| `links` | Runs functions that call each other while they are being replaced, and such that read a flag after a call |
| `atomics` | Three guest cores work on one free list with `lwarx` and `stwcx.`: no entry may be lost or handed out twice |
| `all` | `ops` and `random` |
| `cheats` | Puts every pack in the folder `cheats` into each version of the game it names and takes it out again. A patch that uses `import.` needs a running game and is not applied here |
| `copies` | Copies between surfaces of random size, format and tile mode, compared with the address computation of every pixel, and how long both take. First levels of textures that a game opens for the processor (`GX2AllocateTilingApertureEx`), there and back |
| `textures` | The texture cache under a game that streams: textures are written, copied level by level, moved with all or only the smaller levels, freed, and their memory is used again. Each one that is drawn must be what a plain model of the memory holds. `only=plain` or `mixed` for formats that are not packed. `copy_in_memory=0` brings the old fault back. `only=pictures`: pictures are drawn, cleared and sampled, with the target in whole tiles or in its real size and with or without the sRGB curve, and so are shadows; it also counts the copies in between, and games open pictures for the processor (`GX2AllocateTilingApertureEx`), which must see what was drawn; `aperture_reads_drawn=0` brings the old fault back |
| `targets` | Which draws may stay in the open render pass although they use only some of its targets: every picture must be what it is with a pass of its own for each draw. Also which pictures a draw may be left out of while its shaders compile, and that the barrier before a drawn picture is sampled never stands in an open pass |
| `touch` | A touch on the GamePad goes through the raw values and the calibration of the game: it must come out at the pixel where the finger is, also after the game has set its own calibration |
| `files` | The shapes of the Mii faces that a game brings are kept for all games, and a stand-in or a broken file never takes their place; the Mii of an account has a face; the area of the system libraries can be read |
| `hidden` | Clears and draws that are left out because nobody sees them: made-up frames, repeated as a game does, with pictures of two sizes at one address. What is shown must be what it is with everything drawn |
| `writes` | Writes of the command processor that wait behind a streamout result the GPU still has to deliver: whatever the moment, the CPU sees the memory of a console whose GPU is a little behind, never a mix |
| `saves` | Variables of the system libraries through a quick save: filled, saved, spoilt, loaded into a process whose guest memory lies elsewhere |
| `threads` | Guest threads under the real scheduler: a job queue without a lock between two cores, which must see the job before the number of jobs (`queue`), a lock that games make themselves with `lwarx`/`stwcx.` and open with a barrier of coreinit (`OSMemoryBarrier`, `OSCoherencyBarrier`, `OSEnforceInorderIO`), called or in its place, must not lose a count (`lock`; `nobarrier` shows how often it does without), six threads want one mutex (`mutex`), three pass a turn around with a condition (`condition`), what a game prepares after it has started its render thread is there when `GX2Init` returns (`chipstart`), one that waits in circles has to let an equal one run soon (`waiting`), one that works must not be interrupted by an equal one (`working`, `counting`) |
| `shaderops` | Runs every shader instruction on the device's GPU with awkward and random operands |
| `shaders` | Runs whole random pixel shaders there: `only=float`, `mixed`, `branches` or `indexed` |
| `gpu` | Both of the above |
| `bench` | Times small loops: integer, compare, copies, float, paired singles, calls |

Each program runs once in the interpreter and once in the recompiler, from the same state. Registers, flags and memory
must be equal afterwards. When they are not, the program is cut down to the instructions that matter and printed with its
seed. Instructions that the recompiler leaves to the interpreter are listed at the end of `ops`.

```
bash core/wiiu/oracle/build.sh
adb push P:/ecwiiu-build/oracle/wiiu_oracle /data/local/tmp/
adb shell "cd /data/local/tmp && chmod 755 wiiu_oracle && ./wiiu_oracle all"
```

The shader suites write a program in the console's own microcode, translate it as a game's shader would be, draw it without
a window, and compare the bits of the results with a reference written from the instruction set's description. `seed=` and
`only=` repeat one run; a program that differs is cut down and printed with the translated source.

- `ORACLE_NOOPT=1` leaves out the SPIR-V optimizer: tells our mistakes from the driver's
- `ORACLE_EDIT="from|to;from|to"` changes the translated source before it is compiled, to try a different translation

Known to differ: sums of not-a-number and infinity inside `DOT4`, and on Mali a clamp of a value that the driver has already
folded into a minimum or maximum. The translator goes around one fault of the Adreno driver: `float(condition ? -1 : 0)`
is +1 there. Adreno also turns `x - (x + 0.5)` into `-0.5`, whatever `x` loses to rounding.

Options: `only=<instruction, program kind or speed test>`, `count=<cases>`, `seed=<n>`, `examples=<n>`.
Four more look at places where the recompiler is less exact on purpose or no game depends on it. Without them these
are not compared:

- `nan=exact` the bits of not-a-number results
- `doubles=any` numbers wider than a single as input of single-precision instructions
- `so=any` programs that start with the summary overflow flag set
- `estimates=any` random programs with `fres`, `frsqrte`, `ps_res` and `ps_rsqrte`, which are known to differ

By default the flags and CTR, which the calling convention leaves without a value after a return, are neither compared nor
passed between functions. Run the suites once more with `jit_abi=0`, which treats every register as needed everywhere.

The core's switches are read from `perf/tuning.txt` beside the program, for example `jit_return_pairs=0`.

Known to differ: `fres` and `frsqrte` in `ops`, and every program that uses them. The recompiler gives the exact result, or with
`jit_inline_recip=0` the console's estimate rounded to a single.

A change to the recompiler goes in only when `all` shows no other difference. Compare `bench` before and after on the same
device, more than once: a warm phone is slower.
