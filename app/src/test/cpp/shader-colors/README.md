# GPU color regression probes

This isolated Android executable uses the pinned production librashader binary and an identity preset. It does not launch the application or write game data.

- `vk-test.cpp` creates a BGRA source image and proves the old RGBA declaration swaps red/blue. The actual BGRA declaration must preserve RGB. The mutable-format flag is only for reproducing the old invalid interpretation in the test.
- Readbacks and queue waits exist only in this test executable, never in the app rendering fix.

Build with the Android NDK C++17 compiler, the generated librashader include directory and `liblibrashader_capi.so`. Vulkan requires `LIBRA_RUNTIME_VULKAN`, `-lvulkan -llog`. Use shared libc++ to match librashader. Place the executable, preset, shader, libc++_shared.so and librashader library in an isolated test directory, then run with `LD_LIBRARY_PATH=.` and `identity.slangp` as the argument.

Observed on 2026-09-20 before the request to stop device testing:

```
Vulkan old RGBA: (51,102,204)
Vulkan actual BGRA: (204,102,51)
```

These prove color transport for an identity shader, not correctness of every third-party preset or frame-rate benchmarks.
