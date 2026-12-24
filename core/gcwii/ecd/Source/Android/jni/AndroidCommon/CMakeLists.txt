# The sources come from core/gcwii/bridge.
add_library(androidcommon STATIC
  AndroidCommon.h
  IDCache.h
)

target_link_libraries(androidcommon
PRIVATE
  android
  common
  log
  "-Wl,--no-warn-mismatch"
  "-Wl,--whole-archive"
  "-Wl,--no-whole-archive"
)
