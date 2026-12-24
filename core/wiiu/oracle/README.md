# Checks of the core

`wiiu_oracle` is a program for the device's shell. It is never part of the app.

| Suite | What it does |
|---|---|
| `ops` | Runs every guest instruction, alone and six in a row, with random operands |
| `random` | Runs whole random functions: branches, loops, calls, short time slices |
| `links` | Runs functions that call each other while they are being replaced |
| `all` | Both of the above |
| `cheats` | Puts every pack in the folder `cheats` into each version of the game it names and takes it out again. A patch that uses `import.` needs a running game and is not applied here |
| `bench` | Times small loops: integer, compare, copies, float, paired singles, calls |

Each program runs once in the interpreter and once in the recompiler, from the same state. Registers, flags and memory
must be equal afterwards. When they are not, the program is cut down to the instructions that matter and printed with its
seed. Instructions that the recompiler leaves to the interpreter are listed at the end of `ops`.

```
bash core/wiiu/oracle/build.sh
adb push P:/ecwiiu-build/oracle/wiiu_oracle /data/local/tmp/
adb shell "cd /data/local/tmp && chmod 755 wiiu_oracle && ./wiiu_oracle all"
```

Options: `only=<instruction, program kind or speed test>`, `count=<cases>`, `seed=<n>`, `examples=<n>`.
Three more look at places where the recompiler is less exact on purpose or no game depends on it. Without them these
are not compared:

- `nan=exact` the bits of not-a-number results
- `doubles=any` numbers wider than a single as input of single-precision instructions
- `so=any` programs that start with the summary overflow flag set
The core's switches are read from `perf/tuning.txt` beside the program, for example `jit_return_pairs=0`.

Known to differ: `fres` and `frsqrte`, and every program that uses them. The recompiler gives the exact result, or with
`jit_inline_recip=0` the console's estimate rounded to a single.

A change to the recompiler goes in only when `all` shows no other difference. Compare `bench` before and after on the same
device, more than once: a warm phone is slower.
