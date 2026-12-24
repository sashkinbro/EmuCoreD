add_library(EcdCommon 
  betype.h
  CafeStaticVar.cpp
  CafeStaticVar.h
  cpu_features.cpp
  cpu_features.h
  enumFlags.h
  ExceptionHandler/ExceptionHandler.cpp
  ExceptionHandler/ExceptionHandler.h
  FileStream.h
  MemPtr.h
  platform.h
  precompiled.cpp
  precompiled.h
  socket.h
  StackAllocator.h
  SysAllocator.cpp
  SysAllocator.h
  CafeString.h
  version.h
)

target_sources(EcdCommon PRIVATE
  unix/date.h
  unix/fast_float.h
  unix/platform.cpp
  unix/platform.h
  unix/FileStream_unix.cpp
  unix/FileStream_unix.h
  ExceptionHandler/ExceptionHandler_posix.cpp
  android/FileStream_android.cpp
  android/FileStream_android.h
  android/FdStream.h
  android/FileStream_saf.cpp
  android/FileStream_saf.h
  android/FilesystemAndroid.cpp
  android/FilesystemAndroid.h
)

# EcdCommon always builts the precompiled header
target_precompile_headers(EcdCommon PRIVATE precompiled.h)
target_include_directories(EcdCommon PUBLIC "../" "../../../") # the second one holds bridge/

target_link_libraries(EcdCommon PRIVATE
	glm::glm
)

target_link_libraries(EcdCommon PRIVATE Boost::iostreams log)

# PUBLIC because:
# - boost/nowide/convert.hpp is included in precompiled.h
# - boost/predef/os.h is included in platform.h
# - fmt/core.h is included in precompiled.h
target_link_libraries(EcdCommon PUBLIC
	Threads::Threads # necessary because some targets may need -pthreads
	Boost::nowide
	Boost::headers
	fmt::fmt
)
