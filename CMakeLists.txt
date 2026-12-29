cmake_minimum_required(VERSION 3.24)

# Builds NoPenalty.dll against the ZHMModSDK v4.2.1 DevPkg. Cross-built with
# cmake/clang-cl.cmake inside the hitman-no-penalty-build image (see
# scripts/build.sh). Host unit tests live in tests/ as a separate project.
# The version is set here only; the DLL gets it as NP_VERSION.
project(NoPenalty VERSION 1.10.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/devpkg/CMakeLists.txt")
    message(FATAL_ERROR "SDK DevPkg missing -- run scripts/build.sh (it fetches the DevPkg)")
endif ()

# Defines the imported ZHMModSDK target (and links bare fmt/imgui from release/lib).
add_subdirectory(third_party/devpkg devpkg)

# The SDK headers include <directx/d3d12.h> (Hooks.h, IModSDK.h), which comes from
# microsoft/DirectX-Headers (a vcpkg dependency upstream) and is not in the DevPkg.
# Header-only use: SOURCE_SUBDIR points at a directory without a CMakeLists.txt,
# so its own targets are not added.
include(FetchContent)
FetchContent_Declare(directx_headers
    URL https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v1.721.2.tar.gz
    URL_HASH SHA256=b736c311057f2b426eb465d4e7867da4eb4e76d69be27f45bfa359189f97c0b0
    SOURCE_SUBDIR headers-only
    DOWNLOAD_EXTRACT_TIMESTAMP ON
)
FetchContent_MakeAvailable(directx_headers)

set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")

file(GLOB COMMON_SOURCES CONFIGURE_DEPENDS "${SRC}/common/*.cpp")
file(GLOB NP_SOURCES CONFIGURE_DEPENDS "${SRC}/nopenalty/*.cpp")

# implot is linked because IPluginInterface::SetupUI (inline) calls ImPlot and the
# DevPkg's imported target does not link it.
add_library(NoPenalty SHARED ${NP_SOURCES} ${COMMON_SOURCES})
target_include_directories(NoPenalty PRIVATE "${SRC}/nopenalty" "${SRC}/common")
target_include_directories(NoPenalty SYSTEM PRIVATE "${directx_headers_SOURCE_DIR}/include")
# The updater (UpdateGlue.cpp) downloads with WinHTTP, checks the SHA-256 with BCrypt and opens links with the shell.
# The bug report (BugReportGlue.cpp) reads the game's version with the version library.
target_link_libraries(NoPenalty PRIVATE ZHMModSDK implot winhttp bcrypt shell32 version)
set_target_properties(NoPenalty PROPERTIES PREFIX "")
target_compile_definitions(NoPenalty PRIVATE NP_VERSION="${PROJECT_VERSION}")
# /W4 /WX apply to our sources only: ZHMModSDK is an imported target and the DirectX
# headers are SYSTEM, so their headers don't warn. /EHa is set on the whole target so no
# file can miss it; src/common/Guard.h explains what clang-cl catches with it.
target_compile_options(NoPenalty PRIVATE /W4 /WX /EHa)
