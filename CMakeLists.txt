cmake_minimum_required(VERSION 3.24)
project(CazyAI VERSION 0.3.1 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network Multimedia MultimediaWidgets)
set(CAZY_RELEASE_REPO "cazymf/Cazy-AI" CACHE STRING "Public GitHub releases repository")
configure_file(src/build_config.h.in generated/build_config.h @ONLY)
qt_add_executable(CazyAI WIN32
  src/main.cpp
  src/clip_inspector.cpp src/clip_inspector.h
  src/edit_commands.cpp
  src/creative_tools.cpp
  src/local_edit_planner.cpp src/local_edit_planner.h
  src/edit_project.cpp
  src/motion_tracking.cpp src/motion_tracking.h
  src/preview_monitor.cpp src/preview_monitor.h
  src/sequence_preview.cpp src/sequence_preview.h
  src/storage_paths.cpp
  src/timeline_view.cpp src/timeline_view.h
  src/video_export.cpp src/video_export.h
  src/updater.cpp src/updater.h
)
target_include_directories(CazyAI PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(CazyAI PRIVATE Qt6::Widgets Qt6::Network Qt6::Multimedia Qt6::MultimediaWidgets)
if(MSVC)
  target_compile_options(CazyAI PRIVATE /W4 /utf-8)
endif()
enable_testing()
add_test(NAME startup COMMAND CazyAI --smoke-test)
add_executable(CazyAIStorageTest tests/storage_paths_test.cpp src/storage_paths.cpp)
target_include_directories(CazyAIStorageTest PRIVATE src)
target_link_libraries(CazyAIStorageTest PRIVATE Qt6::Core)
set_target_properties(CazyAIStorageTest PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/storage-test/CazyAI/App>"
)
add_test(NAME relocated-storage COMMAND CazyAIStorageTest)
add_executable(CazyCreativeTest tests/creative_render_test.cpp src/creative_tools.cpp
  src/edit_commands.cpp src/edit_project.cpp src/video_export.cpp src/video_export.h
  src/local_edit_planner.cpp src/local_edit_planner.h)
target_include_directories(CazyCreativeTest PRIVATE src)
target_link_libraries(CazyCreativeTest PRIVATE Qt6::Widgets Qt6::Network)
add_test(NAME creative-render COMMAND CazyCreativeTest)
set_tests_properties(creative-render PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 100)
