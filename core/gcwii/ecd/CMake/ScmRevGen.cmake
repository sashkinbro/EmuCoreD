cmake_minimum_required(VERSION 3.13)

# The revision is part of save states and shader caches. Change it only when the state format changes.
set(ECD_WC_REVISION "413bd3dad0c594edfba8c06d38d3836d4536f0ff")
set(ECD_WC_DESCRIBE "413bd3dad0")
set(ECD_WC_BRANCH "HEAD")
set(ECD_WC_COMMITS_AHEAD_MASTER 46521)

string(TIMESTAMP ECD_WC_BUILD_DATE "%Y-%m-%d" UTC)

# version number
set(ECD_VERSION_MAJOR "2609")
set(ECD_VERSION_MINOR "0")
set(ECD_VERSION_PATCH ${ECD_WC_REVISION})

# If ECD is not built from a Git repository, default the version info to
# reasonable values.
if(NOT ECD_WC_REVISION)
  set(ECD_WC_DESCRIBE "${ECD_VERSION_MAJOR}.${ECD_VERSION_MINOR}")
  set(ECD_WC_REVISION "${ECD_WC_DESCRIBE} (no further info)")
  set(ECD_WC_BRANCH "master")
  set(ECD_WC_COMMITS_AHEAD_MASTER 0)
endif()

# If this is a tag (i.e. a release), then set the current patch version and
# the number of commits ahead to zero.
if(ECD_WC_TAG)
  set(ECD_VERSION_PATCH "0")
  set(ECD_WC_COMMITS_AHEAD_MASTER 0)
endif()

function(configure_source_file path)
  configure_file(
    "${PROJECT_SOURCE_DIR}/${path}.in"
    "${PROJECT_BINARY_DIR}/${path}.tmp"
  )

  execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_BINARY_DIR}/${path}.tmp" "${PROJECT_BINARY_DIR}/${path}")

  file(REMOVE "${PROJECT_BINARY_DIR}/${path}.tmp")
endfunction()

configure_source_file("Source/Core/Common/scmrev.h")

