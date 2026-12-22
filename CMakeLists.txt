cmake_minimum_required(VERSION 3.27.6)
include(cmake/Dependencies.cmake)
if(CMAKE_HOST_APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "Windows")
  set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Qualification architecture")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "26.0" CACHE STRING "Deployment baseline")
endif()
project(MARBLS VERSION 0.2.0 LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJCXX)
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify-pins.py"
  --sources-only COMMAND_ERROR_IS_FATAL ANY)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(WIN32)
  include(cmake/Windows.cmake)
else()
  include(cmake/Apple.cmake)
endif()

include(cmake/Vst3Sdk.cmake)
add_subdirectory(third_party/JUCE EXCLUDE_FROM_ALL)

# Interfaces reserve component boundaries; implementation tasks supply runtime sources.
set(demo_dir "${CMAKE_CURRENT_BINARY_DIR}/preset-demos")
add_custom_command(OUTPUT "${demo_dir}/DemoAudio.cpp"
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/generate-preset-demos.py" "${demo_dir}"
  DEPENDS scripts/generate-preset-demos.py scripts/preset-demos.json
  VERBATIM COMMENT "Synthesizing and verifying MARBLS demo audio")
add_library(marbls_import STATIC src/sample/ImportService.cpp "${demo_dir}/DemoAudio.cpp")
add_library(marbls_analysis STATIC src/sample/WaveformAnalysis.cpp)
target_link_libraries(marbls_analysis PUBLIC marbls_identity)
target_include_directories(marbls_import PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(marbls_import PUBLIC marbls_services marbls_coordinator marbls_identity PRIVATE marbls_decoders marbls_project_paths marbls_analysis marbls_portable marbls_collection)
add_library(marbls_codec INTERFACE)
add_library(marbls_decoders STATIC src/sample/CodecMemory.cpp src/sample/CodecProbe.cpp src/sample/CompressedProbe.cpp src/sample/PcmDecoder.cpp src/sample/FlacDecoder.cpp src/sample/VorbisDecoder.cpp)
target_include_directories(marbls_decoders PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(marbls_decoders PRIVATE MARBLS_TRACK_CODEC_MEMORY=1)
if(MSVC)
  target_compile_options(marbls_decoders PRIVATE "/FI${PROJECT_SOURCE_DIR}/src/sample/CodecMemoryHooks.h" /clang:-fexceptions)
else()
  target_compile_options(marbls_decoders PRIVATE -fexceptions -include "${PROJECT_SOURCE_DIR}/src/sample/CodecMemoryHooks.h")
endif()
set_source_files_properties(
  "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/juce_audio_formats/juce_audio_formats_flac_1.c"
  "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/juce_audio_formats/juce_audio_formats_flac_2.c"
  PROPERTIES COMPILE_DEFINITIONS MARBLS_FLAC_MEMORY=1)

target_include_directories(marbls_decoders PRIVATE
  "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/juce_audio_formats/codecs/ogg/include"
  "${PROJECT_SOURCE_DIR}/third_party/JUCE/modules/juce_audio_formats/codecs/vorbis/include")
target_link_libraries(marbls_decoders PRIVATE marbls_codec marbls_identity)
if(APPLE)
  target_sources(marbls_decoders PRIVATE src/sample/AppleMediaProbe.mm src/sample/AppleDecoder.mm)
  target_link_libraries(marbls_decoders PRIVATE "-framework AVFoundation" "-framework AudioToolbox")
else()
  target_sources(marbls_decoders PRIVATE src/sample/WindowsDecoder.cpp)
  target_compile_definitions(marbls_decoders PRIVATE FLAC__NO_DLL=1)
endif()
set_source_files_properties(src/sample/AppleMediaProbe.mm src/sample/AppleDecoder.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
add_library(marbls_values STATIC src/state/PresetBank.cpp src/plugin/Parameters.cpp src/state/PatchState.cpp src/state/PatternActions.cpp)
add_library(marbls_identity STATIC src/state/MediaIdentity.cpp)
if(WIN32)
  target_link_libraries(marbls_identity PRIVATE bcrypt)
endif()
target_link_libraries(marbls_identity PUBLIC marbls_values)
add_library(marbls_diagnostics STATIC src/plugin/RuntimeDiagnostics.cpp)
target_include_directories(marbls_diagnostics PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_include_directories(marbls_values PUBLIC "${PROJECT_SOURCE_DIR}/src")
add_library(marbls_services STATIC src/plugin/InstanceServices.cpp src/state/SnapshotBroker.cpp)
target_link_libraries(marbls_services PUBLIC marbls_values)
target_link_libraries(marbls_codec INTERFACE juce::juce_audio_formats)
target_compile_definitions(marbls_codec INTERFACE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
  JUCE_USE_MP3AUDIOFORMAT=$<BOOL:${WIN32}> JUCE_USE_WINDOWS_MEDIA_FORMAT=0 JUCE_USE_OGGVORBIS=1
  JUCE_USE_FLAC=1 JUCE_USE_OPUS=0)
add_library(marbls_ui STATIC src/ui/PluginEditor.cpp src/ui/AbletonLibrary.cpp src/ui/PresetMenu.cpp src/ui/WaveformView.cpp
  src/ui/InstrumentStyle.cpp src/ui/ParameterControl.cpp)
if(APPLE)
  target_sources(marbls_ui PRIVATE src/ui/PluginView.mm)
  set_source_files_properties(src/ui/PluginView.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
  target_sources(marbls_ui PRIVATE src/ui/WindowsView.cpp)
  if(MSVC)
    set_source_files_properties(
      "${MARBLS_JUCE_DIR}/modules/juce_graphics/juce_graphics_Harfbuzz.cpp"
      PROPERTIES COMPILE_OPTIONS "/FI${PROJECT_SOURCE_DIR}/src/ui/WindowsHarfbuzzMath.h")
  endif()
endif()
target_include_directories(marbls_ui PUBLIC "${PROJECT_SOURCE_DIR}/src" "${MARBLS_JUCE_DIR}/modules")
target_link_libraries(marbls_ui PRIVATE juce::juce_gui_basics PUBLIC marbls_import marbls_vst3)
target_compile_definitions(marbls_ui PUBLIC JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_compile_definitions(marbls_ui PUBLIC $<$<CONFIG:Debug>:DEBUG=1>)
add_library(marbls_vst3 INTERFACE)
target_link_libraries(marbls_vst3 INTERFACE sdk)

set(MARBLES_SOURCES resources.cc random/t_generator.cc random/x_y_generator.cc
  random/output_channel.cc random/quantizer.cc random/lag_processor.cc ramp/ramp_extractor.cc)
set(production_sources "${MARBLS_PRODUCTION_DIR}/src/MarblesEngine.cpp"
  "${MARBLS_PRODUCTION_DIR}/third_party/stmlib/dsp/units.cc")
set(pristine_sources "${MARBLS_REFERENCE_DIR}/stmlib/dsp/units.cc")
foreach(source IN LISTS MARBLES_SOURCES)
  list(APPEND production_sources "${MARBLS_PRODUCTION_DIR}/third_party/marbles/${source}")
  list(APPEND pristine_sources "${MARBLS_REFERENCE_DIR}/marbles/${source}")
endforeach()
add_library(marbls_production_reference STATIC ${production_sources})
target_include_directories(marbls_production_reference PUBLIC
  "${MARBLS_PRODUCTION_DIR}/src" "${MARBLS_PRODUCTION_DIR}/third_party")
target_compile_definitions(marbls_production_reference PUBLIC TEST=1)
set(candidate_sources ${production_sources})
list(REMOVE_ITEM candidate_sources "${MARBLS_PRODUCTION_DIR}/src/MarblesEngine.cpp")
list(APPEND candidate_sources "${PROJECT_SOURCE_DIR}/src/control/MarblesEngine.cpp")
add_library(marbls_core STATIC ${candidate_sources})
target_include_directories(marbls_core PUBLIC "${PROJECT_SOURCE_DIR}/src"
  "${MARBLS_PRODUCTION_DIR}/third_party")
# Isolate candidate symbols from the unchanged production oracle. The cobbles
# token maps only the inherited EngineAccess friend declarations to their owner.
target_compile_definitions(marbls_core PUBLIC TEST=1
  marbles=marbls_marbles stmlib=marbls_stmlib cobbles=marbls::control)
add_library(marbls_state STATIC src/state/StateCodec.cpp)
target_link_libraries(marbls_state PUBLIC marbls_values marbls_core)
add_library(marbls_coordinator STATIC src/state/StateCoordinator.cpp)
target_link_libraries(marbls_coordinator PUBLIC marbls_state marbls_services)
if(WIN32)
  set_source_files_properties(src/state/ProjectCollector.mm PROPERTIES LANGUAGE CXX)
endif()
add_library(marbls_collection STATIC src/state/ProjectCollector.mm)
add_library(marbls_project_paths STATIC src/state/ProjectDirectory.cpp)
if(WIN32)
  target_sources(marbls_project_paths PRIVATE src/platform/WindowsFiles.cpp)
endif()
target_include_directories(marbls_project_paths PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(marbls_collection PUBLIC marbls_coordinator marbls_identity PRIVATE marbls_decoders marbls_project_paths)
add_library(marbls_portable STATIC src/state/PortablePreset.cpp)
target_link_libraries(marbls_portable PUBLIC marbls_coordinator marbls_identity PRIVATE marbls_project_paths marbls_analysis marbls_clock)
add_library(marbls_clock STATIC src/control/ClockBridge.cpp)
target_link_libraries(marbls_clock PUBLIC marbls_core marbls_values)
add_library(marbls_pristine_reference STATIC ${pristine_sources})
target_include_directories(marbls_pristine_reference PUBLIC "${MARBLS_REFERENCE_DIR}")
target_compile_definitions(marbls_pristine_reference PUBLIC TEST=1
  marbles=marbls_pristine_marbles stmlib=marbls_pristine_stmlib)

# Attribution-only hybrid: unchanged pristine sources except the production
# LagProcessor endpoint fix. Kept separate from both acceptance oracles.
set(endpoint_sources ${pristine_sources})
list(REMOVE_ITEM endpoint_sources "${MARBLS_REFERENCE_DIR}/marbles/random/lag_processor.cc")
list(APPEND endpoint_sources "${MARBLS_PRODUCTION_DIR}/third_party/marbles/random/lag_processor.cc")
add_library(marbls_endpoint_diagnostic STATIC ${endpoint_sources})
target_include_directories(marbls_endpoint_diagnostic PUBLIC "${MARBLS_REFERENCE_DIR}")
target_compile_definitions(marbls_endpoint_diagnostic PUBLIC TEST=1
  marbles=marbls_endpoint_marbles stmlib=marbls_endpoint_stmlib)

enable_testing()


if(WIN32)
  # Generate only on the pinned Mac. Different libm implementations can
  # round sin() differently. Check the committed bytes before using them.
  file(READ "docs/dsp-manifest.json" manifest)
  foreach(pair IN ITEMS "header_sha256;src/dsp/SincTable.h"
      "generator_sha256;scripts/generate-sinc-table.py" "test_contract_sha256;tests/render/sinc-contract.json")
    list(GET pair 0 key)
    list(GET pair 1 path)
    string(JSON expected GET "${manifest}" "${key}")
    file(SHA256 "${PROJECT_SOURCE_DIR}/${path}" actual)
    if(NOT actual STREQUAL expected)
      message(FATAL_ERROR "Unexpected sinc input: ${path}")
    endif()
  endforeach()
else()
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/generate-sinc-table.py" --check
    COMMAND_ERROR_IS_FATAL ANY)
endif()
add_library(marbls_dsp STATIC src/dsp/SincReader.cpp src/dsp/VoicePool.cpp src/dsp/OutputStage.cpp src/control/LaneMapping.cpp)
target_include_directories(marbls_dsp PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(marbls_dsp PUBLIC marbls_values)

add_library(marbls_plugin STATIC src/plugin/PluginSession.cpp src/plugin/SessionMessage.cpp src/plugin/AutomationTimeline.cpp src/plugin/MidiInput.cpp src/plugin/Vst3Processor.cpp src/plugin/Vst3Controller.cpp src/plugin/PluginFactory.cpp)
if(APPLE)
  target_sources(marbls_plugin PRIVATE src/plugin/LiveProject.mm)
  set_source_files_properties(src/plugin/LiveProject.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
target_include_directories(marbls_plugin PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(marbls_plugin PUBLIC marbls_vst3 marbls_import marbls_dsp marbls_clock marbls_ui marbls_diagnostics)

# Local candidate only. Building never copies into a user's plugin directory.
add_library(MARBLS MODULE src/plugin/PluginFactory.cpp)
target_link_libraries(MARBLS PRIVATE marbls_plugin)
if(WIN32)
  marbls_windows_bundle(MARBLS)
  include(cmake/WindowsValidator.cmake)
else()
  target_sources(MARBLS PRIVATE "${SDK_ROOT}/public.sdk/source/main/macmain.cpp")
  # Keep weak JUCE singletons (including TimerThread) local to this bundle.
  # A JUCE host may have a different ABI for the same C++ symbols.
  target_link_options(MARBLS PRIVATE
    "LINKER:-exported_symbol,_bundleEntry"
    "LINKER:-exported_symbol,_bundleExit"
    "LINKER:-exported_symbol,_GetPluginFactory")
  set_target_properties(MARBLS PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION vst3
    PREFIX "" SUFFIX "" MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/cmake/PluginInfo.plist.in")
  # Finder needs the eight-byte package marker even when Info.plist declares BNDL.
  set(marbls_pkginfo "${CMAKE_CURRENT_BINARY_DIR}/PkgInfo")
  file(GENERATE OUTPUT "${marbls_pkginfo}" CONTENT "BNDL????")
  set_source_files_properties("${marbls_pkginfo}" PROPERTIES MACOSX_PACKAGE_LOCATION ".")
  target_sources(MARBLS PRIVATE "${marbls_pkginfo}")
  add_custom_command(TARGET MARBLS POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:MARBLS>"
    VERBATIM COMMENT "Ad-hoc signing the local test bundle")
endif()
add_subdirectory(tests)
include(cmake/StatePathProbe.cmake)
