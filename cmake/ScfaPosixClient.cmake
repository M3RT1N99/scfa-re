# Added in our engine implementation (issue #255, milestone "Linux client"): the game client on
# Linux.
#
# Included by cmake/ScfaPosix.cmake when SCFA_LINUX_CLIENT is ON (default OFF while the client
# doesn't build yet; the headless and server targets are unchanged either way):
#
#   cmake --preset linux-clang-x64-release-plain -DSCFA_LINUX_CLIENT=ON
#   cmake --build --preset linux-clang-x64-release-plain --target scfa_client_objs -- -k 0
#
# The client's translation units are scfa_engine's sources that scfa_sim leaves out
# (src/sim_sources.cmake: _scfa_client_only_patterns and not _scfa_sim_patterns), compiled with
# scfa_sim's settings, minus the Windows-only render backends: Direct3D 9/10/11/12, DXGI and
# Effects 11. Vulkan is the only renderer on Linux.
#
# On Android (the android-*-release presets, configured on a Linux or macOS host) scfa_client is a
# shared library, libscfa_client.so, which an app's SDL activity loads and starts
# (src/platform/posix/ClientMainPosix.cpp). DXC and FFmpeg are cross-built from their sources there,
# and the Lua archive's packer is built for the host (cmake/ScfaLuaArchive.cmake).

set(_scfa_client_windows_only
  "^scfa/gal/backends/(d3d9|d3d10|d3d11|d3d12|dxgi)/"
  "/FX11/"
  "^scfa/gal/(DxgiAdapterInfo|D3DErrorToWideString)\\.cpp$"
  "^moho/movie/sfd/DirectSoundMovieSink\\.cpp$"
  # The Win32 crash dialog; scfa/core/diagnostics/posix/DiagnosticsPosix.cpp has the POSIX one.
  "^scfa/core/diagnostics/CrashReportDialog\\.cpp$"
  # The Windows half of the SDL3 window layer; platform/posix/WindowSdlPosix.cpp is this one.
  "^platform/windows/"
  # scfa_sim compiles its own copy (cmake/ScfaPosix.cmake).
  "^scfa/gal/MatrixPortable\\.cpp$"
  # The Windows entry point (src/platform/posix/ClientMainPosix.cpp takes its place, issue #256).
  # WinApp (the main loop), the app windows, the main frame, the viewports, CScApp and the
  # developer windows build over the application shell (src/platform/shell) and the POSIX
  # <Windows.h>.
  "^moho/app/WinMain\\.cpp$")

# Portable files in the Windows backends' folders that the Vulkan backend shares: the DXGI format
# tables, the Direct3D 11 vertex layouts (D3D11_INPUT_ELEMENT_DESC from the POSIX <d3d11.h>) and
# the effect-source translator (FX to modern HLSL, plain text work), the abstract base classes'
# out-of-line members, and the vertex formatters Direct3D 10 to 12 and Vulkan share.
set(_scfa_client_shared_backend_files
  "^scfa/gal/backends/dxgi/DxgiFormats\\.cpp$"
  "^scfa/gal/backends/d3d11/(D3D11VertexLayouts|EffectSourceD3D11)\\.cpp$"
  "^scfa/gal/backends/d3d9/D3D9BaseClasses\\.cpp$"
  "^scfa/gal/backends/d3d10/(Float16)?HardwareVertexFormatterD3D10\\.cpp$")
list(APPEND _scfa_client_windows_only
  # The Direct3D 9 state manager's caches.
  "^scfa/gal/StateCache\\.cpp$"
  # Built in scfa_client_imaging below, with DirectX-Headers' Win32 adapter.
  "^scfa/gal/backends/common/ImageCodecDirectXTex\\.cpp$")

set(_scfa_client_files "")
foreach(_src IN LISTS SCFA_ENGINE_SOURCES)
  set(_client FALSE)
  foreach(_pattern IN LISTS _scfa_client_only_patterns)
    if(_src MATCHES "${_pattern}")
      set(_client TRUE)
      break()
    endif()
  endforeach()
  if(_client)
    foreach(_pattern IN LISTS _scfa_sim_patterns _scfa_client_windows_only)
      if(_src MATCHES "${_pattern}")
        set(_client FALSE)
        break()
      endif()
    endforeach()
    foreach(_pattern IN LISTS _scfa_client_shared_backend_files)
      if(_src MATCHES "${_pattern}")
        set(_client TRUE)
        break()
      endif()
    endforeach()
  endif()
  if(_client)
    if(IS_ABSOLUTE "${_src}")
      list(APPEND _scfa_client_files "${_src}")
    else()
      list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/${_src}")
    endif()
  endif()
endforeach()
list(LENGTH _scfa_client_files _scfa_client_count)
message(STATUS "scfa_client: ${_scfa_client_count} client translation units")

# The client's downloads (cmake/ScfaDependencies.cmake): DirectX-Headers for the DXGI format numbers
# the Vulkan backend and the texture code use (<dxgiformat.h>); SDL3 for the window, input and
# audio output; FAudio for XACT and X3DAudio (issue #258).
# Also its submodules: FFmpeg, whose configure script must be there before the movie build below is
# added, and the Vulkan headers the renderer compiles against.
if(SCFA_FETCH_DEPENDENCIES)
  set(SCFA_DEPENDENCIES_ONLY DirectX-Headers SDL3 FAudio dxc-linux DirectXTex DirectXMath stb freetype msdfgen
    libjuice libdatachannel usrsctp plog mbedtls imgui vulkan ffmpeg)
  if(SCFA_PLATFORM_MACOS) # MoltenVK (Vulkan over Metal) and DXC from source: no macOS builds of either ship
    list(APPEND SCFA_DEPENDENCIES_ONLY MoltenVK dxc-source dxc-spirv-headers dxc-spirv-tools dxc-directx-headers)
  elseif(SCFA_PLATFORM_ANDROID) # DXC from source, its headers too: no Android build of it ships
    list(REMOVE_ITEM SCFA_DEPENDENCIES_ONLY dxc-linux)
    list(APPEND SCFA_DEPENDENCIES_ONLY dxc-source dxc-spirv-headers dxc-spirv-tools dxc-directx-headers)
    # The setup page's import of Forged Alliance's files from an archive (scfa_import below).
    list(APPEND SCFA_DEPENDENCIES_ONLY libarchive xz)
  endif()
  include(ScfaDependencies)
endif()

# SDL3, static. Its X11, Wayland, audio and input backends load their system libraries at run time.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${SCFA_DEPENDENCIES_DIR}/SDL3" "${CMAKE_BINARY_DIR}/deps/SDL3" EXCLUDE_FROM_ALL SYSTEM)

# Dear ImGui with its SDL3 backends, for the developer windows (src/platform/sdl/ToolWindow.cpp).
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/imgui" "${CMAKE_BINARY_DIR}/deps/imgui")

# FAudio, static, over that SDL3 (its CMakeLists takes SDL3_INCLUDE_DIRS and SDL3_LIBRARIES).
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDL3_INCLUDE_DIRS "${SCFA_DEPENDENCIES_DIR}/SDL3/include")
set(SDL3_LIBRARIES SDL3-static)
add_subdirectory("${SCFA_DEPENDENCIES_DIR}/FAudio" "${CMAKE_BINARY_DIR}/deps/FAudio" EXCLUDE_FROM_ALL SYSTEM)
# FAudio is a pinned dependency: warnings from its own sources stay out of the build log, as FFmpeg's do
# on Windows (cmake/ScfaWarnings.cmake).
target_compile_options(FAudio-static PRIVATE -w)

# Lowercase spellings of POSIX stand-in headers the client includes (the file system is
# case-sensitive here, and a Windows checkout can't hold both spellings), as ScfaPosix.cmake writes
# <windows.h>.
file(WRITE "${CMAKE_BINARY_DIR}/win32-alias/shlobj.h" "#pragma once\n#include <ShlObj.h>\n")

# The Win32 window, cursor and key-state calls the UI code makes (platform/posix/win32/Windows.h).
list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/posix/Win32WindowPosix.cpp")
# The XACT engine on FAudio's FACT (issue #258).
list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/posix/XactOverFact.cpp")
# The POSIX half of the SDL3 window layer (src/platform/sdl, platform/Window.h, issues #256 and #407);
# the shell and the shared half come with the engine's sources.
list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/posix/WindowSdlPosix.cpp")
# Movie sound on an SDL3 audio stream (moho::sfd::AudioSink; DirectSoundMovieSink.cpp on Windows).
list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/posix/SdlMovieSink.cpp")
# CD3DFont's GDI text calls on FreeType.
list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/posix/GdiOverFreeType.cpp")

# DXC's Linux headers bring their own Win32 types, which clash with the POSIX <Windows.h> the
# client's files are compiled with (platform/PosixCompat.h), so the one file that includes them is
# built on its own, without scfa_sim_settings. libdxcompiler.so is loaded at run time.
add_library(scfa_client_dxc OBJECT "${PROJECT_SOURCE_DIR}/src/platform/posix/dxc/DxcGlue.cpp")
if(SCFA_PLATFORM_ANDROID) # the headers of the sources it builds DXC from (below), the same files
  set(_scfa_dxc_include "${SCFA_DEPENDENCIES_DIR}/dxc-source/include")
else()
  set(_scfa_dxc_include "${SCFA_DEPENDENCIES_DIR}/dxc-linux/include")
endif()
target_include_directories(scfa_client_dxc PRIVATE "${PROJECT_SOURCE_DIR}/src" "${_scfa_dxc_include}")
target_compile_options(scfa_client_dxc PRIVATE -pthread -Wall "SHELL:-include platform/PlatformDefines.h"
  -Wundef-prefix=SCFA_PLATFORM_ -Werror=undef-prefix)

# MSDF text (moho/render/font, issue #306): FreeType and msdfgen, built as Windows builds them
# (their recipes take SCFA_LINUX already).
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/freetype" "${CMAKE_BINARY_DIR}/deps/freetype")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/msdfgen" "${CMAKE_BINARY_DIR}/deps/msdfgen")

# The in-engine peer links (src/netlink, issue #233) on libjuice and libdatachannel, built as
# Windows builds them (their recipes take SCFA_LINUX).
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/libjuice" "${CMAKE_BINARY_DIR}/deps/libjuice")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/libdatachannel" "${CMAKE_BINARY_DIR}/deps/libdatachannel")
add_subdirectory("${PROJECT_SOURCE_DIR}/src/netlink" "${CMAKE_BINARY_DIR}/netlink")

# Textures (issue #255): DirectXTex's CPU code, as Windows builds it (cmake/deps/directxtex) minus
# its WIC codec, on DirectXMath and DirectX-Headers, with empty SAL annotations
# (src/platform/posix/sal). DirectXTex brings DirectX-Headers' Win32 adapter, which can't meet the
# POSIX <Windows.h>, so ImageCodecDirectXTex.cpp (the engine's side of it) and stb, which reads and
# writes PNG, BMP and JPG there in WIC's place, are built apart too.
set(_scfa_dxtex "${SCFA_DEPENDENCIES_DIR}/DirectXTex/DirectXTex")
set(_scfa_dx_headers "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include")
set(_scfa_imaging_includes
  "${PROJECT_SOURCE_DIR}/src/platform/posix/sal"
  "${_scfa_dxtex}"
  "${SCFA_DEPENDENCIES_DIR}/DirectXMath/Inc"
  "${_scfa_dx_headers}"
  "${_scfa_dx_headers}/directx"
  "${_scfa_dx_headers}/wsl/stubs")
add_library(scfa_directxtex_linux STATIC
  "${_scfa_dxtex}/BC.cpp"
  "${_scfa_dxtex}/BC4BC5.cpp"
  "${_scfa_dxtex}/BC6HBC7.cpp"
  "${_scfa_dxtex}/DirectXTexCompress.cpp"
  "${_scfa_dxtex}/DirectXTexConvert.cpp"
  "${_scfa_dxtex}/DirectXTexDDS.cpp"
  # DirectXTexFlipRotate.cpp is WIC's, Windows only in DirectXTex's own build; the engine doesn't use it.
  "${_scfa_dxtex}/DirectXTexHDR.cpp"
  "${_scfa_dxtex}/DirectXTexImage.cpp"
  "${_scfa_dxtex}/DirectXTexMipmaps.cpp"
  "${_scfa_dxtex}/DirectXTexMisc.cpp"
  "${_scfa_dxtex}/DirectXTexNormalMaps.cpp"
  "${_scfa_dxtex}/DirectXTexPMAlpha.cpp"
  "${_scfa_dxtex}/DirectXTexResize.cpp"
  "${_scfa_dxtex}/DirectXTexTGA.cpp"
  "${_scfa_dxtex}/DirectXTexUtil.cpp")
target_include_directories(scfa_directxtex_linux SYSTEM PUBLIC ${_scfa_imaging_includes})
# The platform macros for src/platform/posix/sal/sal.h, which DirectXTex reads.
target_compile_options(scfa_directxtex_linux PRIVATE -w -pthread "SHELL:-include ${PROJECT_SOURCE_DIR}/src/platform/PlatformDefines.h")
if(SCFA_PLATFORM_ANDROID AND SCFA_ANDROID_API_LEVEL LESS 28) # bionic declares aligned_alloc from API level 28 only
  target_compile_options(scfa_directxtex_linux PRIVATE "SHELL:-include ${PROJECT_SOURCE_DIR}/src/platform/posix/AlignedAllocPolyfill.h")
endif()

add_library(scfa_client_imaging OBJECT
  "${PROJECT_SOURCE_DIR}/src/scfa/gal/backends/common/ImageCodecDirectXTex.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/imaging/StbImage.cpp")
target_include_directories(scfa_client_imaging PRIVATE
  "${PROJECT_SOURCE_DIR}/src/platform/posix/winadapter"
  "${PROJECT_SOURCE_DIR}/src")
# A pinned header-only library: its own warnings (sprintf, deprecated on macOS) stay out of the log.
target_include_directories(scfa_client_imaging SYSTEM PRIVATE "${SCFA_DEPENDENCIES_DIR}/stb")
target_link_libraries(scfa_client_imaging PUBLIC scfa_directxtex_linux)
target_compile_options(scfa_client_imaging PRIVATE -pthread -Wall "SHELL:-include platform/PlatformDefines.h"
  -Wundef-prefix=SCFA_PLATFORM_ -Werror=undef-prefix)

# BC1 to BC3 decoded on the CPU for a Vulkan device without BC textures (BlockCompression.cpp), as Windows
# runs it in scfa_image_codec_tests: the decode alone, on the DXGI format numbers of DirectX-Headers.
add_executable(scfa_block_compression_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/image_codec/BlockCompressionTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/scfa/gal/backends/common/BlockCompression.cpp")
target_include_directories(scfa_block_compression_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
target_link_libraries(scfa_block_compression_tests PRIVATE gtest_main)
add_test(NAME block_compression COMMAND scfa_block_compression_tests)

# Movies (moho/movie/sfd): FFmpeg 7.1.3 from the dependencies/ffmpeg submodule Windows compiles.
# Its faf/ CMake build holds clang-cl configurations only, so here FFmpeg's own configure and make
# build the same components (FAF_CONFIGURE_OPTIONS in dependencies/ffmpeg/faf/generate.sh) as static
# libraries, with the pinned compiler, position-independent code for the executable, and no
# autodetection, so no library of the build machine is picked up.
include(ExternalProject)
include(ProcessorCount)
set(_scfa_ffmpeg "${SCFA_DEPENDENCIES_DIR}/ffmpeg")
if(NOT EXISTS "${_scfa_ffmpeg}/configure")
  message(FATAL_ERROR "FFmpeg sources not found in ${_scfa_ffmpeg} (git submodule update --init dependencies/ffmpeg)")
endif()
find_program(SCFA_MAKE make REQUIRED)
ProcessorCount(_scfa_ffmpeg_jobs)
if(_scfa_ffmpeg_jobs EQUAL 0)
  set(_scfa_ffmpeg_jobs 2)
endif()
if(SCFA_PLATFORM_MACOS)
  # Apple's compiler driver finds the SDK only through -isysroot (CMake passes CMAKE_OSX_SYSROOT to
  # its own targets, not to FFmpeg's configure); the same architecture and oldest macOS as the engine.
  set(_scfa_ffmpeg_sysroot "${CMAKE_OSX_SYSROOT}")
  if(NOT _scfa_ffmpeg_sysroot)
    # CMake leaves CMAKE_OSX_SYSROOT empty when the compiler finds the SDK by itself.
    execute_process(COMMAND xcrun --sdk macosx --show-sdk-path
      OUTPUT_VARIABLE _scfa_ffmpeg_sysroot OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  endif()
  set(_scfa_ffmpeg_target_flags "-isysroot ${_scfa_ffmpeg_sysroot} -arch ${CMAKE_OSX_ARCHITECTURES} -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
  set(_scfa_ffmpeg_cflags "-w ${_scfa_ffmpeg_target_flags}")
  set(_scfa_ffmpeg_ldflags "${_scfa_ffmpeg_target_flags}")
  # FFmpeg's configure also builds helper programs with a host compiler that takes no extra flags;
  # SDKROOT gives that driver the SDK too.
  set(_scfa_ffmpeg_env "${CMAKE_COMMAND}" -E env "SDKROOT=${_scfa_ffmpeg_sysroot}")
  set(_scfa_ffmpeg_cross "")
elseif(SCFA_PLATFORM_ANDROID)
  # A cross build for the NDK's target, ABI and API level (cmake/toolchains/android-common.cmake); configure's own
  # helper programs take the build host's compiler.
  set(_scfa_ffmpeg_env "")
  set(_scfa_ffmpeg_cflags "-w --target=${CMAKE_C_COMPILER_TARGET}")
  set(_scfa_ffmpeg_ldflags "--target=${CMAKE_C_COMPILER_TARGET}")
  set(_scfa_ffmpeg_cross --enable-cross-compile --target-os=android "--arch=${CMAKE_SYSTEM_PROCESSOR}")
  if(SCFA_ARCH_X64) # x86-64's inline assembly addresses FFmpeg's tables directly, which a shared library can't link
    list(APPEND _scfa_ffmpeg_cross --disable-inline-asm)
  endif()
else()
  set(_scfa_ffmpeg_env "")
  # hypot bound to the version glibc 2.34 has (see the header).
  set(_scfa_ffmpeg_cflags "-w -include ${PROJECT_SOURCE_DIR}/cmake/deps/ffmpeg-linux-glibc.h")
  set(_scfa_ffmpeg_ldflags "")
  set(_scfa_ffmpeg_cross "")
endif()
set(_scfa_ffmpeg_prefix "${CMAKE_BINARY_DIR}/deps/ffmpeg")
set(_scfa_ffmpeg_libs avformat avcodec swscale swresample avutil)
set(_scfa_ffmpeg_archives "")
foreach(_lib IN LISTS _scfa_ffmpeg_libs)
  list(APPEND _scfa_ffmpeg_archives "${_scfa_ffmpeg_prefix}/lib/lib${_lib}.a")
endforeach()
ExternalProject_Add(scfa_ffmpeg_build
  SOURCE_DIR "${_scfa_ffmpeg}"
  BINARY_DIR "${_scfa_ffmpeg_prefix}/build"
  INSTALL_DIR "${_scfa_ffmpeg_prefix}"
  DOWNLOAD_COMMAND ""
  UPDATE_COMMAND ""
  CONFIGURE_COMMAND ${_scfa_ffmpeg_env} "${_scfa_ffmpeg}/configure" --prefix=<INSTALL_DIR> ${_scfa_ffmpeg_cross}
    "--cc=${CMAKE_C_COMPILER}" "--ar=${CMAKE_AR}" "--ranlib=${CMAKE_RANLIB}" "--nm=${CMAKE_NM}"
    --enable-pic --disable-autodetect --pkg-config=false
    # -w keeps FFmpeg's own warnings out of the build log, as on Windows (cmake/ScfaWarnings.cmake).
    "--extra-cflags=${_scfa_ffmpeg_cflags}" "--extra-ldflags=${_scfa_ffmpeg_ldflags}"
    --disable-x86asm --disable-everything --disable-programs --disable-doc --disable-network
    --enable-static --disable-shared
    --enable-avcodec --enable-avformat --enable-avutil --enable-swscale --enable-swresample
    --enable-decoder=mpeg1video,mpeg2video,adpcm_adx,mp1,mp2,mp3
    --enable-parser=mpegvideo,mpegaudio,adx
    --enable-demuxer=mpegps,mpegvideo,adx,mp3
    --enable-protocol=file
  BUILD_COMMAND ${_scfa_ffmpeg_env} "${SCFA_MAKE}" -j${_scfa_ffmpeg_jobs}
  INSTALL_COMMAND ${_scfa_ffmpeg_env} "${SCFA_MAKE}" install-headers install-libs
  BUILD_BYPRODUCTS ${_scfa_ffmpeg_archives})
file(MAKE_DIRECTORY "${_scfa_ffmpeg_prefix}/include")
add_library(scfa_ffmpeg INTERFACE)
foreach(_lib IN LISTS _scfa_ffmpeg_libs)
  add_library(scfa_ffmpeg_${_lib} STATIC IMPORTED)
  set_target_properties(scfa_ffmpeg_${_lib} PROPERTIES IMPORTED_LOCATION "${_scfa_ffmpeg_prefix}/lib/lib${_lib}.a")
  add_dependencies(scfa_ffmpeg_${_lib} scfa_ffmpeg_build)
  target_link_libraries(scfa_ffmpeg INTERFACE scfa_ffmpeg_${_lib})
endforeach()
target_include_directories(scfa_ffmpeg SYSTEM INTERFACE "${_scfa_ffmpeg_prefix}/include")
target_link_libraries(scfa_ffmpeg INTERFACE m)

# What a failed call a Vulkan frame stands on leads to (VulkanFrameFailure.h), as Windows runs it
# (tests/vulkan): header-only, on the Vulkan headers alone.
add_executable(scfa_vulkan_frame_failure_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/FrameFailureTests.cpp")
target_include_directories(scfa_vulkan_frame_failure_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include")
target_link_libraries(scfa_vulkan_frame_failure_tests PRIVATE gtest_main)
add_test(NAME vulkan_frame_failure COMMAND scfa_vulkan_frame_failure_tests)

add_library(scfa_client_objs OBJECT ${_scfa_client_files})
if(SCFA_PLATFORM_MACOS) # APFS is case-insensitive: <windows.h> finds the stand-in Windows.h
  # scfa/gal/backends/common/ImageCodec.h spells <windows.h> for scfa_client_imaging, where DirectX-Headers'
  # adapter is that lowercase file; here it meets platform/posix/win32/Windows.h. Linux's case-sensitive
  # build still turns a wrong spelling into an error.
  target_compile_options(scfa_client_objs PRIVATE -Wno-nonportable-include-path)
endif()
# The application shell's event tables cast their handlers as the 2.4 window library's did; the
# same per-source exception as the Windows build (cmake/ScfaWarnings.cmake, src/CMakeLists.txt).
foreach(_src IN LISTS SCFA_SHELL_EVENT_TABLE_SOURCES)
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/${_src}" TARGET_DIRECTORY scfa_client_objs
    APPEND PROPERTY COMPILE_OPTIONS ${SCFA_SHELL_EVENT_TABLE_OPTIONS})
endforeach()
add_dependencies(scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_ffmpeg_build)
# The in-game launcher's FAF sign-in and lobby (moho/app/OnlineLauncher.cpp; scfa_online, cmake/ScfaPosix.cmake).
target_link_libraries(scfa_client_objs PUBLIC scfa_online scfa_update)
target_link_libraries(scfa_client_objs PUBLIC scfa_sim_settings zlib123 scfa_monocypher scfa_zstd
  FAudio-static SDL3::SDL3-static scfa_imgui_sdl  # FAudio names its static target FAudio-static, with no alias
  scfa_freetype scfa_msdfgen scfa_ffmpeg scfa_netlink)
target_include_directories(scfa_client_objs PRIVATE
  "${SCFA_DEPENDENCIES_DIR}/vulkan/include"
  "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
if(SCFA_PLATFORM_ANDROID) # the activity's surface, an ANativeWindow (scfa/gal/backends/vulkan/VulkanSurface.cpp)
  target_link_libraries(scfa_client_objs PUBLIC android)
endif()

# The mouse buttons each queued SDL event carries (src/platform/sdl/MouseButtonState.h), as Windows runs it
# (tests/shell): header-only, no window.
add_executable(scfa_mouse_button_state_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/MouseButtonStateTests.cpp")
target_include_directories(scfa_mouse_button_state_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_mouse_button_state_tests PRIVATE SDL3::Headers gtest_main)
set_target_properties(scfa_mouse_button_state_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME mouse_button_state COMMAND scfa_mouse_button_state_tests)
set_tests_properties(mouse_button_state PROPERTIES LABELS "Shell")

# What the Vulkan backend checks against a device's limits (VulkanLimits.h), as Windows runs it
# (tests/vulkan): header-only, on the Vulkan headers alone.
add_executable(scfa_vulkan_limits_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/LimitsTests.cpp")
target_include_directories(scfa_vulkan_limits_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include")
target_link_libraries(scfa_vulkan_limits_tests PRIVATE gtest_main)
add_test(NAME vulkan_limits COMMAND scfa_vulkan_limits_tests)

# The Linux client executable (issue #256): its entry point (src/platform/posix/ClientMainPosix.cpp,
# WinMain's place), the client objects and the simulation. Not built by default until it links;
# `--target scfa_client` lists what is still unresolved.
if(SCFA_PLATFORM_ANDROID)
  # On Android a shared library, libscfa_client.so: SDL's activity (org.libsdl.app.SDLActivity) loads it into the
  # app's process and calls its entry point, SDL_main, on a thread of its own.
  add_library(scfa_client SHARED EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/src/platform/posix/ClientMainPosix.cpp")
else()
  add_executable(scfa_client EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/src/platform/posix/ClientMainPosix.cpp")
endif()
# The replay player, as the Windows game has it (src/CMakeLists.txt): the replay viewer starts this
# program again with `/replaykeyframes` to prepare keyframes ahead, with no window
# (moho/sim/ReplayTimeline.cpp). headless/sources.cmake without headless's own entry point.
include("${PROJECT_SOURCE_DIR}/src/headless/sources.cmake")
foreach(_src IN LISTS SCFA_HEADLESS_SOURCES)
  if(NOT _src STREQUAL "headless/HeadlessEntry.cpp")
    target_sources(scfa_client PRIVATE "${PROJECT_SOURCE_DIR}/src/${_src}")
  endif()
endforeach()
target_sources(scfa_client PRIVATE "${PROJECT_SOURCE_DIR}/src/headless/GameEntry.cpp")
# The simulation's objects first: their static initializers run in link order, and the client's
# register factories for the sim's reflected types (SBatchTextureDataFactory.cpp looks up
# SBatchTextureData, whose type info scfa_sim registers). The sim's never need the client's, as
# headless links scfa_sim alone.
target_link_libraries(scfa_client PRIVATE scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux)
target_link_options(scfa_client PRIVATE ${SCFA_LINK_ALL_ERRORS})

if(SCFA_PLATFORM_ANDROID)
  # The setup page's import of Forged Alliance's files from a zip, rar, 7z or tar (src/update/FaArchiveAndroid.cpp):
  # libarchive with XZ Utils' decoders for 7z's LZMA, in a library of its own, libscfa_import.so, which the page loads
  # without the game's. The app packs both, so building scfa_client builds it too (android-client.yml, the app's build).
  add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/xz" "${CMAKE_BINARY_DIR}/deps/xz" EXCLUDE_FROM_ALL)
  add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/libarchive" "${CMAKE_BINARY_DIR}/deps/libarchive" EXCLUDE_FROM_ALL)
  add_library(scfa_import SHARED EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/src/update/FaArchiveAndroid.cpp"
    "${PROJECT_SOURCE_DIR}/src/update/FaArchive.cpp" "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp")
  target_include_directories(scfa_import PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_import PRIVATE scfa_archive scfa_codegen)
  # Only its Java entry point shows: its own copy of libc++, libarchive's and liblzma's names stay inside, where the
  # game's library, in the same process once a game starts, can't bind to them.
  set_target_properties(scfa_import PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  target_link_options(scfa_import PRIVATE -Wl,--exclude-libs,ALL ${SCFA_LINK_ALL_ERRORS})
  add_dependencies(scfa_client scfa_import)
endif()

# Whether the POSIX SetFocus raises a window and records it (src/platform/sdl/SetFocusRaise.h, issue #594): the Win32
# shim's window calls, no window.
add_executable(scfa_set_focus_raise_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/SetFocusRaiseTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/Win32WindowPosix.cpp")
target_link_libraries(scfa_set_focus_raise_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_set_focus_raise_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME set_focus_raise COMMAND scfa_set_focus_raise_tests)
set_tests_properties(set_focus_raise PROPERTIES LABELS "Shell")

# A unit's command queue as the UI reads it while a game server releases commands (tests/sim, as Windows runs it):
# the client's own objects, so CI's Linux job runs it. The headless sources and their replay entry stay out.
add_executable(scfa_user_command_queue_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/UserCommandQueueTests.cpp")
target_include_directories(scfa_user_command_queue_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_user_command_queue_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
add_test(NAME user_command_queue COMMAND scfa_user_command_queue_tests)
# Script sound handles whose cue has finished (tests/audio, as Windows runs it in scfa_audio_tests): the
# client's sound manager, so CI's Linux job runs it.
add_executable(scfa_script_sound_reap_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/audio/ScriptSoundReapTests.cpp")
target_include_directories(scfa_script_sound_reap_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_script_sound_reap_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_script_sound_reap_tests PROPERTIES FOLDER "Tests/Audio")
add_test(NAME script_sound_reap COMMAND scfa_script_sound_reap_tests)
set_tests_properties(script_sound_reap PROPERTIES LABELS "Audio")
# The wave simulation's patch of the detailed water on the shipped water_hd.fx (tests/water, as Windows runs it):
# the client's water objects, so CI's Linux job runs it.
add_executable(scfa_water_detail_patch_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/water/WaterDetailPatchTests.cpp")
target_include_directories(scfa_water_detail_patch_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(scfa_water_detail_patch_tests PRIVATE
  SCFA_WATER_HD_FX="${PROJECT_SOURCE_DIR}/data/scfa/effects/water_hd.fx")
target_link_libraries(scfa_water_detail_patch_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_water_detail_patch_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME water_detail_patch COMMAND scfa_water_detail_patch_tests)
set_tests_properties(water_detail_patch PROPERTIES LABELS "Render")
# The engine's own Lua hooks and effects, which the engine mounts from the `scfa` folder next to
# the executable at /scfa, replaced on every build as the Windows build does (src/CMakeLists.txt).
add_custom_command(TARGET scfa_client POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:scfa_client>/scfa"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/data/scfa"
          "$<TARGET_FILE_DIR:scfa_client>/scfa"
  VERBATIM)
# scfa-lua.nx2, FAF UI Lua that scfa-re ships until FAF releases it (cmake/ScfaLuaArchive.cmake).
include("${PROJECT_SOURCE_DIR}/cmake/ScfaLuaArchive.cmake")
scfa_stage_fa_lua_archive(scfa_client "${CMAKE_CURRENT_BINARY_DIR}")
# scfa-ui.nx2, the textures of the engine's own interface (cmake/ScfaUiTextures.cmake).
include("${PROJECT_SOURCE_DIR}/cmake/ScfaUiTextures.cmake")
scfa_stage_ui_archive(scfa_client "${CMAKE_CURRENT_BINARY_DIR}")
if(SCFA_PLATFORM_MACOS OR SCFA_PLATFORM_ANDROID) # no build of DXC ships for either
  # The shader compiler: DXC v1.9.2609 (cmake/ScfaDependencies.cmake, dxc-source) built with DXC's own
  # settings (cmake/caches/PredefinedParams.cmake: SPIR-V on, no LLVM targets), the dxcompiler library
  # alone. About four minutes on six cores, once per build tree.
  set(_scfa_dxc_prefix "${CMAKE_BINARY_DIR}/deps/dxc")
  set(_scfa_dxc_options
    -C "${SCFA_DEPENDENCIES_DIR}/dxc-source/cmake/caches/PredefinedParams.cmake"
    -DCMAKE_BUILD_TYPE=Release
    "-DDXC_SPIRV_HEADERS_DIR=${SCFA_DEPENDENCIES_DIR}/dxc-spirv-headers"
    "-DDXC_SPIRV_TOOLS_DIR=${SCFA_DEPENDENCIES_DIR}/dxc-spirv-tools"
    "-DDIRECTX_HEADER_INCLUDE_DIR=${SCFA_DEPENDENCIES_DIR}/dxc-directx-headers/include"
    -DLLVM_ENABLE_ASSERTIONS=OFF -DSPIRV_BUILD_TESTS=OFF -DSPIRV_SKIP_TESTS=ON -DHLSL_INCLUDE_TESTS=OFF
    -DLLVM_INCLUDE_TESTS=OFF -DCLANG_INCLUDE_TESTS=OFF
    # DXC is a pinned dependency: its own warnings stay out of the build log, as FFmpeg's do.
    -DCMAKE_CXX_FLAGS=-w -DCMAKE_C_FLAGS=-w)
endif()
if(SCFA_PLATFORM_MACOS) # MoltenVK and a source-built DXC: neither ships for macOS
  # DXC for this architecture and oldest macOS, which DxcGlue.cpp loads from beside the executable.
  ExternalProject_Add(scfa_dxc_build
    SOURCE_DIR "${SCFA_DEPENDENCIES_DIR}/dxc-source"
    BINARY_DIR "${_scfa_dxc_prefix}/build"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS ${_scfa_dxc_options}
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
      "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
      "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target dxcompiler -j${_scfa_ffmpeg_jobs}
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${_scfa_dxc_prefix}/build/lib/libdxcompiler.dylib")
  add_dependencies(scfa_client scfa_dxc_build)
  # Vulkan on macOS: MoltenVK next to the executable (scfa/gal/backends/vulkan/VulkanLoader.cpp), and DXC.
  add_custom_command(TARGET scfa_client POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${SCFA_DEPENDENCIES_DIR}/MoltenVK/MoltenVK/dynamic/dylib/macOS/libMoltenVK.dylib"
      "${_scfa_dxc_prefix}/build/lib/libdxcompiler.dylib"
      "$<TARGET_FILE_DIR:scfa_client>"
    VERBATIM)
elseif(SCFA_PLATFORM_ANDROID) # a source-built DXC, cross-built: none ships for Android
  # The sources hold no repository of their own (the one around them is this one): the release's version and its
  # generated sources as released. What DXC's generators write stays unformatted: a clang-format on the build
  # machine would read this repository's .clang-format, which an older one refuses, and stop the build.
  list(APPEND _scfa_dxc_options -DLLVM_APPEND_VC_REV=OFF -DHLSL_ENABLE_FIXED_VER=ON
    -DHLSL_DISABLE_SOURCE_GENERATION=ON -DCLANG_FORMAT_EXE=)
  # DXC's build runs its table generators, so a cross build takes them from a build for the build machine, as
  # DXC's own ARM64 builds do (utils/hct/hctbuild.cmd: LLVM_TABLEGEN, CLANG_TABLEGEN). No toolchain file there:
  # the build machine's own compiler.
  set(_scfa_dxc_host "${_scfa_dxc_prefix}/host")
  ExternalProject_Add(scfa_dxc_tablegen
    SOURCE_DIR "${SCFA_DEPENDENCIES_DIR}/dxc-source"
    BINARY_DIR "${_scfa_dxc_host}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS ${_scfa_dxc_options} -DENABLE_SPIRV_CODEGEN=OFF
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target llvm-tblgen clang-tblgen -j${_scfa_ffmpeg_jobs}
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${_scfa_dxc_host}/bin/llvm-tblgen" "${_scfa_dxc_host}/bin/clang-tblgen")
  # DXC for the device with this build's toolchain (the NDK, the ABI, the API level and the C++ library). The
  # library exports what dxcompiler.dll does (DXCompiler.def: DxcCreateInstance, DxcCreateInstance2); the static
  # libraries' symbols, the C++ library's among them, stay its own. The app packages it beside the client, where
  # DxcGlue.cpp finds it on the library path.
  ExternalProject_Add(scfa_dxc_build
    SOURCE_DIR "${SCFA_DEPENDENCIES_DIR}/dxc-source"
    BINARY_DIR "${_scfa_dxc_prefix}/build"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS ${_scfa_dxc_options}
      "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}" "-DSCFA_ANDROID_NDK=${SCFA_ANDROID_NDK}"
      "-DSCFA_ANDROID_ALLOW_UNPINNED_NDK=${SCFA_ANDROID_ALLOW_UNPINNED_NDK}"
      # The build machine's table generators: DXC's cross build doesn't configure a native build of its own.
      "-DLLVM_NATIVE_BUILD=${_scfa_dxc_host}"
      "-DLLVM_TABLEGEN=${_scfa_dxc_host}/bin/llvm-tblgen" "-DCLANG_TABLEGEN=${_scfa_dxc_host}/bin/clang-tblgen"
      -DCMAKE_SHARED_LINKER_FLAGS=-Wl,--exclude-libs,ALL
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target dxcompiler -j${_scfa_ffmpeg_jobs}
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${_scfa_dxc_prefix}/build/lib/libdxcompiler.so"
    DEPENDS scfa_dxc_tablegen)
  add_dependencies(scfa_client scfa_dxc_build)
  add_custom_command(TARGET scfa_client POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_scfa_dxc_prefix}/build/lib/libdxcompiler.so"
      "$<TARGET_FILE_DIR:scfa_client>"
    VERBATIM)
endif()

# What a Vulkan swap chain is made with on a surface (VulkanSwapChain.h), as Windows runs it (tests/vulkan):
# header-only, on the Vulkan headers alone.
add_executable(scfa_vulkan_swapchain_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/SwapChainTests.cpp")
target_include_directories(scfa_vulkan_swapchain_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include")
target_link_libraries(scfa_vulkan_swapchain_tests PRIVATE gtest_main)
add_test(NAME vulkan_swap_chain COMMAND scfa_vulkan_swapchain_tests)

# What stands in for Vulkan 1.3 on an older device (Vulkan11.h), which Android takes (tests/vulkan): Vulkan11.cpp over
# a table of noting functions, with the Win32 stand-ins VulkanLoader.h includes and the DXGI numbers VulkanCore.h does.
add_executable(scfa_vulkan_11_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/Vulkan11Tests.cpp"
  "${PROJECT_SOURCE_DIR}/src/scfa/gal/backends/vulkan/Vulkan11.cpp")
target_include_directories(scfa_vulkan_11_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/win32" "${CMAKE_BINARY_DIR}/win32-alias"
  "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
target_link_libraries(scfa_vulkan_11_tests PRIVATE gtest_main)
add_test(NAME vulkan_11 COMMAND scfa_vulkan_11_tests)

# A developer window takes its owner only when shown (src/platform/sdl/ToolWindow.cpp, issue #593); it makes real
# windows, so it skips where the window system can't start.
add_executable(scfa_tool_window_owner_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/ToolWindowOwnerTests.cpp")
target_include_directories(scfa_tool_window_owner_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_tool_window_owner_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_tool_window_owner_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME tool_window_owner COMMAND scfa_tool_window_owner_tests)
set_tests_properties(tool_window_owner PROPERTIES LABELS "Shell")
