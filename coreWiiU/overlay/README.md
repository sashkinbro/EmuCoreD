# Our versions of the core's files

A file here takes the place of `fractal/src/<same path>` when the core is built. `bridge/Runtime.cmake` does it; the
pinned sources stay as they are. Changed copies of upstream files keep the upstream licence (MPL-2.0).

Small changes do not belong here: `bridge/Runtime.cmake` replaces single passages and stops the build when the
passage is no longer there.
