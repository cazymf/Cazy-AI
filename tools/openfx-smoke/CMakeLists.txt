cmake_minimum_required(VERSION 3.24)
project(CazyOpenFxHostCheck LANGUAGES C CXX)
include(FetchContent)
set(EXPAT_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(EXPAT_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(EXPAT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(EXPAT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(EXPAT_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(EXPAT_BUILD_PKGCONFIG OFF CACHE BOOL "" FORCE)
FetchContent_Declare(expat
  URL https://codeload.github.com/libexpat/libexpat/zip/refs/tags/R_2_7_3
  URL_HASH SHA256=4921924734c355b8e75dbde7c9d2a9e69519086bc1c5ef8a902e6d3ff9222547
  SOURCE_SUBDIR expat)
FetchContent_Declare(openfx
  URL https://codeload.github.com/AcademySoftwareFoundation/openfx/zip/4249fe1b590a7e65caf4b1e4693b6b53220703f5
  URL_HASH SHA256=1b6fc1ef5497c437805574a6b5183f92db2d1b676afb809907e27db1761cf5c8
  SOURCE_SUBDIR cazy-no-upstream-build)
FetchContent_MakeAvailable(expat openfx)
if(NOT TARGET expat::expat)
  add_library(expat::expat ALIAS expat)
endif()
set(ofx_source "${openfx_SOURCE_DIR}")
set(OFX_HEADER_DIR "${ofx_source}/include")
add_subdirectory("${ofx_source}/HostSupport" host-support)
set(cache_source "${ofx_source}/HostSupport/src/ofxhPluginCache.cpp")
file(READ "${cache_source}" cache_text)
# Restrict the reference executable to its fixture directory.
set(system_paths [=[  _pluginPath.push_back(getStdOFXPluginPath());
  _pluginPath.push_back("C:\\Program Files\\Common Files\\OFX\\Plugins");]=])
string(FIND "${cache_text}" "${system_paths}" system_paths_at)
if(system_paths_at EQUAL -1)
  message(FATAL_ERROR "The pinned SDK's Windows discovery code changed")
endif()
string(REPLACE "${system_paths}" "" cache_text "${cache_text}")
set(isolated_cache "${CMAKE_CURRENT_BINARY_DIR}/ofxhPluginCache.cpp")
file(WRITE "${isolated_cache}" "${cache_text}")
get_target_property(host_sources OfxHost SOURCES)
list(REMOVE_ITEM host_sources "${cache_source}")
set_property(TARGET OfxHost PROPERTY SOURCES "${host_sources};${isolated_cache}")
set(OFX_SUPPORT_HEADER_DIR "${ofx_source}/Support/include")
add_subdirectory("${ofx_source}/Support/Library" plugin-support)

add_library(CazyOfxInvert MODULE "${ofx_source}/Support/Plugins/Invert/invert.cpp")
target_link_libraries(CazyOfxInvert PRIVATE OfxSupport)
set(bundle "${CMAKE_CURRENT_BINARY_DIR}/fixtures/CazyOfxInvert.ofx.bundle/Contents/Win64")
set_target_properties(CazyOfxInvert PROPERTIES PREFIX "" SUFFIX ".ofx"
  RUNTIME_OUTPUT_DIRECTORY "$<1:${bundle}>" LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}>")

file(GLOB examples "${ofx_source}/HostSupport/examples/hostDemo*.cpp")
set(demo "${ofx_source}/HostSupport/examples/hostDemo.cpp")
list(REMOVE_ITEM examples "${demo}")
file(READ "${demo}" demo_text)
string(REPLACE "net.sf.openfx:invertPlugin" "net.sf.openfx.invertPlugin" demo_text "${demo_text}")
set(patched_demo "${CMAKE_CURRENT_BINARY_DIR}/hostDemo.cpp")
file(WRITE "${patched_demo}" "${demo_text}")
list(APPEND examples "${patched_demo}")
add_executable(CazyOfxHostCheck ${examples})
target_include_directories(CazyOfxHostCheck PRIVATE "${ofx_source}/HostSupport/examples")
target_link_libraries(CazyOfxHostCheck PRIVATE OfxHost)
if(MSVC)
  target_compile_options(CazyOfxHostCheck PRIVATE /FIsstream /FIcrtdbg.h)
endif()
enable_testing()
add_test(NAME openfx-reference-render COMMAND "${CMAKE_COMMAND}"
  "-DHOST=$<TARGET_FILE:CazyOfxHostCheck>"
  "-DPLUGINS=${CMAKE_CURRENT_BINARY_DIR}/fixtures"
  "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/reference-render"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/verify.cmake")
