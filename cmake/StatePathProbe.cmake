# Temporary diagnostic instrument. Never included in a product or default build.
add_library(StatePathProbe MODULE EXCLUDE_FROM_ALL tests/support/StatePathProbe.cpp)
target_link_libraries(StatePathProbe PRIVATE sdk)
target_compile_definitions(StatePathProbe PRIVATE PROBE_LOG="${CMAKE_BINARY_DIR}/state-path.log")
if(APPLE)
  target_sources(StatePathProbe PRIVATE "${SDK_ROOT}/public.sdk/source/main/macmain.cpp")
  set_target_properties(StatePathProbe PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION vst3
    PREFIX "" SUFFIX "" MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/tests/support/ProbeInfo.plist.in")
  add_custom_command(TARGET StatePathProbe POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:StatePathProbe>" VERBATIM)
else()
  marbls_windows_bundle(StatePathProbe)
endif()
