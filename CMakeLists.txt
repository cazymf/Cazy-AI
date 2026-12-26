cmake_minimum_required(VERSION 3.24)
project(CazyAI VERSION 0.9.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network Multimedia MultimediaWidgets OpenGL OpenGLWidgets Concurrent)
set(CMAKE_AUTORCC ON)
option(CAZY_EXPERIMENTAL "Build the standalone experimental edition" OFF)
set(CAZY_EXPERIMENTAL_REVISION "2" CACHE STRING "Private experimental build revision")
if(CAZY_EXPERIMENTAL AND NOT CAZY_EXPERIMENTAL_REVISION MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "CAZY_EXPERIMENTAL_REVISION must be a positive integer")
endif()
set(CAZY_RELEASE_REPO "cazymf/Cazy-AI" CACHE STRING "Public GitHub releases repository")
configure_file(src/build_config.h.in generated/build_config.h @ONLY)
set(CAZY_MUSIC_SOURCES src/music_analysis.cpp src/audio_waveform.cpp src/clip_timing.cpp src/lyrics_analysis.cpp src/reference_style.cpp tools/copilot/copilot.qrc)
set(CAZY_EDIT_SOURCES src/retime.cpp src/retime.h src/speed_ramp.cpp src/speed_ramp.h src/catalog_search.cpp src/catalog_search.h
  src/audio_envelope.cpp src/audio_envelope.h
  src/gain_dialog.cpp src/gain_dialog.h
  src/timeline_marker.h src/highlight_edit.cpp src/highlight_edit.h src/marker_dialog.cpp src/marker_dialog.h
  src/mixer_dialog.cpp src/mixer_dialog.h
  src/ripple_trim.cpp src/ripple_trim.h
  src/effect_stack_dialog.cpp src/effect_stack_dialog.h src/impact_fx.cpp src/impact_fx.h
  src/effect_center_dialog.cpp src/effect_center_dialog.h src/editor_number_field.h
  src/title_editor.cpp src/title_editor.h
  src/attribute_dialog.cpp src/attribute_dialog.h src/paste_attributes.cpp src/paste_attributes.h
  src/impact_sync.cpp src/impact_sync.h src/editor_viewport.h src/relink_media.h
  src/radial_fx.cpp src/radial_fx.h src/radial_fx.qrc src/radial_fx.cl
  src/video_scopes.cpp src/video_scopes.h src/impact_dialog.cpp src/impact_dialog.h
  src/render_loop.cpp src/render_loop.h src/transition_dialog.cpp src/transition_dialog.h)
set(CAZY_QUALITY_SOURCES src/quality_lab.cpp src/quality_lab.h src/quality_finishing.cpp
  src/finishing_dialog.cpp src/finishing_dialog.h
  src/quality_test_range.cpp src/quality_test_range.h src/quality_test_render.cpp)
set(CAZY_STUDIO_SOURCES src/studio_fx.cpp src/studio_template.cpp src/finishing_preset.cpp
  src/finishing_preset.h tools/quality-lab/quality_lab.qrc)
set(CAZY_PICKER_SOURCES src/media_picker.cpp src/media_picker.h src/media_thumbnail.cpp src/media_thumbnail.h
  src/seek_cache.cpp src/seek_cache.h
  src/frame_reader.cpp src/frame_reader.h src/preview_stamp.h src/paused_timeline.cpp src/paused_timeline.h)
set(CAZY_GL_SOURCES src/gl_transition_renderer.cpp third_party/gl-transitions/catalog.qrc
  src/signature/signature.qrc)
qt_add_executable(CazyAI WIN32
  src/editor_style.cpp src/editor_style.h src/media_types.h
  src/command_picker.cpp src/command_picker.h
  ${CAZY_EDIT_SOURCES}
  src/app_icon.qrc
  ${CAZY_GL_SOURCES} ${CAZY_MUSIC_SOURCES} ${CAZY_STUDIO_SOURCES}
  tools/motion-studio/motion_studio.qrc src/motion_studio.cpp src/motion_studio.h src/montage_dialog.cpp src/montage_dialog.h
  src/mmd_dialog.cpp src/mmd_dialog.h
  src/fight_studio.cpp src/fight_studio.h src/fight_canvas.cpp src/fight_canvas.h
  src/fight_direction.cpp src/fight_direction.h
  src/processor_policy.cpp src/processor_policy.h tests/processor_policy_test.cpp
  src/main.cpp src/settings_defaults.cpp src/settings_defaults.h src/studio_defaults.h tests/studio_defaults_test.cpp
  src/composition_editor.cpp ${CAZY_QUALITY_SOURCES} src/director_chat.cpp src/director_chat.h src/vision_scan.cpp src/vision_scan.h
  src/live_timeline.cpp src/live_timeline.h
  src/catalog_grid.cpp src/catalog_grid.h src/import_browser.cpp src/import_browser.h
  ${CAZY_PICKER_SOURCES}
  src/clip_inspector.cpp src/clip_inspector.h
  src/edit_commands.cpp
  src/creative_tools.cpp
  src/local_edit_planner.cpp src/local_edit_planner.h
  src/edit_project.cpp src/composition_engine.cpp src/studio_import.cpp src/studio_import.h
  src/motion_tracking.cpp src/motion_tracking.h
  src/preview_monitor.cpp src/preview_monitor.h
  src/review_transport.cpp src/review_transport.h
  src/sequence_preview.cpp src/sequence_preview.h
  src/storage_paths.cpp src/storage_assets.cpp src/storage_usage.cpp
  src/model_inventory.cpp src/model_inventory.h src/ollama_request.h
  src/ollama_storage.cpp src/ollama_storage.h
  src/timeline_view.cpp src/timeline_view.h
  src/timeline_filmstrip.cpp src/timeline_filmstrip.h
  src/video_export.cpp src/video_export.h
  src/updater.cpp src/updater.h
)
target_include_directories(CazyAI PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_source_files_properties(tests/studio_defaults_test.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src")
include(cmake/FrameReader.cmake)
target_link_libraries(CazyAI PRIVATE Qt6::Widgets Qt6::Network Qt6::Multimedia Qt6::MultimediaWidgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Concurrent)
if(WIN32)
  target_link_libraries(CazyAI PRIVATE shell32 ole32 gdi32)
  include(cmake/MotionViewport.cmake)
endif()
if(MSVC)
  target_compile_options(CazyAI PRIVATE /W4 /utf-8)
endif()
enable_testing()
add_test(NAME canvas-selection COMMAND CazyAI --canvas-selection-test)
add_test(NAME large-imports COMMAND CazyAI --large-imports-test)
add_test(NAME startup COMMAND CazyAI --smoke-test)
add_test(NAME quality-settings COMMAND CazyAI --quality-settings-test)
add_test(NAME finishing-presets COMMAND CazyAI --finishing-test)
set_tests_properties(finishing-presets PROPERTIES TIMEOUT 150 SKIP_RETURN_CODE 77 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME quality-test-render COMMAND CazyAI --quality-test-render)
set_tests_properties(quality-test-render PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME studio-defaults COMMAND CazyAI --studio-defaults-test)
add_test(NAME playback-review COMMAND CazyAI --playback-review-test)
add_test(NAME stream-review COMMAND CazyAI --stream-review-test)
set_tests_properties(playback-review stream-review PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 110
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
add_test(NAME responsive-editing COMMAND CazyAI --responsive-editing-test)
set_tests_properties(responsive-editing PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 75 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(studio-defaults PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME editing-controls COMMAND CazyAI --editing-controls-test)
add_test(NAME editor-workspace COMMAND CazyAI --editor-workspace-test)
set_tests_properties(editing-controls PROPERTIES TIMEOUT 60)
add_test(NAME motion-studio-workspace COMMAND CazyAI --motion-studio-test)
add_test(NAME timeline-range-and-export COMMAND CazyAI --timeline-gestures-test)
add_test(NAME preview-proxy COMMAND CazyAI --preview-proxy-test)
set_tests_properties(preview-proxy PROPERTIES TIMEOUT 55)
add_test(NAME composition-project COMMAND CazyAI --composition-project-test)
set_tests_properties(composition-project PROPERTIES TIMEOUT 30)
add_test(NAME composition-export COMMAND CazyAI --composition-export-test)
set_tests_properties(composition-export PROPERTIES TIMEOUT 90)
add_test(NAME composition COMMAND CazyAI --composition-test)
add_test(NAME easing COMMAND CazyAI --easing-test)
add_test(NAME transform-graph COMMAND CazyAI --transform-graph-test)
add_test(NAME slide-and-ripple COMMAND CazyAI --slide-test)
set_tests_properties(transform-graph slide-and-ripple PROPERTIES TIMEOUT 30)
add_test(NAME title-timing COMMAND CazyAI --title-timing-test)
add_test(NAME source-slip COMMAND CazyAI --slip-test)
set_tests_properties(title-timing source-slip PROPERTIES TIMEOUT 30)
add_test(NAME project-recovery COMMAND CazyAI --recovery-test)
add_test(NAME project-safety COMMAND CazyAI --project-safety-test)
add_test(NAME processor-policy COMMAND CazyAI --processor-policy-test)
set_tests_properties(processor-policy PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
add_test(NAME update-safety COMMAND CazyAI --update-safety-test)
set_tests_properties(update-safety PROPERTIES TIMEOUT 45 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
set_tests_properties(project-safety PROPERTIES TIMEOUT 45)
add_test(NAME inspector-draft COMMAND CazyAI --inspector-draft-test)
set_tests_properties(inspector-draft PROPERTIES TIMEOUT 45)
set_tests_properties(project-recovery PROPERTIES TIMEOUT 30)
add_test(NAME timeline-integrity COMMAND CazyAI --timeline-integrity-test)
set_tests_properties(timeline-integrity PROPERTIES TIMEOUT 40)
add_test(NAME fight-studio COMMAND CazyAI --fight-studio-test)
set_tests_properties(fight-studio PROPERTIES TIMEOUT 240 SKIP_RETURN_CODE 77 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
add_test(NAME timeline-highlights COMMAND CazyAI --highlights-test)
set_tests_properties(timeline-highlights PROPERTIES TIMEOUT 45 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
add_test(NAME timeline-tools COMMAND CazyAI --timeline-tools-test)
set_tests_properties(timeline-tools PROPERTIES TIMEOUT 40)
set_tests_properties(timeline-range-and-export PROPERTIES TIMEOUT 30)
add_test(NAME copilot-editor-actions COMMAND CazyAI --copilot-smoke-test)
set_tests_properties(copilot-editor-actions PROPERTIES TIMEOUT 30)
add_test(NAME editor-framing COMMAND CazyAI --framing-smoke-test)
add_test(NAME editor-shortcuts COMMAND CazyAI --shortcut-smoke-test)
add_test(NAME migration-preview COMMAND CazyAI --migration-preview-test)
set_tests_properties(migration-preview PROPERTIES TIMEOUT 70)
set_tests_properties(editor-framing PROPERTIES TIMEOUT 30)
add_executable(CazyAIStorageTest tests/storage_paths_test.cpp src/storage_paths.cpp src/storage_assets.cpp src/storage_usage.cpp src/ollama_storage.cpp)
target_include_directories(CazyAIStorageTest PRIVATE src)
target_link_libraries(CazyAIStorageTest PRIVATE Qt6::Core)
set_target_properties(CazyAIStorageTest PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/storage-test/CazyAI/App>"
)
add_test(NAME relocated-storage COMMAND CazyAIStorageTest)
add_executable(CazyCreativeTest tests/creative_render_test.cpp src/creative_tools.cpp
  ${CAZY_PICKER_SOURCES} tests/paused_frame_test.cpp tests/media_picker_test.cpp tests/interactive_frames_test.cpp tests/cold_seek_test.cpp
  tests/timeline_focus_test.cpp tests/timeline_filmstrip_test.cpp tests/frame_precision_test.cpp src/timeline_view.cpp src/timeline_view.h
  src/timeline_filmstrip.cpp src/timeline_filmstrip.h
  tests/project_schema_test.cpp
  tests/quality_preset_test.cpp ${CAZY_QUALITY_SOURCES} src/editor_style.cpp src/editor_style.h
  tests/retime_edit_test.cpp tests/effect_stack_test.cpp tests/clip_rife_test.cpp tests/video_scopes_test.cpp
  tests/impact_test.cpp tests/attribute_paste_test.cpp tests/color_key_test.cpp
  tests/hdr_delivery_test.cpp
  tests/light_pass_test.cpp
  tests/velocity_audio_test.cpp
  tests/audio_envelope_test.cpp
  tests/velocity_seek_test.cpp
  tests/trim_phase_test.cpp tests/vector_clock_test.cpp
  tests/transition_edit_test.cpp
  tests/title_editor_test.cpp
  tests/radial_fx_test.cpp
  tests/split_clock_test.cpp
  tests/crop_clock_test.cpp
  tests/gpu_stack_test.cpp tests/catalog_hover_test.cpp src/catalog_grid.cpp src/catalog_grid.h
  ${CAZY_EDIT_SOURCES} tests/preview_safety_test.cpp src/live_timeline.cpp src/live_timeline.h
  src/edit_commands.cpp src/edit_project.cpp src/composition_engine.cpp src/studio_import.cpp src/storage_paths.cpp src/storage_assets.cpp src/video_export.cpp src/video_export.h
  src/local_edit_planner.cpp src/local_edit_planner.h src/preview_monitor.cpp src/preview_monitor.h
  src/review_transport.cpp src/review_transport.h
  src/sequence_preview.cpp src/sequence_preview.h ${CAZY_GL_SOURCES} ${CAZY_MUSIC_SOURCES} ${CAZY_STUDIO_SOURCES})
target_include_directories(CazyCreativeTest PRIVATE src)
add_dependencies(CazyCreativeTest CazyAI)
if(TARGET CazyFrameApi)
  target_link_libraries(CazyCreativeTest PRIVATE CazyFrameApi)
endif()
target_link_libraries(CazyCreativeTest PRIVATE Qt6::Widgets Qt6::Network Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Multimedia Qt6::MultimediaWidgets Qt6::Concurrent)
if(WIN32)
  target_link_libraries(CazyCreativeTest PRIVATE shell32 ole32 gdi32)
endif()
add_test(NAME project-schema COMMAND CazyCreativeTest --project-schema-regression)
set_tests_properties(project-schema PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
add_test(NAME paused-frame COMMAND CazyCreativeTest --paused-frame)
set_tests_properties(paused-frame PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 75)
add_test(NAME import-thumbnails COMMAND CazyCreativeTest --import-thumbnails)
add_test(NAME interactive-frames COMMAND CazyCreativeTest --interactive-frames)
set_tests_properties(interactive-frames PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
set_tests_properties(import-thumbnails PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 75 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(CazyInspectorTest tests/retime_inspector_test.cpp src/clip_inspector.cpp src/clip_inspector.h src/clip_timing.cpp)
target_include_directories(CazyInspectorTest PRIVATE src)
target_link_libraries(CazyInspectorTest PRIVATE Qt6::Widgets)
add_test(NAME inspector-retiming COMMAND CazyInspectorTest)
add_test(NAME preview-safety COMMAND CazyCreativeTest --preview-safety-regression)
add_test(NAME timeline-focus COMMAND CazyCreativeTest --timeline-focus-regression)
add_test(NAME frame-precision COMMAND CazyCreativeTest --frame-precision-regression)
add_test(NAME ripple-playhead COMMAND CazyCreativeTest --ripple-trim-regression)
set_tests_properties(ripple-playhead PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(frame-precision PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME timeline-filmstrip COMMAND CazyCreativeTest --timeline-filmstrip-regression)
set_tests_properties(timeline-filmstrip PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME quality-preset-lookup COMMAND CazyCreativeTest --quality-preset-regression)
set_tests_properties(quality-preset-lookup PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME retime-editing COMMAND CazyCreativeTest --retime-editing-regression)
add_test(NAME effect-stack COMMAND CazyCreativeTest --effect-stack-regression)
add_test(NAME paste-attributes COMMAND CazyCreativeTest --attribute-regression)
set_tests_properties(paste-attributes PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 50)
add_test(NAME color-key COMMAND CazyCreativeTest --color-key-regression)
set_tests_properties(color-key PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
add_test(NAME hdr-delivery COMMAND CazyCreativeTest --hdr-delivery-regression)
set_tests_properties(hdr-delivery PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
add_test(NAME video-scopes COMMAND CazyCreativeTest --video-scopes-regression)
add_test(NAME impact-designer COMMAND CazyCreativeTest --impact-regression)
add_test(NAME rhythm-accents COMMAND CazyCreativeTest --rhythm-regression)
set_tests_properties(rhythm-accents PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 105)
add_test(NAME radial-gpu COMMAND CazyCreativeTest --radial-regression)
set_tests_properties(radial-gpu PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 130)
set_tests_properties(impact-designer PROPERTIES TIMEOUT 80 SKIP_RETURN_CODE 77)
add_test(NAME light-pass COMMAND CazyCreativeTest --light-pass-regression)
set_tests_properties(light-pass PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
add_test(NAME velocity-audio COMMAND CazyCreativeTest --velocity-audio-regression)
set_tests_properties(velocity-audio PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
add_test(NAME velocity-seek COMMAND CazyCreativeTest --velocity-seek-regression)
set_tests_properties(velocity-seek PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 70)
add_test(NAME trim-phase COMMAND CazyCreativeTest --trim-phase-regression)
add_test(NAME vector-clock COMMAND CazyCreativeTest --vector-clock-regression)
set_tests_properties(trim-phase vector-clock PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
add_test(NAME transition-editor COMMAND CazyCreativeTest --transition-edit-regression)
add_test(NAME title-editor COMMAND CazyCreativeTest --title-editor-regression)
set_tests_properties(title-editor PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 55)
set_tests_properties(transition-editor PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 55)
add_test(NAME split-clock COMMAND CazyCreativeTest --split-clock-regression)
set_tests_properties(split-clock PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
add_test(NAME crop-clock COMMAND CazyCreativeTest --crop-clock-regression)
set_tests_properties(crop-clock PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
set_tests_properties(video-scopes PROPERTIES TIMEOUT 25)
add_test(NAME clip-rife COMMAND CazyCreativeTest --rife-retime-regression)
add_test(NAME clip-rife-radial COMMAND CazyCreativeTest --rife-radial-regression)
set_tests_properties(clip-rife clip-rife-radial PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 150)
add_test(NAME gpu-stack COMMAND CazyCreativeTest --gpu-stack-regression)
add_test(NAME catalog-hover COMMAND CazyCreativeTest --catalog-hover-regression)
set_tests_properties(gpu-stack PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
set_tests_properties(catalog-hover PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 40)
set_tests_properties(retime-editing effect-stack PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 40)
add_test(NAME preview-safety-software COMMAND CazyCreativeTest --preview-safety-regression)
set_tests_properties(preview-safety preview-safety-software PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 45
    ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1")
set_property(TEST preview-safety-software APPEND PROPERTY ENVIRONMENT "QT_FFMPEG_DECODING_HW_DEVICE_TYPES=,")
add_test(NAME creative-render COMMAND CazyCreativeTest)
add_test(NAME audio-gain COMMAND CazyCreativeTest --audio-gain-regression)
add_test(NAME audio-automation COMMAND CazyCreativeTest --audio-automation-regression)
set_tests_properties(audio-automation PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 75)
add_test(NAME lyric-alignment COMMAND CazyCreativeTest --lyric-alignment-regression)
set_tests_properties(audio-gain lyric-alignment PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 40)
add_test(NAME preview-remix COMMAND CazyCreativeTest --preview-remix-regression)
add_test(NAME ramp-transport COMMAND CazyCreativeTest --ramp-transport-regression)
add_test(NAME preview-reentry COMMAND CazyCreativeTest --preview-reentry-regression)
add_test(NAME preview-source-swap COMMAND CazyCreativeTest --preview-source-swap-regression)
set_tests_properties(preview-remix ramp-transport preview-reentry preview-source-swap PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 165
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
add_test(NAME preview-cache COMMAND CazyCreativeTest --preview-cache-regression)
set_tests_properties(preview-cache PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 35)
add_test(NAME reference-lyrics COMMAND CazyCreativeTest --reference-lyrics-regression)
set_tests_properties(reference-lyrics PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 40)
set_tests_properties(creative-render PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 100)
add_executable(CazyGlTest tests/gl_transition_test.cpp ${CAZY_GL_SOURCES})
target_include_directories(CazyGlTest PRIVATE src)
target_link_libraries(CazyGlTest PRIVATE Qt6::OpenGL)
add_test(NAME gl-transition COMMAND CazyGlTest)
set_tests_properties(gl-transition PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)

if(WIN32)
  configure_file(src/windows_version.rc.in generated/windows_version.rc @ONLY)
  target_sources(CazyAI PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/windows_version.rc")
endif()
