# Narrow platform SDK build using unchanged pinned sources.
# Source lists adapted from Steinberg SMTG_VST3_SDK.cmake (MIT, copyright 2025
# Steinberg Media Technologies GmbH; full notice in licenses/vst3sdk/LICENSE.txt).
# The SDK's top-level project requires xcodebuild even with Unix Makefiles. This
# integration compiles its libraries directly with the pinned Command Line Tools;
# it neither spoofs XCODE_VERSION nor edits the vendored SDK.
set(SDK_ROOT "${MARBLS_VST3_DIR}")

add_library(base STATIC
  "${SDK_ROOT}/base/source/baseiids.cpp"
  "${SDK_ROOT}/base/source/fbuffer.cpp"
  "${SDK_ROOT}/base/source/fdebug.cpp"
  "${SDK_ROOT}/base/source/fdynlib.cpp"
  "${SDK_ROOT}/base/source/fobject.cpp"
  "${SDK_ROOT}/base/source/fstreamer.cpp"
  "${SDK_ROOT}/base/source/fstring.cpp"
  "${SDK_ROOT}/base/source/timer.cpp"
  "${SDK_ROOT}/base/source/updatehandler.cpp"
  "${SDK_ROOT}/base/thread/source/fcondition.cpp"
  "${SDK_ROOT}/base/thread/source/flock.cpp"
)

target_include_directories(base PUBLIC "${SDK_ROOT}")

target_compile_definitions(base PUBLIC $<$<CONFIG:Debug>:DEVELOPMENT=1> $<$<NOT:$<CONFIG:Debug>>:RELEASE=1>)

add_library(pluginterfaces STATIC
  "${SDK_ROOT}/pluginterfaces/base/conststringtable.cpp"
  "${SDK_ROOT}/pluginterfaces/base/coreiids.cpp"
  "${SDK_ROOT}/pluginterfaces/base/funknown.cpp"
  "${SDK_ROOT}/pluginterfaces/base/ustring.cpp"
)

target_include_directories(pluginterfaces PUBLIC "${SDK_ROOT}")

target_compile_definitions(pluginterfaces PUBLIC $<$<CONFIG:Debug>:DEVELOPMENT=1> $<$<NOT:$<CONFIG:Debug>>:RELEASE=1>)

if(WIN32)
  set(sdk_platform win32.cpp)
else()
  set(sdk_platform mac.mm)
endif()
add_library(sdk_common STATIC
  "${SDK_ROOT}/public.sdk/source/common/commoniids.cpp"
  "${SDK_ROOT}/public.sdk/source/common/commonstringconvert.cpp"
  "${SDK_ROOT}/public.sdk/source/common/openurl.cpp"
  "${SDK_ROOT}/public.sdk/source/common/readfile.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstpresetfile.cpp"
  "${SDK_ROOT}/public.sdk/source/common/threadchecker_${sdk_platform}"
  "${SDK_ROOT}/public.sdk/source/common/systemclipboard_${sdk_platform}"
)

target_include_directories(sdk_common PUBLIC "${SDK_ROOT}")

target_compile_definitions(sdk_common PUBLIC $<$<CONFIG:Debug>:DEVELOPMENT=1> $<$<NOT:$<CONFIG:Debug>>:RELEASE=1>)

add_library(sdk STATIC
  "${SDK_ROOT}/public.sdk/source/common/pluginview.cpp"
  "${SDK_ROOT}/public.sdk/source/main/pluginfactory.cpp"
  "${SDK_ROOT}/public.sdk/source/main/moduleinit.cpp"
  "$<$<NOT:$<BOOL:${MINGW}>>:${SDK_ROOT}/public.sdk/source/vst/utility/dataexchange.cpp>"
  "${SDK_ROOT}/public.sdk/source/vst/utility/stringconvert.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/utility/systemtime.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/utility/testing.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/utility/vst2persistence.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstaudioeffect.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstbus.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstcomponent.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstcomponentbase.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vsteditcontroller.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstinitiids.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstnoteexpressiontypes.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstparameters.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstrepresentation.cpp"
)

target_include_directories(sdk PUBLIC "${SDK_ROOT}")

target_compile_definitions(sdk PUBLIC $<$<CONFIG:Debug>:DEVELOPMENT=1> $<$<NOT:$<CONFIG:Debug>>:RELEASE=1>)

add_library(sdk_hosting STATIC
  "${SDK_ROOT}/public.sdk/source/vst/hosting/connectionproxy.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/eventlist.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/hostclasses.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/module.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/parameterchanges.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/processdata.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/utility/stringconvert.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/vstinitiids.cpp"
  "${SDK_ROOT}/public.sdk/source/vst/hosting/module_${sdk_platform}"
)

target_include_directories(sdk_hosting PUBLIC "${SDK_ROOT}")

target_compile_definitions(sdk_hosting PUBLIC $<$<CONFIG:Debug>:DEVELOPMENT=1> $<$<NOT:$<CONFIG:Debug>>:RELEASE=1>)

if(WIN32)
  # Use the SDK's InterlockedExchangeAdd path with the Windows C++20 headers.
  target_compile_definitions(pluginterfaces PRIVATE SMTG_USE_STDATOMIC_H=0)
  target_link_libraries(base PUBLIC ole32 uuid)
  target_link_libraries(sdk_common PUBLIC base pluginterfaces shell32 user32)
else()
  target_compile_definitions(pluginterfaces PRIVATE SMTG_USE_STDATOMIC_H=1)
  target_link_libraries(base PUBLIC "-framework CoreFoundation" "-framework Foundation")
  target_link_libraries(sdk_common PUBLIC base pluginterfaces "-framework AppKit")
  set_source_files_properties("${SDK_ROOT}/public.sdk/source/vst/hosting/module_mac.mm"
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
target_link_libraries(sdk PUBLIC sdk_common)
target_link_libraries(sdk_hosting PUBLIC sdk_common)
if(MINGW)
  target_compile_options(sdk_common PRIVATE -include exception)
endif()
