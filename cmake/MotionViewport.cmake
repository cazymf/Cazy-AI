include(FetchContent)
FetchContent_Declare(cazy_webview2
  URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.3537.50/microsoft.web.webview2.1.0.3537.50.nupkg
  URL_HASH SHA256=5ea526bbd728adda0da4d31219267e96460494a427e4894c4e09d9f320f4b9aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_Declare(cazy_three
  URL https://registry.npmjs.org/three/-/three-0.181.2.tgz
  URL_HASH SHA256=492c32ad1815b8ff261d398e0641e97df1f85fbc78cbc0a2d77bcf45de6e5cb0
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(cazy_webview2 cazy_three)
target_sources(CazyAI PRIVATE src/motion_viewport.cpp src/motion_viewport.h)
target_include_directories(CazyAI SYSTEM PRIVATE "${cazy_webview2_SOURCE_DIR}/build/native/include")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|arm64|aarch64")
  set(cazy_webview_arch arm64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(cazy_webview_arch x64)
else()
  set(cazy_webview_arch x86)
endif()
target_link_libraries(CazyAI PRIVATE
  "${cazy_webview2_SOURCE_DIR}/build/native/${cazy_webview_arch}/WebView2LoaderStatic.lib"
  version shlwapi ole32)
set(cazy_three_files
  build/three.module.min.js build/three.core.min.js
  examples/jsm/loaders/GLTFLoader.js examples/jsm/controls/OrbitControls.js
  examples/jsm/utils/BufferGeometryUtils.js)
list(TRANSFORM cazy_three_files PREPEND "${cazy_three_SOURCE_DIR}/")
qt_add_resources(CazyAI cazy_three_sources PREFIX "/motion-viewer/vendor"
  BASE "${cazy_three_SOURCE_DIR}" FILES ${cazy_three_files})
configure_file("${cazy_webview2_SOURCE_DIR}/LICENSE.txt" licenses/WebView2Loader.txt COPYONLY)
configure_file("${cazy_three_SOURCE_DIR}/LICENSE" licenses/ThreeJS.txt COPYONLY)
