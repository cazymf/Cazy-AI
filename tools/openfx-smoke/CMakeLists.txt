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

set(examples "${ofx_source}/HostSupport/examples")
function(replace_sdk_text variable old replacement)
  string(FIND "${${variable}}" "${old}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "The pinned OpenFX example changed: ${old}")
  endif()
  string(REPLACE "${old}" "${replacement}" patched "${${variable}}")
  set("${variable}" "${patched}" PARENT_SCOPE)
endfunction()

# Retain the SDK host suites and provide a single full-frame Source and Output.
file(READ "${examples}/hostDemoClipInstance.cpp" clip_text)
string(FIND "${clip_text}" "  const double    kPalPixelAspect" example_start)
string(FIND "${clip_text}" "    // render scale x and y of 1.0" example_end)
if(example_start LESS 0 OR example_end LESS_EQUAL example_start)
  message(FATAL_ERROR "The pinned SDK clip implementation changed")
endif()
string(SUBSTRING "${clip_text}" 0 "${example_start}" clip_head)
string(SUBSTRING "${clip_text}" "${example_end}" -1 clip_tail)
string(CONCAT clip_text "#include \"frame_input.h\"\n#include <algorithm>\n" "${clip_head}" [=[
  MyImage::MyImage(MyClipInstance &clip, OfxTime, int)
    : OFX::Host::ImageEffect::Image(clip)
    , _data(new OfxRGBAColourB[frameInput.pixels.size()]{})
  {
    if (clip.getName() == "Source")
      std::copy(frameInput.pixels.begin(), frameInput.pixels.end(), _data);
    const OfxRectI kPalRegionPixels{0, 0, frameInput.width, frameInput.height};
]=] "${clip_tail}")
replace_sdk_text(clip_text "    delete _data;" "    delete[] _data;")
replace_sdk_text(clip_text "kPalSizeXPixels * sizeof(OfxRGBAColourB)" "frameInput.width * sizeof(OfxRGBAColourB)")
replace_sdk_text(clip_text "return kPalPixelAspect;" "return 1.0;")
replace_sdk_text(clip_text "v.x2 = 768;" "v.x2 = frameInput.width;")
replace_sdk_text(clip_text "v.y2 = 576;" "v.y2 = frameInput.height;")
replace_sdk_text(clip_text "    if(_name == \"Output\") {" [=[
    if (time != frameInput.current || (_name != "Output" && _name != "Source"))
      return nullptr;
    if(_name == "Output") {]=])

replace_sdk_text(clip_text "return 25.0;" "return frameInput.rate;")
replace_sdk_text(clip_text "return 25;" "return frameInput.rate;")
replace_sdk_text(clip_text "endFrame = 25;" "endFrame = frameInput.count - 1;")
replace_sdk_text(clip_text "unmappedEndFrame = 25;" "unmappedEndFrame = frameInput.count - 1;")
replace_sdk_text(clip_text "new MyImage(*this, 0)" "new MyImage(*this, time)")

file(READ "${examples}/hostDemoEffectInstance.cpp" effect_text)
string(PREPEND effect_text "#include \"frame_input.h\"\n")
replace_sdk_text(effect_text "xSize = 768;" "xSize = frameInput.width;")
replace_sdk_text(effect_text "ySize = 576;" "ySize = frameInput.height;")
replace_sdk_text(effect_text "return double(768)/double(720);" "return 1.0;")
replace_sdk_text(effect_text "    return 25.0;\n  }\n\n  // get frame rate" "    return frameInput.count;\n  }\n\n  // get frame rate")
replace_sdk_text(effect_text "return 25.0;" "return frameInput.rate;")
replace_sdk_text(effect_text "t2 = 25;" "t2 = frameInput.count - 1;")

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/hostDemoClipInstance.cpp" "${clip_text}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/hostDemoEffectInstance.cpp" "${effect_text}")
add_executable(CazyOfxHostCheck worker.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/hostDemoClipInstance.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/hostDemoEffectInstance.cpp"
  "${examples}/hostDemoHostDescriptor.cpp" "${examples}/hostDemoParamInstance.cpp")
target_include_directories(CazyOfxHostCheck PRIVATE "${examples}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(CazyOfxHostCheck PRIVATE OfxHost)
target_compile_features(CazyOfxHostCheck PRIVATE cxx_std_20)
if(MSVC)
  target_compile_options(CazyOfxHostCheck PRIVATE /FIsstream)
endif()
enable_testing()
add_test(NAME openfx-reference-render COMMAND "${CMAKE_COMMAND}"
  "-DHOST=$<TARGET_FILE:CazyOfxHostCheck>"
  "-DPLUGINS=${CMAKE_CURRENT_BINARY_DIR}/fixtures"
  "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/reference-render"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/verify.cmake")
