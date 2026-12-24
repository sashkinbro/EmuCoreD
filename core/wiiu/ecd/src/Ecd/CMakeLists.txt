add_library(EcdComponents
  ExpressionParser/ExpressionParser.cpp
  ExpressionParser/ExpressionParser.h
  FileCache/FileCache.cpp
  FileCache/FileCache.h
  Logging/EcdDebugLogging.h
  Logging/EcdLogging.cpp
  Logging/EcdLogging.h
  napi/napi_act.cpp
  napi/napi_ec.cpp
  napi/napi.cpp
  napi/napi.h
  napi/napi_helper.cpp
  napi/napi_helper.h
  napi/napi_idbe.cpp
  napi/napi_version.cpp
  ncrypto/ncrypto.cpp
  ncrypto/ncrypto.h
  nex/nex.cpp
  nex/nexFriends.cpp
  nex/nexFriends.h
  nex/nex.h
  nex/nexThread.cpp
  nex/nexThread.h
  nex/nexTypes.h
  nex/prudp.cpp
  nex/prudp.h
  PPCAssembler/ppcAssembler.cpp
  PPCAssembler/ppcAssembler.h
  Tools/DownloadManager/DownloadManager.cpp
  Tools/DownloadManager/DownloadManager.h
)

ecd_use_precompiled_header(EcdComponents)

target_include_directories(EcdComponents PUBLIC "../")

target_link_libraries(EcdComponents PRIVATE
	EcdCommon
  EcdGui
)

# PUBLIC because fmt/format.h is included in ExpressionParser/ExpressionParser.h
target_link_libraries(EcdComponents PUBLIC fmt::fmt)
