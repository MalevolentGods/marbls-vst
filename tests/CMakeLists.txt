function(marbls_test name source labels)
  add_executable(${name} ${source})
  target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support")
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES LABELS "${labels}" TIMEOUT 60)
endfunction()
add_test(NAME windows_release_tooling
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/support/WindowsReleaseTests.py")
add_test(NAME live_render_comparison
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/support/LiveRenderComparisonTests.py")
marbls_test(platform_replay_tests render/PlatformReplayTests.cpp "render;clock")
target_link_libraries(platform_replay_tests PRIVATE marbls_clock marbls_state marbls_dsp)
set_tests_properties(platform_replay_tests PROPERTIES TIMEOUT 180)
marbls_test(platform_state_tests unit/PlatformStateTests.cpp "unit;state")
target_link_libraries(platform_state_tests PRIVATE marbls_state)
marbls_test(platform_transfer_tests integration/PlatformTransferTests.cpp "integration;state")
target_link_libraries(platform_transfer_tests PRIVATE marbls_import marbls_dsp)
if(APPLE)
  add_test(NAME collected_m4a_transfer COMMAND platform_transfer_tests
    "${PROJECT_SOURCE_DIR}/tests/fixtures/regression/M4A-alac-48000-2ch-24bit.m4a")
  add_test(NAME collected_mp3_transfer COMMAND platform_transfer_tests
    "${PROJECT_SOURCE_DIR}/tests/fixtures/generated/MP3-libmp3lame-48000-2ch-16bit-cbr.mp3")
endif()
if(WIN32)
  include(Windows.cmake)
  return()
endif()
marbls_test(harness_self_tests support/HarnessSelfTests.cpp "infrastructure;concurrency")
add_test(NAME harness_negative_control COMMAND harness_self_tests --negative-control)
set_tests_properties(harness_negative_control PROPERTIES WILL_FAIL TRUE LABELS infrastructure)
add_test(NAME tooling_negative_controls
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/ToolingTests.py")
set_tests_properties(tooling_negative_controls PROPERTIES LABELS infrastructure TIMEOUT 60)
add_test(NAME package_source_tooling
  COMMAND "${CMAKE_COMMAND}" -E env --unset=MARBLS_EVIDENCE
    "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/PackageSourceTests.py" PackageSourceTests)
add_test(NAME native_import_batch_tooling
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/NativeImportBatchTests.py"
    "$<TARGET_FILE:import_payload_fixture>" "$<TARGET_FILE:inspect_import_state>")
set_tests_properties(native_import_batch_tooling PROPERTIES LABELS "infrastructure;import" TIMEOUT 60)

add_library(marbls_vst3_harness STATIC support/Vst3Harness.cpp)
add_library(marbls_realtime_guards SHARED support/RealtimeGuards.cpp)
target_include_directories(marbls_realtime_guards PUBLIC support)
target_link_libraries(marbls_realtime_guards PUBLIC marbls_diagnostics)
if(MARBLS_SANITIZER STREQUAL "none")
  target_compile_definitions(marbls_realtime_guards PUBLIC MARBLS_SYSTEM_INTERPOSITION=1)
else()
  # Sanitizers own the Darwin interposer layer. Do not combine competing hooks.
  target_compile_definitions(marbls_realtime_guards PUBLIC MARBLS_SYSTEM_INTERPOSITION=0)
endif()
target_include_directories(marbls_vst3_harness PUBLIC support)
target_link_libraries(marbls_vst3_harness PUBLIC marbls_vst3 sdk_hosting marbls_realtime_guards)
marbls_test(vst3_harness_self_tests support/Vst3HarnessSelfTests.cpp "infrastructure;vst3")
target_link_libraries(vst3_harness_self_tests PRIVATE marbls_vst3_harness)
marbls_test(codec_compile_probe support/CodecCompileProbe.cpp "infrastructure")
target_link_libraries(codec_compile_probe PRIVATE marbls_codec)
marbls_test(ui_compile_probe support/UiCompileProbe.mm "infrastructure")
target_link_libraries(ui_compile_probe PRIVATE marbls_ui)
# Behavioral reference/import/recovery/render/realtime suites are added by their
# test tasks. Do not label linkage checks as acceptance evidence for those suites.
add_library(production_reference_api STATIC reference/ProductionReference.cpp)
target_link_libraries(production_reference_api PRIVATE marbls_production_reference)
add_library(pristine_reference_api STATIC reference/PristineReference.cpp)
target_link_libraries(pristine_reference_api PRIVATE marbls_pristine_reference)
target_include_directories(pristine_reference_api PRIVATE "${MARBLS_PRODUCTION_DIR}/src")
add_library(endpoint_reference_api STATIC reference/PristineReference.cpp)
target_link_libraries(endpoint_reference_api PRIVATE marbls_endpoint_diagnostic)
target_compile_definitions(endpoint_reference_api PRIVATE MARBLS_REFERENCE_FUNCTION=endpointDiagnostic)
target_include_directories(endpoint_reference_api PRIVATE "${MARBLS_PRODUCTION_DIR}/src")
add_library(candidate_reference_api STATIC reference/CandidateReference.cpp)
target_link_libraries(candidate_reference_api PRIVATE marbls_core)
marbls_test(cobbles_production_tests reference/CobblesProductionTests.cpp "reference")
target_link_libraries(cobbles_production_tests PRIVATE production_reference_api candidate_reference_api)
add_test(NAME candidate_reference_parity COMMAND cobbles_production_tests candidate)
set_tests_properties(candidate_reference_parity PROPERTIES LABELS reference TIMEOUT 120)
add_test(NAME reference_negative_control COMMAND cobbles_production_tests negative-control)
set_tests_properties(reference_negative_control PROPERTIES WILL_FAIL TRUE LABELS reference)
marbls_test(pristine_upstream_tests reference/PristineUpstreamTests.cpp "reference")
target_link_libraries(pristine_upstream_tests PRIVATE production_reference_api pristine_reference_api endpoint_reference_api)
add_test(NAME upstream_endpoint_attribution COMMAND pristine_upstream_tests diagnostic)
set_tests_properties(upstream_endpoint_attribution PROPERTIES LABELS reference TIMEOUT 120)
set_tests_properties(cobbles_production_tests pristine_upstream_tests PROPERTIES TIMEOUT 120)
marbls_test(parameter_contract_tests unit/ParameterContractTests.cpp "unit")
target_link_libraries(parameter_contract_tests PRIVATE marbls_values)
marbls_test(patch_value_tests unit/PatchValueTests.cpp "unit")
target_link_libraries(patch_value_tests PRIVATE marbls_values)
marbls_test(ownership_budget_tests unit/OwnershipBudgetTests.cpp "unit;ownership")
target_link_libraries(ownership_budget_tests PRIVATE marbls_services)
marbls_test(instance_service_concurrency_tests integration/InstanceServiceConcurrencyTests.cpp "concurrency;ownership")
target_link_libraries(instance_service_concurrency_tests PRIVATE marbls_services)
marbls_test(state_codec_tests unit/StateCodecTests.cpp "unit;state")
target_link_libraries(state_codec_tests PRIVATE marbls_state)
marbls_test(engine_archive_tests unit/EngineArchiveTests.cpp "unit;state")
target_link_libraries(engine_archive_tests PRIVATE marbls_core)
marbls_test(state_coordinator_tests unit/StateCoordinatorTests.cpp "unit;coherence")
target_link_libraries(state_coordinator_tests PRIVATE marbls_coordinator marbls_clock)
marbls_test(snapshot_concurrency_tests integration/SnapshotConcurrencyTests.cpp "concurrency;coherence")
target_link_libraries(snapshot_concurrency_tests PRIVATE marbls_coordinator marbls_clock)
marbls_test(realtime_guard_tests support/RealtimeGuardTests.cpp "infrastructure;realtime")
target_link_libraries(realtime_guard_tests PRIVATE marbls_vst3_harness)
marbls_test(timing_probe_tests support/TimingProbeTests.cpp "infrastructure;realtime")
target_link_libraries(timing_probe_tests PRIVATE marbls_diagnostics)
add_executable(timing_overhead support/TimingOverhead.cpp)
target_link_libraries(timing_overhead PRIVATE marbls_vst3_harness)
target_compile_definitions(timing_overhead PRIVATE
  MARBLS_MEASUREMENT_BUILD="${CMAKE_BUILD_TYPE}" MARBLS_MEASUREMENT_SANITIZER="${MARBLS_SANITIZER}")
add_library(production_scheduler_api STATIC reference/SequencerReference.cpp "${MARBLS_PRODUCTION_DIR}/src/Sequencer.cpp")
target_link_libraries(production_scheduler_api PRIVATE marbls_production_reference)
marbls_test(clock_bridge_tests unit/ClockBridgeTests.cpp "unit;reference;clock")
target_link_libraries(clock_bridge_tests PRIVATE marbls_clock production_reference_api production_scheduler_api marbls_realtime_guards)
marbls_test(host_clock_partition_tests render/HostClockPartitionTests.cpp "render;clock;realtime")
target_link_libraries(host_clock_partition_tests PRIVATE marbls_clock production_reference_api marbls_realtime_guards)
set_tests_properties(clock_bridge_tests host_clock_partition_tests PROPERTIES TIMEOUT 120)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/tests/fixtures/manifest.json")
option(MARBLS_LOCAL_MUSIC "Include authorized private recording in PCM tests" OFF)
set(music_args)
if(MARBLS_LOCAL_MUSIC)
  set(music_args --local-music)
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/generate-fixture-index.py"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/FixtureIndex.inc" ${music_args} COMMAND_ERROR_IS_FATAL ANY)
function(marbls_import_test name source)
  marbls_test(${name} ${source} "import")
  target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_compile_definitions(${name} PRIVATE MARBLS_FIXTURE_ROOT="${PROJECT_SOURCE_DIR}/tests/fixtures")
  target_link_libraries(${name} PRIVATE marbls_decoders)
  set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()
marbls_import_test(pcm_import_tests integration/PcmImportTests.cpp)
target_compile_definitions(pcm_import_tests PRIVATE MARBLS_LOCAL_MUSIC=$<BOOL:${MARBLS_LOCAL_MUSIC}>)
marbls_import_test(flac_import_tests integration/FlacImportTests.cpp)
marbls_test(media_identity_tests unit/MediaIdentityTests.cpp "unit;import")
target_link_libraries(media_identity_tests PRIVATE marbls_identity marbls_realtime_guards)
marbls_import_test(vorbis_import_tests integration/VorbisImportTests.cpp)
marbls_import_test(apple_import_tests integration/AppleImportTests.cpp)

marbls_import_test(import_service_tests integration/ImportServiceTests.cpp)
target_link_libraries(import_service_tests PRIVATE marbls_import)
marbls_import_test(import_resource_tests integration/ImportResourceTests.cpp)
target_link_libraries(import_resource_tests PRIVATE marbls_import)
set_tests_properties(import_resource_tests PROPERTIES TIMEOUT 300 LABELS "import;resource")

marbls_import_test(codec_memory_tests integration/CodecMemoryTests.cpp)

marbls_test(sinc_reader_tests render/SincReaderTests.cpp "render;dsp;realtime")
target_link_libraries(sinc_reader_tests PRIVATE marbls_dsp marbls_realtime_guards)
set_tests_properties(sinc_reader_tests PROPERTIES TIMEOUT 300)

add_test(NAME sinc_table_reproducibility COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/generate-sinc-table.py" --check)
set_tests_properties(sinc_table_reproducibility PROPERTIES LABELS "infrastructure;dsp" TIMEOUT 30)

marbls_test(voice_pool_tests unit/VoicePoolTests.cpp "unit;dsp;realtime")
target_link_libraries(voice_pool_tests PRIVATE marbls_dsp marbls_core marbls_realtime_guards)
marbls_test(output_stage_tests unit/OutputStageTests.cpp "unit;dsp;realtime")
target_link_libraries(output_stage_tests PRIVATE marbls_dsp marbls_realtime_guards)
marbls_test(default_playback_tests render/DefaultPlaybackTests.cpp "render;dsp;realtime")
target_link_libraries(default_playback_tests PRIVATE marbls_dsp marbls_clock marbls_realtime_guards)
set_tests_properties(default_playback_tests PROPERTIES TIMEOUT 120)

marbls_test(vst3_basic_output_tests integration/Vst3BasicOutputTests.cpp "vst3;integration;realtime")
target_sources(vst3_basic_output_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_basic_output_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(vst3_basic_output_tests PROPERTIES TIMEOUT 180)

marbls_test(import_editor_tests integration/ImportEditorTests.cpp "vst3;ui;integration")
add_executable(import_payload_fixture support/ImportPayloadFixture.cpp)
target_link_libraries(import_payload_fixture PRIVATE marbls_plugin marbls_vst3_harness)
add_test(NAME plugin_installation
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/InstallPluginTests.py"
    "$<TARGET_BUNDLE_DIR:MARBLS>")
set_tests_properties(plugin_installation PROPERTIES LABELS "infrastructure;vst3;filesystem")
add_test(NAME plugin_distribution
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/PluginDistributionTests.py"
    "$<TARGET_FILE:MARBLS>")
set_tests_properties(plugin_distribution PROPERTIES LABELS "infrastructure;vst3;ui")
target_sources(import_editor_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(import_editor_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(import_editor_tests PROPERTIES TIMEOUT 180)
marbls_test(cocoa_view_tests integration/CocoaViewTests.mm "vst3;ui;cocoa")
set_source_files_properties(integration/CocoaViewTests.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(cocoa_view_tests PRIVATE marbls_plugin marbls_vst3_harness)

# Manually invoked Release measurement; sanitizer/CTest runtime is not timing evidence.
add_executable(import_qualification qualification/ImportQualification.cpp)
target_link_libraries(import_qualification PRIVATE marbls_plugin)
add_executable(inspect_import_state qualification/InspectImportState.cpp)
target_link_libraries(inspect_import_state PRIVATE marbls_state)
add_executable(render_batch_state qualification/RenderBatchState.cpp)
target_link_libraries(render_batch_state PRIVATE marbls_state)
add_test(NAME timing_report_verifier
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/TimingReportVerifierTests.py")
set_tests_properties(timing_report_verifier PROPERTIES LABELS "infrastructure;realtime")

add_test(NAME native_render_batch_tooling
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/NativeRenderBatchTests.py"
    "$<TARGET_FILE:render_batch_state>")
set_tests_properties(native_render_batch_tooling PROPERTIES LABELS "infrastructure;render" TIMEOUT 120)
add_executable(collection_batch_state qualification/CollectionBatchState.cpp)
target_link_libraries(collection_batch_state PRIVATE marbls_state)
add_test(NAME native_collection_batch_tooling
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/NativeCollectionBatchTests.py"
    "$<TARGET_FILE:collection_batch_state>" "$<TARGET_FILE:render_batch_state>")
set_tests_properties(native_collection_batch_tooling PROPERTIES LABELS "infrastructure;recovery" TIMEOUT 120)

add_test(NAME bundle_exports_tests COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/support/BundleExportsTests.py" "$<TARGET_FILE:MARBLS>")
set_tests_properties(bundle_exports_tests PROPERTIES LABELS "vst3;bundle")

add_executable(bundle_smoke_tests integration/BundleSmokeTests.mm)
set_source_files_properties(integration/BundleSmokeTests.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_include_directories(bundle_smoke_tests PRIVATE support "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(bundle_smoke_tests PRIVATE marbls_vst3_harness)
add_dependencies(bundle_smoke_tests MARBLS)
add_test(NAME bundle_smoke_tests COMMAND bundle_smoke_tests "$<TARGET_BUNDLE_DIR:MARBLS>")
set_tests_properties(bundle_smoke_tests PROPERTIES LABELS "vst3;bundle;cocoa" TIMEOUT 60)

add_executable(bundle_transport_probe qualification/BundleTransportProbe.mm
  "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
set_source_files_properties(qualification/BundleTransportProbe.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_include_directories(bundle_transport_probe PRIVATE support "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(bundle_transport_probe PRIVATE marbls_vst3_harness)
add_test(NAME bundle_transport_probe_tooling
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/BundleTransportProbeTests.py"
    "$<TARGET_FILE:bundle_transport_probe>" "$<TARGET_BUNDLE_DIR:MARBLS>")
set_tests_properties(bundle_transport_probe_tooling PROPERTIES LABELS "infrastructure;vst3;render" TIMEOUT 60)

marbls_test(region_slice_tests unit/RegionSliceTests.cpp "unit;geometry;vst3")
target_sources(region_slice_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(region_slice_tests PRIVATE marbls_plugin marbls_vst3_harness)
add_test(NAME region_geometry_tests COMMAND region_slice_tests geometry)
set_tests_properties(region_geometry_tests PROPERTIES LABELS "unit;geometry" TIMEOUT 60)

marbls_test(lane_mapping_tests unit/LaneMappingTests.cpp "unit;mapping;realtime")
target_link_libraries(lane_mapping_tests PRIVATE marbls_dsp marbls_state marbls_realtime_guards)

marbls_test(smoothing_tests render/SmoothingTests.cpp "render;smoothing;realtime")
target_link_libraries(smoothing_tests PRIVATE marbls_dsp marbls_realtime_guards)
marbls_test(edited_playback_tests render/EditedPlaybackTests.cpp "render;dsp;vst3")
target_sources(edited_playback_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(edited_playback_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(edited_playback_tests PROPERTIES TIMEOUT 300)
add_test(NAME edited_pipeline_tests COMMAND edited_playback_tests qualify)
set_tests_properties(edited_pipeline_tests PROPERTIES LABELS "render;mapping;realtime" TIMEOUT 600)

marbls_test(exploration_editor_tests integration/ExplorationEditorTests.cpp "vst3;ui;exploration")
target_sources(exploration_editor_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(exploration_editor_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(exploration_editor_tests PROPERTIES TIMEOUT 180)

marbls_test(pattern_capture_tests unit/PatternCaptureTests.cpp "vst3;state;capture")
target_sources(pattern_capture_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(pattern_capture_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(pattern_capture_tests PROPERTIES TIMEOUT 180)

marbls_test(pattern_seed_tests unit/PatternSeedTests.cpp "vst3;state;capture")
target_sources(pattern_seed_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(pattern_seed_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(pattern_seed_tests PROPERTIES TIMEOUT 180)
marbls_test(memory_mode_tests reference/MemoryModeTests.cpp "reference;capture")
target_link_libraries(memory_mode_tests PRIVATE production_reference_api candidate_reference_api)
set_tests_properties(memory_mode_tests PROPERTIES TIMEOUT 180)

marbls_test(pattern_save_ordering_tests integration/PatternSaveOrderingTests.cpp "vst3;state;capture;coherence")
target_sources(pattern_save_ordering_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(pattern_save_ordering_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(pattern_save_ordering_tests PROPERTIES TIMEOUT 180)

marbls_test(captured_pattern_replay_tests render/CapturedPatternReplayTests.cpp "vst3;render;capture;realtime")
target_sources(captured_pattern_replay_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(captured_pattern_replay_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(captured_pattern_replay_tests PROPERTIES TIMEOUT 600)
# Full 60-timeline qualification is explicitly invoked in T060; ordinary CTest
# keeps a focused one-second partition/transport regression.

marbls_test(pattern_editor_tests integration/PatternEditorTests.cpp "vst3;ui;capture")
target_sources(pattern_editor_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(pattern_editor_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(pattern_editor_tests PROPERTIES TIMEOUT 180)

marbls_test(host_state_readiness_tests integration/HostStateReadinessTests.cpp "vst3;state;restore;readiness")
target_sources(host_state_readiness_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(host_state_readiness_tests PRIVATE marbls_plugin marbls_vst3_harness marbls_portable)
set_tests_properties(host_state_readiness_tests PROPERTIES TIMEOUT 180)

marbls_test(media_recovery_tests integration/MediaRecoveryTests.cpp "vst3;state;recovery")
target_sources(media_recovery_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(media_recovery_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(media_recovery_tests PROPERTIES TIMEOUT 180)

marbls_test(project_collector_tests integration/ProjectCollectorTests.cpp "state;recovery;filesystem")
target_link_libraries(project_collector_tests PRIVATE marbls_collection marbls_import)
set_tests_properties(project_collector_tests PROPERTIES TIMEOUT 180)

marbls_test(portable_preset_tests integration/PortablePresetTests.cpp "state;recovery;filesystem")
target_link_libraries(portable_preset_tests PRIVATE marbls_portable)
set_tests_properties(portable_preset_tests PROPERTIES TIMEOUT 180)

marbls_test(recovery_editor_tests integration/RecoveryEditorTests.cpp "vst3;ui;recovery")
set_source_files_properties(integration/LiveProjectTests.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_sources(recovery_editor_tests PRIVATE integration/LiveProjectTests.mm "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(recovery_editor_tests PRIVATE marbls_plugin marbls_vst3_harness marbls_portable marbls_collection)
set_tests_properties(recovery_editor_tests PROPERTIES TIMEOUT 180)

marbls_test(host_dirty_tests integration/HostDirtyTests.cpp "vst3;ui;recovery")
target_sources(host_dirty_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(host_dirty_tests PRIVATE marbls_plugin marbls_vst3_harness marbls_portable marbls_collection)
set_tests_properties(host_dirty_tests PROPERTIES TIMEOUT 180)

# Explicit US4 ten-trial SDK qualification, separate from ordinary CTest runs.
add_executable(recovery_roundtrip_qualification qualification/RecoveryRoundTrips.cpp "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(recovery_roundtrip_qualification PRIVATE marbls_plugin marbls_vst3_harness)

marbls_test(vst3_automation_tests integration/Vst3AutomationTests.cpp "vst3;automation;realtime")
target_sources(vst3_automation_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_automation_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(vst3_automation_tests PROPERTIES TIMEOUT 300)
if(MARBLS_SANITIZER STREQUAL "thread")
  # This matrix makes hundreds of thousands of actual SDK calls. TSan progress
  # exceeded 300 seconds without a race; this is a test watchdog, not an audio deadline.
  set_tests_properties(vst3_automation_tests PROPERTIES TIMEOUT 900)
endif()

marbls_test(vst3_midi_tests integration/Vst3MidiTests.cpp "vst3;midi;realtime")
target_sources(vst3_midi_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_midi_tests PRIVATE marbls_plugin marbls_vst3_harness production_reference_api)
set_tests_properties(vst3_midi_tests PROPERTIES TIMEOUT 180)
marbls_test(midi_clock_tests reference/MidiClockTests.cpp "reference;midi")
target_link_libraries(midi_clock_tests PRIVATE production_reference_api candidate_reference_api marbls_clock marbls_realtime_guards)

marbls_test(beat_scheduler_tests unit/BeatSchedulerTests.cpp "unit;timing;realtime")
target_link_libraries(beat_scheduler_tests PRIVATE marbls_values)
marbls_test(beat_trigger_tests integration/BeatTriggerTests.cpp "vst3;timing;realtime;integration")
target_sources(beat_trigger_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(beat_trigger_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(beat_trigger_tests PROPERTIES TIMEOUT 180)

marbls_test(vst3_state_lifecycle_tests integration/Vst3StateLifecycleTests.cpp "vst3;state;capture;realtime")
target_sources(vst3_state_lifecycle_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_state_lifecycle_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(vst3_state_lifecycle_tests PROPERTIES TIMEOUT 180)

marbls_test(vst3_lifecycle_tests integration/Vst3LifecycleTests.cpp "vst3;lifecycle;realtime")
target_sources(vst3_lifecycle_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_lifecycle_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(vst3_lifecycle_tests PROPERTIES TIMEOUT 300)

marbls_test(vst3_preparation_tests integration/Vst3PreparationTests.cpp "vst3;lifecycle")
target_link_libraries(vst3_preparation_tests PRIVATE marbls_plugin marbls_vst3_harness)

marbls_test(vst3_offline_parity_tests render/Vst3OfflineParityTests.cpp "vst3;render;offline;realtime")
target_sources(vst3_offline_parity_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_offline_parity_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(vst3_offline_parity_tests PROPERTIES TIMEOUT 300)

marbls_test(vst3_instance_lifecycle_tests integration/Vst3InstanceLifecycleTests.cpp "vst3;lifecycle;concurrency;realtime")
target_sources(vst3_instance_lifecycle_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(vst3_instance_lifecycle_tests PRIVATE marbls_plugin marbls_vst3_harness)
marbls_test(performance_status_tests integration/PerformanceStatusTests.cpp "vst3;diagnostics;concurrency;realtime")
target_sources(performance_status_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(performance_status_tests PRIVATE marbls_plugin marbls_vst3_harness)

add_test(NAME resource_capture_verifier
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/support/ResourceCaptureVerifierTests.py")
set_tests_properties(resource_capture_verifier PROPERTIES LABELS "tooling;diagnostics")

marbls_test(preset_bank_tests integration/PresetBankTests.cpp "vst3;state;ui;integration")
target_sources(preset_bank_tests PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
target_link_libraries(preset_bank_tests PRIVATE marbls_plugin marbls_vst3_harness)
set_tests_properties(preset_bank_tests PROPERTIES TIMEOUT 120
  ENVIRONMENT "CFFIXED_USER_HOME=${CMAKE_CURRENT_BINARY_DIR}/preset-test-home")

# Give the headless plugin fresh, disposable preferences on every run.
add_test(NAME ableton_library_recall
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/support/LibraryHome.py"
          "$<TARGET_FILE:preset_bank_tests>")
set_tests_properties(ableton_library_recall PROPERTIES TIMEOUT 60 LABELS "vst3;state;integration")
