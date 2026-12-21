cmake_minimum_required(VERSION 3.21)
project(ZYXTools LANGUAGES CXX RC)

if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(
  webview2
  URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2739.15
  DOWNLOAD_NAME webview2.zip
)
FetchContent_MakeAvailable(webview2)

# Detect target arch (works for VS generator and Ninja+MSVC).
set(_target_arch "${CMAKE_SYSTEM_PROCESSOR}")
if(CMAKE_GENERATOR_PLATFORM)
  set(_target_arch "${CMAKE_GENERATOR_PLATFORM}")
endif()
if(MSVC_CXX_ARCHITECTURE_ID)
  set(_target_arch "${MSVC_CXX_ARCHITECTURE_ID}")
endif()

string(TOLOWER "${_target_arch}" _target_arch_lower)
if(_target_arch_lower MATCHES "arm64|aarch64")
  set(WV2_ARCH arm64)
elseif(_target_arch_lower MATCHES "x64|amd64|x86_64")
  set(WV2_ARCH x64)
else()
  set(WV2_ARCH x86)
endif()
set(WV2_NATIVE "${webview2_SOURCE_DIR}/build/native")

add_executable(ZYXTools WIN32
  src/main.cpp
  src/runner.cpp
  src/runner.h
  src/resource.h
  src/resources.rc
  src/app.manifest
)

target_include_directories(ZYXTools PRIVATE src "${WV2_NATIVE}/include")

target_compile_definitions(ZYXTools PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(ZYXTools PRIVATE /utf-8 /W3)

target_link_libraries(ZYXTools PRIVATE
  "${WV2_NATIVE}/${WV2_ARCH}/WebView2LoaderStatic.lib"
  ole32 shell32 shlwapi user32 advapi32 version dwmapi runtimeobject
)

# Optional: if UPX is installed, compress Release builds to roughly half the size.
find_program(UPX_EXECUTABLE upx)
if(UPX_EXECUTABLE)
  add_custom_command(TARGET ZYXTools POST_BUILD
    COMMAND "${CMAKE_COMMAND}"
            "-DCONFIG=$<CONFIG>"
            "-DUPX=${UPX_EXECUTABLE}"
            "-DEXE=$<TARGET_FILE:ZYXTools>"
            -P "${CMAKE_SOURCE_DIR}/cmake/upx.cmake"
    COMMENT "Compressing ZYXTools.exe with UPX (Release only)"
  )
endif()
