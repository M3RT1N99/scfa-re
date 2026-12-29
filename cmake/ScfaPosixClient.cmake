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
  # The loads through d3dx11_43.dll, which only Windows has.
  "^scfa/gal/backends/common/D3dx11Texture\\.cpp$"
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
# Also FFmpeg, whose configure script must be there before the movie build below is added, and the submodule with the Vulkan
# headers that the renderer compiles against.
# Microsoft ships its shader compiler for Linux on x86-64 alone: for every other system here it is built from its source.
if(SCFA_PLATFORM_LINUX AND NOT SCFA_PLATFORM_ANDROID AND SCFA_ARCH_X64)
  set(_scfa_dxc_from_source OFF)
else()
  set(_scfa_dxc_from_source ON)
endif()
if(SCFA_FETCH_DEPENDENCIES)
  set(SCFA_DEPENDENCIES_ONLY DirectX-Headers SDL3 FAudio DirectXTex DirectXMath stb freetype msdfgen lunasvg
    meshoptimizer libjuice libdatachannel usrsctp plog mbedtls imgui vulkan ffmpeg exo2)
  if(_scfa_dxc_from_source) # its headers too
    list(APPEND SCFA_DEPENDENCIES_ONLY dxc-source dxc-spirv-headers dxc-spirv-tools dxc-directx-headers)
  else()
    list(APPEND SCFA_DEPENDENCIES_ONLY dxc-linux)
  endif()
  if(SCFA_PLATFORM_MACOS) # MoltenVK, Vulkan over Metal
    list(APPEND SCFA_DEPENDENCIES_ONLY MoltenVK)
  elseif(SCFA_PLATFORM_ANDROID)
    # The setup page's import of Forged Alliance's files from an archive (scfa_import below).
    list(APPEND SCFA_DEPENDENCIES_ONLY libarchive xz)
  endif()
  include(ScfaDependencies)
endif()
# The licences that the package holds.
include(ScfaLicences)
if(SCFA_PLATFORM_MACOS)
  scfa_write_licences(macos)
elseif(SCFA_PLATFORM_ANDROID)
  scfa_write_licences(android)
else()
  scfa_write_licences(linux-${SCFA_TARGET_ARCH})
endif()

# SDL3, static. Its X11, Wayland, audio and input backends load their system libraries at run time.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
include(ScfaKnownChecks) # its checks are most of the time of a first configure
if(SCFA_PLATFORM_MACOS)
  enable_language(OBJC) # SDL3 does the same, but the compiler of its checks has to be known before
endif()
scfa_load_checks("${SCFA_DEPENDENCIES_DIR}/SDL3")
add_subdirectory("${SCFA_DEPENDENCIES_DIR}/SDL3" "${CMAKE_BINARY_DIR}/deps/SDL3" EXCLUDE_FROM_ALL SYSTEM)
scfa_keep_checks("${SCFA_DEPENDENCIES_DIR}/SDL3")

# Dear ImGui with its SDL3 backends, for the developer windows (src/platform/sdl/ToolWindow.cpp).
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/imgui" "${CMAKE_BINARY_DIR}/deps/imgui")

# FAudio, static, over that SDL3 (its CMakeLists takes SDL3_INCLUDE_DIRS and SDL3_LIBRARIES).
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDL3_INCLUDE_DIRS "${SCFA_DEPENDENCIES_DIR}/SDL3/include")
set(SDL3_LIBRARIES SDL3-static)
add_subdirectory("${SCFA_DEPENDENCIES_DIR}/FAudio" "${CMAKE_BINARY_DIR}/deps/FAudio" EXCLUDE_FROM_ALL SYSTEM)
# FAudio is a pinned dependency: warnings from its own sources stay out of the build log, as FFmpeg's do.
target_compile_options(FAudio-static PRIVATE -w)

# Lowercase spellings of POSIX stand-in headers the client includes (the file system is
# case-sensitive here, and a Windows checkout can't hold both spellings), as ScfaPosix.cmake writes
# <windows.h>.
file(WRITE "${CMAKE_BINARY_DIR}/win32-alias/shlobj.h" "#pragma once\n#include <ShlObj.h>\n")

# The Win32 window, cursor and key-state calls the UI code makes (platform/posix/win32/Windows.h).
list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/posix/Win32WindowPosix.cpp")
# How busy the computer is (platform/Processors.h): the adapter of this system alone. Android has the Linux kernel, so
# the same one. Windows has its own in src/sources.cmake.
if(APPLE)
  list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/macos/ProcessorsMacos.cpp")
else()
  list(APPEND _scfa_client_files "${PROJECT_SOURCE_DIR}/src/platform/linux/ProcessorsLinux.cpp")
endif()
# What each system gives a game while a match runs (src/platform/speed/Speed.h).
if(SCFA_PLATFORM_MACOS)
  set(_scfa_speed_files "${PROJECT_SOURCE_DIR}/src/platform/macos/SpeedMacos.cpp")
elseif(SCFA_PLATFORM_ANDROID)
  set(_scfa_speed_files "${PROJECT_SOURCE_DIR}/src/platform/android/SpeedAndroid.cpp")
else()
  set(_scfa_speed_files "${PROJECT_SOURCE_DIR}/src/platform/linux/SpeedLinux.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/linux/SystemBus.cpp")
endif()
list(APPEND _scfa_client_files ${_scfa_speed_files})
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
if(_scfa_dxc_from_source) # the headers of the sources DXC is built from (below), the same files
  set(_scfa_dxc_include "${SCFA_DEPENDENCIES_DIR}/dxc-source/include")
else()
  set(_scfa_dxc_include "${SCFA_DEPENDENCIES_DIR}/dxc-linux/include")
endif()
target_include_directories(scfa_client_dxc PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_include_directories(scfa_client_dxc SYSTEM PRIVATE "${_scfa_dxc_include}")
target_compile_options(scfa_client_dxc PRIVATE -pthread "SHELL:-include platform/PlatformDefines.h")
scfa_ours(scfa_client_dxc)

# MSDF text (moho/render/font, issue #306): FreeType and msdfgen, built as Windows builds them
# (their recipes take SCFA_LINUX already).
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/freetype" "${CMAKE_BINARY_DIR}/deps/freetype")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/msdfgen" "${CMAKE_BINARY_DIR}/deps/msdfgen")
# The interface's vector panels (moho/ui/UiArt.cpp): lunasvg with its plutovg.
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/lunasvg" "${CMAKE_BINARY_DIR}/deps/lunasvg")

# What the client asks of the system while a match runs: the rule and its keeper, and on Linux the system's services
# with a stand-in for the library of GameMode. With LD_LIBRARY_PATH on the folder of the real one, the same program asks
# the real daemon.
add_executable(scfa_speed_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/speed/SpeedKeeperTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/speed/SpeedKeeper.cpp")
target_include_directories(scfa_speed_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_speed_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_speed_tests PRIVATE scfa_codegen gtest_main)
if(SCFA_PLATFORM_LINUX AND NOT SCFA_PLATFORM_ANDROID) # GameMode
  target_sources(scfa_speed_tests PRIVATE ${_scfa_speed_files} "${PROJECT_SOURCE_DIR}/tests/speed/SpeedLinuxTests.cpp")
  add_library(scfa_stand_in_game_mode SHARED EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/speed/StandInGameMode.cpp")
  target_link_libraries(scfa_stand_in_game_mode PRIVATE scfa_codegen)
  set_target_properties(scfa_stand_in_game_mode PROPERTIES OUTPUT_NAME gamemode SUFFIX ".so.0" FOLDER "Tests/Platform"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/stand-in-game-mode")
  add_dependencies(scfa_speed_tests scfa_stand_in_game_mode)
  target_link_libraries(scfa_speed_tests PRIVATE ${CMAKE_DL_LIBS})
  target_link_options(scfa_speed_tests PRIVATE "LINKER:--enable-new-dtags"
    "LINKER:-rpath,${CMAKE_CURRENT_BINARY_DIR}/tests/stand-in-game-mode")
endif()
set_target_properties(scfa_speed_tests PROPERTIES FOLDER "Tests/Platform")
add_test(NAME speed COMMAND scfa_speed_tests)
set_tests_properties(speed PROPERTIES LABELS "Platform")
# Coarser triangle lists for models (moho/mesh/MeshAutoLod.cpp).
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/meshoptimizer" "${CMAKE_BINARY_DIR}/deps/meshoptimizer")
# Its tests (pictures, the glass behind panels), built from the two sources they cover; the Linux client job runs them
# through scfa_tests and ctest, the only CI job that does.
add_executable(scfa_ui_art_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/ui/UiArtTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiArt.cpp" "${PROJECT_SOURCE_DIR}/src/moho/ui/UiArtSvg.cpp")
target_include_directories(scfa_ui_art_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_ui_art_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_ui_art_tests PRIVATE scfa_lunasvg scfa_zlib gtest_main)
add_test(NAME ui_art COMMAND scfa_ui_art_tests)
# The coarser triangle lists (moho/mesh/MeshAutoLod.h), from the two sources they cover and what gives way.
add_executable(scfa_mesh_auto_lod_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/mesh/MeshAutoLodTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/mesh/FarTreeTests.cpp" "${PROJECT_SOURCE_DIR}/src/moho/mesh/FarTreeChoice.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/mesh/MeshAutoLod.cpp" "${PROJECT_SOURCE_DIR}/src/moho/mesh/MeshBatchKey.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/GiveWay.cpp")
target_include_directories(scfa_mesh_auto_lod_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_mesh_auto_lod_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_mesh_auto_lod_tests PRIVATE scfa_meshoptimizer gtest_main)
add_test(NAME mesh_auto_lod COMMAND scfa_mesh_auto_lod_tests)
# The mesh.fx patch for the bone palette texture (moho/mesh/MeshBoneEffectPatch.h): pure text.
add_executable(scfa_mesh_bone_patch_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/mesh/MeshBoneEffectPatchTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/mesh/MeshBoneEffectPatch.cpp")
target_include_directories(scfa_mesh_bone_patch_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_mesh_bone_patch_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_mesh_bone_patch_tests PRIVATE gtest_main)
add_test(NAME mesh_bone_patch COMMAND scfa_mesh_bone_patch_tests)
# Whether a unit's texture says where its team colour goes (moho/mesh/TeamColourMask.h): pure bytes.
add_executable(scfa_team_colour_mask_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/mesh/TeamColourMaskTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/mesh/TeamColourMask.cpp")
target_include_directories(scfa_team_colour_mask_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_team_colour_mask_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_team_colour_mask_tests PRIVATE gtest_main)
add_test(NAME team_colour_mask COMMAND scfa_team_colour_mask_tests)

# The glyphs of the interface's text, their fit to whole rows and their cache checks.
# The program has a main of its own, which takes another font file.
add_executable(scfa_msdf_cook_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/font/MsdfFontCookTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/font/MsdfFontCheck.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/font/MsdfFontCook.cpp")
target_include_directories(scfa_msdf_cook_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_msdf_cook_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
include(ScfaUiFonts)
target_compile_definitions(scfa_msdf_cook_tests PRIVATE
  SCFA_MSDF_TEST_FONT="${SCFA_DEPENDENCIES_DIR}/exo2/${SCFA_UI_FONT_TEXT}")
target_link_libraries(scfa_msdf_cook_tests PRIVATE scfa_freetype scfa_msdfgen scfa_zstd gtest)
add_test(NAME msdf_font_cook COMMAND scfa_msdf_cook_tests)
# The font file that the stand-in for GDI takes for a name (platform/posix/GdiOverFreeType.cpp).
add_executable(scfa_gdi_font_names_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/font/GdiFontNamesTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/GdiOverFreeType.cpp")
target_include_directories(scfa_gdi_font_names_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src/platform/posix/win32" "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_gdi_font_names_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_compile_definitions(scfa_gdi_font_names_tests PRIVATE
  SCFA_TEST_FONT="${SCFA_DEPENDENCIES_DIR}/exo2/${SCFA_UI_FONT_TEXT}")
target_link_libraries(scfa_gdi_font_names_tests PRIVATE scfa_freetype gtest_main)
add_test(NAME gdi_font_names COMMAND scfa_gdi_font_names_tests)
# The geometry debug view's panel text (moho/render/GeometryDebug.h): pure text.
add_executable(scfa_geometry_debug_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/render/GeometryDebugTextTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/GeometryDebugText.cpp")
target_include_directories(scfa_geometry_debug_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_geometry_debug_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_geometry_debug_tests PRIVATE gtest_main)
add_test(NAME geometry_debug_text COMMAND scfa_geometry_debug_tests)
# The performance panel's numbers and words (moho/render/PerformanceReading.h), the history behind its Network tab
# (moho/render/PerformanceNetwork.h), its reading as JSON (moho/render/PerformanceJson.h) and what a closed panel costs
# (moho/render/PerformanceHooks.h, whose tests stand counters in the place of PerformancePanel.cpp, which no test links):
# no engine objects. The processor kinds come from this system's adapter alone, as in tests/CMakeLists.txt.
if(APPLE)
  set(_scfa_panel_processors macos/ProcessorsMacos.cpp)
else()
  set(_scfa_panel_processors linux/ProcessorsLinux.cpp)
endif()
list(TRANSFORM _scfa_panel_processors PREPEND "${PROJECT_SOURCE_DIR}/src/platform/")
add_executable(scfa_performance_reading_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/render/PerformanceReadingTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/FrameTimesTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/PerformanceNetworkTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/PerformanceHooksTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/PerformanceJsonTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/DisplayedFramesTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/PerformanceWordsTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/PerformancePlaceTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/render/FrameLimitTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/PerformanceReading.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/PerformanceWords.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/PerformanceNetwork.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/PerformanceJson.cpp"
  "${PROJECT_SOURCE_DIR}/src/netlink/Json.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/Processors.cpp" ${_scfa_panel_processors})
target_include_directories(scfa_performance_reading_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_performance_reading_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_compile_definitions(scfa_performance_reading_tests PRIVATE SCFA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(scfa_performance_reading_tests PRIVATE gtest_main)
add_test(NAME performance_reading COMMAND scfa_performance_reading_tests)
# The interface's vector shapes (moho/ui/UiShape.h): their arithmetic alone, as the GPU repeats it; when the busy
# spinner shows (moho/ui/UiBusy.h); which units show bars (moho/ui/UnitBars.h); and the list of interface images
# prefetched while a game loads (moho/render/textures/UiTexturePrefetch.h); the range rings' grid
# (moho/render/RangeField.h); and the draw passes' kept blocks (moho/ui/UiKeptBlocks.h).
add_executable(scfa_ui_shape_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/ui/UiShapeTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiShape.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiVecPackTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiVecPack.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiRasterCacheTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiVecSvg.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiVecSvgTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiVecLuaPictures.cpp" "${PROJECT_SOURCE_DIR}/src/moho/ui/UiVecRaster.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiRasterCache.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiBusyTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiBusy.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiTexturePrefetchTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/textures/UiTexturePrefetchList.cpp"
  "${PROJECT_SOURCE_DIR}/tests/ui/UnitBarsTests.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/RangeFieldTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/RangeField.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiKeptBlocksTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiKeptBlocks.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiQuietFramesTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiQuietFrames.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiFrameListTests.cpp")
target_include_directories(scfa_ui_shape_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_ui_shape_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_ui_shape_tests PRIVATE gtest_main)
add_test(NAME ui_shape COMMAND scfa_ui_shape_tests)
# The tables Lua passes to Bitmap:SetShapes and Control:Transition, the transitions' easing curves, and when a set of
# a layout value changes nothing (moho/ui/UiLazyVar.h), read with the Lua VM from scfa_sim.
add_executable(scfa_ui_lua_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/ui/UiTransitionTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/ui/TypedLetterTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/ui/UiShapeLuaTests.cpp" "${PROJECT_SOURCE_DIR}/src/moho/ui/UiTransitionSpec.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiShapeLua.cpp" "${PROJECT_SOURCE_DIR}/tests/ui/UiLazyVarTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiLazyVar.cpp")
target_link_libraries(scfa_ui_lua_tests PRIVATE scfa_sim gtest_main)
add_test(NAME ui_lua COMMAND scfa_ui_lua_tests)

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
target_compile_options(scfa_client_imaging PRIVATE -pthread "SHELL:-include platform/PlatformDefines.h")
scfa_ours(scfa_client_imaging)

# BC1 to BC3 decoded on the CPU for a Vulkan device without BC textures (BlockCompression.cpp), as Windows
# runs it in scfa_image_codec_tests: the decode alone, on the DXGI format numbers of DirectX-Headers.
add_executable(scfa_block_compression_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/image_codec/BlockCompressionTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/scfa/gal/backends/common/BlockCompression.cpp")
target_include_directories(scfa_block_compression_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
target_link_libraries(scfa_block_compression_tests PRIVATE gtest_main)
add_test(NAME block_compression COMMAND scfa_block_compression_tests)

# Movies (moho/movie/sfd): the FFmpeg and the parts of it that Windows compiles too (cmake/deps/ffmpeg/Options.cmake). Here
# its own configure and make build them as static libraries, with the pinned compiler and position-independent code for the
# executable.
include("${PROJECT_SOURCE_DIR}/cmake/deps/ffmpeg/Options.cmake")
include(ExternalProject)
include(ProcessorCount)
include(ScfaBuildOnce)
ProcessorCount(_scfa_external_jobs)
if(_scfa_external_jobs EQUAL 0)
  set(_scfa_external_jobs 2)
endif()
if(SCFA_PLATFORM_MACOS)
  # FFmpeg and DXC take minutes, so a user's checkouts make them once (cmake/ScfaBuildOnce.cmake). They get the compiler
  # of this build and the system's tools, nothing else of the user's PATH, and all that decides what those do is in the
  # digest.
  set(_scfa_macos_sdk "${CMAKE_OSX_SYSROOT}")
  if(NOT _scfa_macos_sdk)
    # Empty in a build folder that was configured without the value of the toolchain file. The same SDK then.
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=SDKROOT xcrun --show-sdk-path
      OUTPUT_VARIABLE _scfa_macos_sdk OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  endif()
  execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir # its own headers
    OUTPUT_VARIABLE _scfa_macos_resources OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  set(_scfa_macos_environment PATH=/usr/bin:/bin:/usr/sbin:/sbin LC_ALL=C
    "SDKROOT=${_scfa_macos_sdk}" # for helper programs that are compiled without the options below
    ZERO_AR_DATE=1) # Apple's ar and ranlib otherwise write the time into a library
  if(DEFINED ENV{DEVELOPER_DIR}) # the Xcode of the compiler where another one is active (cmake/ScfaXcode.cmake)
    list(APPEND _scfa_macos_environment "DEVELOPER_DIR=$ENV{DEVELOPER_DIR}")
  endif()
  # The SDK, a gigabyte, by the two files that name its version and its build: its path can stay when Xcode updates it.
  set(_scfa_macos_tools "${CMAKE_C_COMPILER}" "${_scfa_macos_resources}" "${CMAKE_AR}" "${CMAKE_RANLIB}" "${CMAKE_NM}"
    "${_scfa_macos_sdk}/SDKSettings.json" "${_scfa_macos_sdk}/System/Library/CoreServices/SystemVersion.plist")
endif()
set(_scfa_ffmpeg "${SCFA_FFMPEG_DIR}")
set(_scfa_ffmpeg_cc "")
if(NOT EXISTS "${_scfa_ffmpeg}/configure")
  message(FATAL_ERROR "FFmpeg sources not found in ${_scfa_ffmpeg} (cmake -DSCFA_DEPENDENCIES_ONLY=ffmpeg -P cmake/ScfaDependencies.cmake)")
endif()
find_program(SCFA_MAKE make REQUIRED)
scfa_options_for(_scfa_options compile ffmpeg FOR_ANOTHER_BUILD)
list(JOIN _scfa_options " " _scfa_ffmpeg_cflags)
if(SCFA_PLATFORM_MACOS)
  # The compiler's driver finds the SDK only through -isysroot (CMake passes CMAKE_OSX_SYSROOT to
  # its own targets, not to FFmpeg's configure); the same architecture and oldest macOS as the engine.
  set(_scfa_ffmpeg_target_flags "${SCFA_MACOS_COMPILER_OPTION} -isysroot ${_scfa_macos_sdk} -arch ${CMAKE_OSX_ARCHITECTURES} -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
  # The library keeps these options and the names of its sources. Neither may name this checkout, which others share the
  # library with: a debugger finds the sources from the checkout's folder.
  string(APPEND _scfa_ffmpeg_cflags " ${_scfa_ffmpeg_target_flags}")
  string(APPEND _scfa_ffmpeg_cflags " -ffile-prefix-map=src/=dependencies/ffmpeg/ -ffile-compilation-dir=.")
  set(_scfa_ffmpeg_ldflags "${_scfa_ffmpeg_target_flags}")
  set(_scfa_ffmpeg_cross "")
elseif(SCFA_PLATFORM_ANDROID)
  # A cross build for the NDK's target, ABI and API level (cmake/toolchains/android-common.cmake); configure's own
  # helper programs take the build host's compiler.
  string(APPEND _scfa_ffmpeg_cflags " --target=${CMAKE_C_COMPILER_TARGET}")
  set(_scfa_ffmpeg_ldflags "--target=${CMAKE_C_COMPILER_TARGET}")
  set(_scfa_ffmpeg_cross --enable-cross-compile --target-os=android "--arch=${CMAKE_SYSTEM_PROCESSOR}")
  if(SCFA_ARCH_X64) # x86-64's inline assembly addresses FFmpeg's tables directly, which a shared library can't link
    list(APPEND _scfa_ffmpeg_cross --disable-inline-asm)
  endif()
else()
  set(_scfa_ffmpeg_ldflags "")
  set(_scfa_ffmpeg_cross "")
  # With the compiler cache FFmpeg's files come from it like the engine's, and name no folder of this checkout, else no other
  # one would find them. Only make gets that: configure asks the compiler itself, and writes its own words into the library.
  scfa_launcher_for_make(_scfa_ffmpeg_launcher "<BINARY_DIR>")
  if(_scfa_ffmpeg_launcher)
    cmake_path(RELATIVE_PATH PROJECT_SOURCE_DIR BASE_DIRECTORY "${CMAKE_BINARY_DIR}/deps/ffmpeg/build"
      OUTPUT_VARIABLE _scfa_from_ffmpeg)
    set(_scfa_ffmpeg_cc "CC=${_scfa_ffmpeg_launcher} '${CMAKE_C_COMPILER}'")
    # No map for src/: it would change __FILE__ in the library.
    foreach(_scfa_prefix "${PROJECT_SOURCE_DIR}/=" "${_scfa_from_ffmpeg}/=")
      string(APPEND _scfa_ffmpeg_cc " '-ffile-prefix-map=${_scfa_prefix}'")
    endforeach()
    string(APPEND _scfa_ffmpeg_cc " -ffile-compilation-dir=.")
  endif()
endif()
# configure takes no tool whose path has a space, and writes each into the library: so it gets them by links in the folder
# that it runs in, tools0, tools1, ...: as many as the tools have folders.
set(_scfa_ffmpeg_tools "")
set(_scfa_ffmpeg_links "")
set(_scfa_folders "")
set(_scfa_ffmpeg_asks cc ar ranlib nm)
set(_scfa_ffmpeg_programs "${CMAKE_C_COMPILER}" "${CMAKE_AR}" "${CMAKE_RANLIB}" "${CMAKE_NM}")
foreach(_scfa_option _scfa_path IN ZIP_LISTS _scfa_ffmpeg_asks _scfa_ffmpeg_programs)
  cmake_path(GET _scfa_path PARENT_PATH _scfa_folder)
  cmake_path(GET _scfa_path FILENAME _scfa_name)
  list(FIND _scfa_folders "${_scfa_folder}" _scfa_index)
  if(_scfa_index EQUAL -1)
    list(LENGTH _scfa_folders _scfa_index)
    list(APPEND _scfa_folders "${_scfa_folder}")
    list(APPEND _scfa_ffmpeg_links COMMAND ln -sfn "${_scfa_folder}" "tools${_scfa_index}")
  endif()
  list(APPEND _scfa_ffmpeg_tools "--${_scfa_option}=tools${_scfa_index}/${_scfa_name}")
endforeach()
set(_scfa_ffmpeg_options ${_scfa_ffmpeg_cross} ${_scfa_ffmpeg_tools}
  --enable-pic --pkg-config=false
  "--extra-cflags=${_scfa_ffmpeg_cflags}" "--extra-ldflags=${_scfa_ffmpeg_ldflags}"
  ${SCFA_FFMPEG_OPTIONS})
set(_scfa_ffmpeg_libs avformat avcodec swscale swresample avutil)
list(TRANSFORM _scfa_ffmpeg_libs REPLACE "(.+)" "lib/lib\\1.a" OUTPUT_VARIABLE _scfa_ffmpeg_archives)
if(SCFA_PLATFORM_MACOS)
  set(_scfa_ffmpeg_prefix "${CMAKE_BINARY_DIR}/deps/ffmpeg/result")
  scfa_build_once(scfa_ffmpeg_build
    NAME ffmpeg
    TITLE "FFmpeg, the movie decoder"
    FOLDER "${CMAKE_BINARY_DIR}/deps/ffmpeg"
    # The headers that the engine includes: what includes them is compiled again in the build that brings new ones.
    FILES ${_scfa_ffmpeg_archives} include/libavcodec/avcodec.h include/libavformat/avformat.h
      include/libavutil/channel_layout.h include/libavutil/error.h include/libswresample/swresample.h
      include/libswscale/swscale.h
    # configure writes the path it was started with into the library and takes none with a space in it.
    COMMAND ln -s "${_scfa_ffmpeg}" src
    ${_scfa_ffmpeg_links}
    COMMAND src/configure --prefix=/ ${_scfa_ffmpeg_options}
    COMMAND "${SCFA_MAKE}" -j<JOBS>
    COMMAND "${SCFA_MAKE}" install-headers install-libs DESTDIR=<RESULT>
    ENVIRONMENT ${_scfa_macos_environment}
    INPUTS "${_scfa_ffmpeg}" ${_scfa_macos_tools}
    ASK "${CMAKE_LINKER}" -v
    ASK "${SCFA_MAKE}" --version)
else()
  set(_scfa_ffmpeg_prefix "${CMAKE_BINARY_DIR}/deps/ffmpeg")
  list(TRANSFORM _scfa_ffmpeg_archives PREPEND "${_scfa_ffmpeg_prefix}/")
  ExternalProject_Add(scfa_ffmpeg_build
    SOURCE_DIR "${_scfa_ffmpeg}"
    BINARY_DIR "${_scfa_ffmpeg_prefix}/build"
    INSTALL_DIR "${_scfa_ffmpeg_prefix}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    # By a link, as on the Mac: its sources lie in the cache of all checkouts, whose path can have a space.
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E create_symlink "${_scfa_ffmpeg}" src
    ${_scfa_ffmpeg_links}
    COMMAND src/configure --prefix=<INSTALL_DIR> ${_scfa_ffmpeg_options}
    BUILD_COMMAND "${SCFA_MAKE}" -j${_scfa_external_jobs} ${_scfa_ffmpeg_cc}
    INSTALL_COMMAND "${SCFA_MAKE}" install-headers install-libs
    BUILD_BYPRODUCTS ${_scfa_ffmpeg_archives})
  # cmake/ScfaDependencies.cmake writes this file with every release that it unpacks, so another one is built in a folder that
  # was kept. Sources that somebody put there by hand have none.
  set(_scfa_ffmpeg_pin "")
  if(EXISTS "${_scfa_ffmpeg}/.scfa-download")
    set(_scfa_ffmpeg_pin "${_scfa_ffmpeg}/.scfa-download")
  endif()
  ExternalProject_Add_StepDependencies(scfa_ffmpeg_build configure ${_scfa_ffmpeg_pin})
  scfa_lost_files(_scfa_ffmpeg_lost scfa_ffmpeg_build "${_scfa_ffmpeg_prefix}" include lib)
  ExternalProject_Add_StepDependencies(scfa_ffmpeg_build install "${_scfa_ffmpeg_lost}")
  ExternalProject_Add_Step(scfa_ffmpeg_build list DEPENDEES install COMMAND ${_scfa_ffmpeg_lost_list})
endif()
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

add_subdirectory(src/platform/sdl/scripted-input/device)
add_library(scfa_client_objs OBJECT ${_scfa_client_files})
if(SCFA_PLATFORM_MACOS)
  # Cmd+Q or a logout (issue #881). On its own, as Apple's BOOL is another type than that of the POSIX <Windows.h>.
  add_library(scfa_mac_quit STATIC "${PROJECT_SOURCE_DIR}/src/platform/macos/Quit.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/macos/RefreshRate.cpp")
  target_include_directories(scfa_mac_quit PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_mac_quit PRIVATE scfa_codegen)
  scfa_options_for(_scfa_options compile ours)
  target_compile_options(scfa_mac_quit PRIVATE ${_scfa_options})
  target_link_libraries(scfa_mac_quit PUBLIC "$<LINK_LIBRARY:FRAMEWORK,AppKit,CoreGraphics,CoreServices,Foundation>" objc)
  target_link_libraries(scfa_client_objs PUBLIC scfa_mac_quit)
endif()
if(SCFA_DISK_IGNORES_CASE) # <windows.h> finds the stand-in Windows.h
  # scfa/gal/backends/common/ImageCodec.h spells <windows.h> for scfa_client_imaging, where DirectX-Headers'
  # adapter is that lowercase file; here it meets platform/posix/win32/Windows.h. A build on a disk of the other kind,
  # as each one of Linux on GitHub, still turns a wrong spelling into an error.
  target_compile_options(scfa_client_objs PRIVATE -Wno-nonportable-include-path)
endif()
scfa_options_for(_scfa_options compile event-tables)
foreach(_src IN LISTS SCFA_EVENT_TABLE_SOURCES)
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/${_src}" TARGET_DIRECTORY scfa_client_objs
    APPEND PROPERTY COMPILE_OPTIONS ${_scfa_options})
endforeach()
scfa_precompile(scfa_client_objs) # after the options of single sources above
add_dependencies(scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_ffmpeg_build)
# The in-game launcher's FAF sign-in and lobby (moho/app/OnlineLauncher.cpp; scfa_online, cmake/ScfaPosix.cmake).
target_link_libraries(scfa_client_objs PUBLIC scfa_online scfa_update scfa_scripted_mouse_source)
target_link_libraries(scfa_client_objs PUBLIC scfa_sim_settings scfa_zlib scfa_monocypher scfa_zstd
  FAudio-static SDL3::SDL3-static scfa_imgui_sdl  # FAudio names its static target FAudio-static, with no alias
  scfa_freetype scfa_msdfgen scfa_lunasvg scfa_meshoptimizer scfa_ffmpeg scfa_netlink)
target_include_directories(scfa_client_objs PRIVATE
  "${SCFA_DEPENDENCIES_DIR}/vulkan/include"
  "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
if(SCFA_PLATFORM_ANDROID) # the activity's surface, an ANativeWindow (scfa/gal/backends/vulkan/VulkanSurface.cpp)
  target_link_libraries(scfa_client_objs PUBLIC android)
endif()

# The sizes of a frame (src/scfa/view) and which window sizes a profile may hold (src/moho/app/WindowSize.h), as Windows
# runs it (tests/view, tests/app): no window and no graphics card.
add_executable(scfa_display_rule_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/view/ScreenSpacesTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/app/WindowSizeTests.cpp" "${PROJECT_SOURCE_DIR}/src/scfa/view/ScreenSpaces.cpp")
target_include_directories(scfa_display_rule_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_display_rule_tests PRIVATE gtest_main)
set_target_properties(scfa_display_rule_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME display_rules COMMAND scfa_display_rule_tests)
set_tests_properties(display_rules PROPERTIES LABELS "Shell")

# The mouse buttons each queued SDL event carries (src/platform/sdl/MouseButtonState.h), as Windows runs it
# (tests/shell): header-only, no window.
add_executable(scfa_mouse_button_state_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/MouseButtonStateTests.cpp")
target_include_directories(scfa_mouse_button_state_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_mouse_button_state_tests PRIVATE SDL3::Headers gtest_main)
set_target_properties(scfa_mouse_button_state_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME mouse_button_state COMMAND scfa_mouse_button_state_tests)
set_tests_properties(mouse_button_state PROPERTIES LABELS "Shell")
add_subdirectory("${PROJECT_SOURCE_DIR}/tests/shell/scripted-input" "${CMAKE_BINARY_DIR}/tests/scripted-input")

# The code of each key that types a sign, on keyboards of several languages (src/platform/sdl/TypingKeys.h).
add_executable(scfa_typing_keys_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/TypingKeysTests.cpp")
target_include_directories(scfa_typing_keys_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_typing_keys_tests PRIVATE SDL3::Headers gtest_main)
set_target_properties(scfa_typing_keys_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME typing_keys COMMAND scfa_typing_keys_tests)
set_tests_properties(typing_keys PROPERTIES LABELS "Shell")

# Which ways to close the game ask first (src/platform/shell/QuitRequest.h, issue #881): header-only, no window.
add_executable(scfa_quit_request_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/QuitRequestTests.cpp")
target_include_directories(scfa_quit_request_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_quit_request_tests PRIVATE gtest_main)
set_target_properties(scfa_quit_request_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME quit_request COMMAND scfa_quit_request_tests)
set_tests_properties(quit_request PROPERTIES LABELS "Shell")

# What the Vulkan backend checks against a device's limits (VulkanLimits.h), as Windows runs it
# (tests/vulkan): header-only, on the Vulkan headers alone.
add_executable(scfa_vulkan_limits_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/LimitsTests.cpp")
target_include_directories(scfa_vulkan_limits_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include")
target_link_libraries(scfa_vulkan_limits_tests PRIVATE gtest_main)
add_test(NAME vulkan_limits COMMAND scfa_vulkan_limits_tests)

# How the Vulkan backend's passes begin (VulkanPassClear.h, VulkanAttachmentBarrier.h), as Windows runs it (tests/vulkan):
# header-only, on the Vulkan headers alone.
add_executable(scfa_vulkan_attachment_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/vulkan/AttachmentBarrierTests.cpp" "${PROJECT_SOURCE_DIR}/tests/vulkan/PassClearTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/vulkan/WorkOrderTests.cpp")
target_include_directories(scfa_vulkan_attachment_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include")
target_link_libraries(scfa_vulkan_attachment_tests PRIVATE gtest_main)
add_test(NAME vulkan_attachment_barriers COMMAND scfa_vulkan_attachment_tests)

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
target_sources(scfa_client PRIVATE "${PROJECT_SOURCE_DIR}/src/headless/GameEntry.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SimulateInGame.cpp")
# The live lockstep player and the players' network, as the Windows game has them: the game simulates a game with
# carried players by starting itself again without a window (`--live-match`, src/platform/posix/ClientMainPosix.cpp;
# issue #720). The links they use (scfa_netlink) come with scfa_client_objs. Not on Android: an app starts no programs,
# so its game never simulates.
if(NOT SCFA_PLATFORM_ANDROID)
  foreach(_src IN ITEMS headless/ReplayTargetAudit.cpp server/SeatIntake.cpp server/RoomRelay.cpp
      server/RoomScriptData.cpp server/RoomSignaller.cpp server/ServerNet.cpp server/ServerViews.cpp)
    target_sources(scfa_client PRIVATE "${PROJECT_SOURCE_DIR}/src/${_src}")
  endforeach()
  target_compile_definitions(scfa_client PRIVATE SCFA_HEADLESS_NET=1 SCFA_HEADLESS_LIVE=1)
endif()
# The simulation's objects first: their static initializers run in link order, and the client's
# register factories for the sim's reflected types (SBatchTextureDataFactory.cpp looks up
# SBatchTextureData, whose type info scfa_sim registers). The sim's never need the client's, as
# headless links scfa_sim alone. Each optimized link looks whether they do run in that order:
# https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaStartOrder.cmake
target_link_libraries(scfa_client PRIVATE scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux)
scfa_check_nan_sign(scfa_client SHARED_WITH_DRAWING)
# hypot and hypotf as glibc 2.34 has them, for every object and library of the client: a new library needs nothing.
target_sources(scfa_client PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/GlibcHypot.cpp")
if(SCFA_PLATFORM_LINUX AND NOT SCFA_PLATFORM_ANDROID) # glibc's symbol versions
  add_executable(scfa_glibc_hypot_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/linux/GlibcHypotTests.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/posix/GlibcHypot.cpp")
  target_include_directories(scfa_glibc_hypot_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_glibc_hypot_tests PRIVATE gtest_main)
  add_test(NAME glibc_hypot COMMAND scfa_glibc_hypot_tests)
endif()
scfa_check_start_order(scfa_client)
scfa_check_memory_functions(scfa_client)
scfa_check_handler_sizes(scfa_client)

# The interface's 32-bit picture atlas (moho/render/d3d/CD3DTextureBatcher.cpp, ren_UiRgbaAtlas), linked as the client is,
# with no device: its pixels and UV rectangles on the CPU.
add_executable(scfa_ui_atlas_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/ui/UiRgbaAtlasTests.cpp")
foreach(_src IN LISTS SCFA_HEADLESS_SOURCES)
  if(NOT _src STREQUAL "headless/HeadlessEntry.cpp")
    target_sources(scfa_ui_atlas_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/${_src}")
  endif()
endforeach()
target_link_libraries(scfa_ui_atlas_tests PRIVATE scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging
  scfa_directxtex_linux gtest_main)
add_test(NAME ui_atlas COMMAND scfa_ui_atlas_tests)

# The interface's clipping of quads, glyphs and lines to a scrolled list (moho/render/d3d/PrimClip.h), header only.
add_executable(scfa_prim_clip_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/render/PrimClipTests.cpp")
target_link_libraries(scfa_prim_clip_tests PRIVATE scfa_sim gtest_main)
add_test(NAME prim_clip COMMAND scfa_prim_clip_tests)

if(SCFA_PLATFORM_ANDROID)
  # The setup page's import of Forged Alliance's files from a zip, rar, 7z or tar (src/update/FaArchiveAndroid.cpp):
  # libarchive with XZ Utils' decoders for 7z's LZMA, in a library of its own, libscfa_import.so, which the page loads
  # without the game's. The app packs both, so building scfa_client builds it too (android-client.yml, the app's build).
  # Beside it the same files from Steam (src/steampipe/SteamAndroid.cpp, issue #1355).
  add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/xz" "${CMAKE_BINARY_DIR}/deps/xz" EXCLUDE_FROM_ALL)
  add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/libarchive" "${CMAKE_BINARY_DIR}/deps/libarchive" EXCLUDE_FROM_ALL)
  if(NOT TARGET scfa_steampipe) # after scfa_lzma, which it adds itself where nothing else has
    add_subdirectory("${PROJECT_SOURCE_DIR}/src/steampipe" "${CMAKE_BINARY_DIR}/steampipe" EXCLUDE_FROM_ALL)
  endif()
  # Utf8Path.cpp, which both parts need, comes with scfa_online, through scfa_steampipe.
  add_library(scfa_import SHARED EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/src/update/FaArchiveAndroid.cpp"
    "${PROJECT_SOURCE_DIR}/src/update/FaArchive.cpp" "${PROJECT_SOURCE_DIR}/src/steampipe/SteamAndroid.cpp")
  target_include_directories(scfa_import PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_import PRIVATE scfa_archive scfa_steampipe scfa_codegen)
  scfa_ours(scfa_import)
  # Only its Java entry points show: its own copy of libc++ and its libraries' names stay inside, where the game's
  # library, in the same process once a game starts, can't bind to them.
  set_target_properties(scfa_import PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  target_link_options(scfa_import PRIVATE -Wl,--exclude-libs,ALL)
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

# Who quits on macOS, the player or the system (src/platform/macos/Quit.h, issue #881), and the rate that a screen runs
# at (RefreshRate.h beside it, issue #1190): Apple events and stand-ins inside the process, no window and no
# application object.
if(SCFA_PLATFORM_MACOS)
  # Apple's BOOL differs from the one supplied with the engine. Both test programs use this one receiver.
  add_library(scfa_mac_quit_application OBJECT EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/MacQuitApplication.cpp")
  target_include_directories(scfa_mac_quit_application PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_mac_quit_application PRIVATE scfa_codegen scfa_mac_quit)
  scfa_ours(scfa_mac_quit_application)
  set_target_properties(scfa_mac_quit_application PROPERTIES FOLDER "Tests/Shell")
  add_executable(scfa_mac_quit_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/MacQuitTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/shell/MacRefreshRateTests.cpp")
  target_include_directories(scfa_mac_quit_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_mac_quit_tests PRIVATE scfa_mac_quit scfa_mac_quit_application gtest_main)
  set_target_properties(scfa_mac_quit_tests PROPERTIES FOLDER "Tests/Shell")
  add_test(NAME mac_quit COMMAND scfa_mac_quit_tests)
  set_tests_properties(mac_quit PROPERTIES LABELS "Shell")
endif()

# A unit's command queue as the UI reads it while a game server releases commands (tests/sim, as Windows runs it):
# the client's own objects, so CI's Linux job runs it. The headless sources and their replay entry stay out.
add_executable(scfa_user_command_queue_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/UserCommandQueueTests.cpp")
target_include_directories(scfa_user_command_queue_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_user_command_queue_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
add_test(NAME user_command_queue COMMAND scfa_user_command_queue_tests)
# Where a building may be placed over another unit (tests/sim, as Windows runs it): the client's own objects, so CI's
# Linux job runs it.
add_executable(scfa_build_placement_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/sim/BuildPlacementTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/BuildSnapTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/ui/BuildDragLineTests.cpp")
target_include_directories(scfa_build_placement_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_build_placement_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_build_placement_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME build_placement COMMAND scfa_build_placement_tests)
set_tests_properties(build_placement PROPERTIES LABELS "Sim")
# How a simulating PC's part starts on threads of the game (tests/startup, as Windows runs it): the client's own objects, so
# CI's Linux job runs it. Not on Android, whose client has no live player.
if(NOT SCFA_PLATFORM_ANDROID)
  add_executable(scfa_simulate_in_game_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/startup/SimulateInGameTests.cpp"
    "${PROJECT_SOURCE_DIR}/src/headless/LiveOptions.cpp")
  target_compile_definitions(scfa_simulate_in_game_tests PRIVATE SCFA_HEADLESS_LIVE=1)
  target_include_directories(scfa_simulate_in_game_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_simulate_in_game_tests PRIVATE
    scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
  set_target_properties(scfa_simulate_in_game_tests PROPERTIES FOLDER "Tests/Startup")
  add_test(NAME simulate_in_game COMMAND scfa_simulate_in_game_tests)
  set_tests_properties(simulate_in_game PROPERTIES LABELS "Startup")
endif()
# New particles on their way into the pooled buffers and to the card (tests/particles, as Windows runs it).
add_executable(scfa_particle_upload_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/particles/ParticleUploadTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/particles/TrailGatherTests.cpp")
target_include_directories(scfa_particle_upload_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_particle_upload_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_particle_upload_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME particle_upload COMMAND scfa_particle_upload_tests)
set_tests_properties(particle_upload PROPERTIES LABELS "Render")
# Allied intel range-ring profile classification and unit-mode filtering (moho/render/RangeRenderer.h).
add_executable(scfa_allied_range_filter_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/render/AlliedRangeFilterTests.cpp")
target_include_directories(scfa_allied_range_filter_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_allied_range_filter_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
target_link_options(scfa_allied_range_filter_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME allied_range_filter COMMAND scfa_allied_range_filter_tests)
# Script sound handles whose cue has finished (tests/audio, as Windows runs it in scfa_audio_tests): the
# client's sound manager, so CI's Linux job runs it.
add_executable(scfa_script_sound_reap_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/audio/ScriptSoundReapTests.cpp")
target_include_directories(scfa_script_sound_reap_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_script_sound_reap_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_script_sound_reap_tests PROPERTIES FOLDER "Tests/Audio")
add_test(NAME script_sound_reap COMMAND scfa_script_sound_reap_tests)
set_tests_properties(script_sound_reap PROPERTIES LABELS "Audio")
# The Options > Video feature registry as the client registers it (tests/render, as Windows runs it), so CI's Linux job
# checks every feature's states, defaults and presets.
add_executable(scfa_visual_preset_registry_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/render/VisualPresetRegistryTests.cpp")
target_include_directories(scfa_visual_preset_registry_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_visual_preset_registry_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_visual_preset_registry_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME visual_preset_registry COMMAND scfa_visual_preset_registry_tests)
set_tests_properties(visual_preset_registry PROPERTIES LABELS "Render")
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
# The body tracker and the hull wake weighting of the wave simulation (src/moho/terrain/water/HullDisplacement.h):
# pure C++, so CI's Linux job runs it as Windows does.
add_executable(scfa_water_body_tracker_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/water/WaterBodyTrackerTests.cpp")
target_include_directories(scfa_water_body_tracker_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_features(scfa_water_body_tracker_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_water_body_tracker_tests PRIVATE gtest_main)
set_target_properties(scfa_water_body_tracker_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME water_body_tracker COMMAND scfa_water_body_tracker_tests)
set_tests_properties(water_body_tracker PROPERTIES LABELS "Render")
# The engine's own Lua hooks and effects, which the engine mounts from the `scfa` folder next to
# the executable at /scfa, replaced on every build as the Windows build does (src/CMakeLists.txt).
add_custom_command(TARGET scfa_client POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E rm -rf "${CMAKE_CURRENT_BINARY_DIR}/scfa"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/data/scfa"
          "${CMAKE_CURRENT_BINARY_DIR}/scfa"
  VERBATIM)
# scfa-lua.nx2, FAF UI Lua that scfa-re ships until FAF releases it (cmake/ScfaLuaArchive.cmake).
include("${PROJECT_SOURCE_DIR}/cmake/ScfaLuaArchive.cmake")
scfa_stage_fa_lua_archive(scfa_client "${CMAKE_CURRENT_BINARY_DIR}")
# scfa-ui.nx2, the textures of the engine's own interface (cmake/ScfaUiTextures.cmake).
include("${PROJECT_SOURCE_DIR}/cmake/ScfaUiTextures.cmake")
scfa_stage_ui_archive(scfa_client "${CMAKE_CURRENT_BINARY_DIR}")
if(_scfa_dxc_from_source)
  # The shader compiler: DXC (dxc-source) built with DXC's own
  # settings (cmake/caches/PredefinedParams.cmake: SPIR-V on, no LLVM targets), the dxcompiler library
  # alone. About four minutes on six cores.
  set(_scfa_dxc_prefix "${CMAKE_BINARY_DIR}/deps/dxc")
  set(_scfa_dxc_options
    -C "${SCFA_DEPENDENCIES_DIR}/dxc-source/cmake/caches/PredefinedParams.cmake"
    -DCMAKE_BUILD_TYPE=Release
    "-DDXC_SPIRV_HEADERS_DIR=${SCFA_DEPENDENCIES_DIR}/dxc-spirv-headers"
    "-DDXC_SPIRV_TOOLS_DIR=${SCFA_DEPENDENCIES_DIR}/dxc-spirv-tools"
    "-DDIRECTX_HEADER_INCLUDE_DIR=${SCFA_DEPENDENCIES_DIR}/dxc-directx-headers/include"
    -DLLVM_ENABLE_ASSERTIONS=OFF -DSPIRV_BUILD_TESTS=OFF -DSPIRV_SKIP_TESTS=ON -DHLSL_INCLUDE_TESTS=OFF
    -DLLVM_INCLUDE_TESTS=OFF -DCLANG_INCLUDE_TESTS=OFF
    # The sources hold no repository of their own (the one around them is this one): the release's version and its
    # generated sources as released.
    -DLLVM_APPEND_VC_REV=OFF -DHLSL_ENABLE_FIXED_VER=ON -DHLSL_DISABLE_SOURCE_GENERATION=ON
    # What DXC's generators write stays unformatted: a clang-format on the build machine would take this repository's
    # .clang-format, which an older one refuses, and DXC stops when the result differs from its own sources.
    -DCLANG_FORMAT_EXE=
    # DXC is a pinned dependency: its own warnings stay out of the build log, as FFmpeg's do.
    -DCMAKE_CXX_FLAGS=-w -DCMAKE_C_FLAGS=-w)
endif()
if(SCFA_PLATFORM_MACOS) # MoltenVK and a source-built DXC: neither ships for macOS
  # DXC for this architecture and oldest macOS, which DxcGlue.cpp loads from beside the executable. Its messages hold
  # the names of its sources, which may not name this checkout either.
  set(_scfa_dxc_flags "${SCFA_MACOS_COMPILER_OPTION} -w \"-ffile-prefix-map=${SCFA_DEPENDENCIES_DIR}/=dependencies/\" \"-ffile-prefix-map=<WORK>/=\"")
  string(REPLACE " Multi-Config" "" _scfa_dxc_generator "${CMAKE_GENERATOR}") # one configuration, and one place for it
  scfa_build_once(scfa_dxc_build
    NAME dxc
    TITLE "DXC, the shader compiler"
    FOLDER "${_scfa_dxc_prefix}"
    FILES libdxcompiler.dylib
    COMMAND "${CMAKE_COMMAND}" -G "${_scfa_dxc_generator}" "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
      -S "${SCFA_DEPENDENCIES_DIR}/dxc-source" -B . ${_scfa_dxc_options}
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
      "-DCMAKE_AR=${CMAKE_AR}" "-DCMAKE_RANLIB=${CMAKE_RANLIB}"
      "-DCMAKE_C_FLAGS=${_scfa_dxc_flags}" "-DCMAKE_CXX_FLAGS=${_scfa_dxc_flags}"
      "-DCMAKE_OSX_SYSROOT=${_scfa_macos_sdk}"
      "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
      "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
      # The system's Python, which comes with the SDK and changes only with it.
      -DPython3_EXECUTABLE=/usr/bin/python3
      # Nothing else that this computer has: no library of a package manager, no commit of the repository around it.
      "-DCMAKE_IGNORE_PREFIX_PATH=/opt/homebrew;/usr/local;/opt/local;/sw"
      -DCMAKE_DISABLE_FIND_PACKAGE_LibXml2=ON -DCMAKE_DISABLE_FIND_PACKAGE_MetalIRConverter=ON
      -DHLSL_SUPPORT_QUERY_GIT_COMMIT_INFO=OFF
    COMMAND "${CMAKE_COMMAND}" --build . --target dxcompiler --parallel <JOBS>
    COMMAND "${CMAKE_COMMAND}" -E copy lib/libdxcompiler.dylib <RESULT>
    ENVIRONMENT ${_scfa_macos_environment}
      PYTHONDONTWRITEBYTECODE=1 # nothing into the sources
      FORCED_BUILD_VERSION_DESCRIPTION=scfa-re # SPIRV-Tools otherwise names a commit or the time
    INPUTS "${SCFA_DEPENDENCIES_DIR}/dxc-source" "${SCFA_DEPENDENCIES_DIR}/dxc-spirv-headers"
      "${SCFA_DEPENDENCIES_DIR}/dxc-spirv-tools" "${SCFA_DEPENDENCIES_DIR}/dxc-directx-headers" ${_scfa_macos_tools}
    ASK "${CMAKE_LINKER}" -v
    ASK "${CMAKE_COMMAND}" --version
    ASK /usr/bin/python3 --version)
  set(_scfa_dxc_library "${_scfa_dxc_prefix}/result/libdxcompiler.dylib")
  # Vulkan on macOS: MoltenVK beside the programs that load it from there (VulkanLibrary, SystemPosix.h). A
  # step of its own, so that a test which needs only this library doesn't build the client and DXC.
  set(_scfa_moltenvk "${SCFA_DEPENDENCIES_DIR}/MoltenVK/MoltenVK/dynamic/dylib/macOS/libMoltenVK.dylib")
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/libMoltenVK.dylib"
    COMMAND "${CMAKE_COMMAND}" -E copy "${_scfa_moltenvk}" "${CMAKE_CURRENT_BINARY_DIR}"
    DEPENDS "${_scfa_moltenvk}"
    VERBATIM)
  add_custom_target(scfa_moltenvk DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/libMoltenVK.dylib")
  add_dependencies(scfa_client scfa_moltenvk)
elseif(_scfa_dxc_from_source) # a source-built DXC: cross-built for Android, on Linux for the computer that builds
  # The library exports what dxcompiler.dll does (DXCompiler.def: DxcCreateInstance, DxcCreateInstance2); the static
  # libraries' symbols, the C++ library's among them, stay its own.
  set(_scfa_dxc_link -Wl,--exclude-libs,ALL)
  set(_scfa_dxc_after "")
  if(SCFA_PLATFORM_ANDROID)
    # DXC's build runs its table generators, so a cross build takes them from a build for the build machine, as
    # DXC's own ARM64 builds do (utils/hct/hctbuild.cmd: LLVM_TABLEGEN, CLANG_TABLEGEN). No toolchain file there:
    # the build machine's own compiler.
    set(_scfa_dxc_host "${_scfa_dxc_prefix}/host")
    ExternalProject_Add(scfa_dxc_tablegen
      SOURCE_DIR "${SCFA_DEPENDENCIES_DIR}/dxc-source"
      BINARY_DIR "${_scfa_dxc_host}"
      DOWNLOAD_COMMAND ""
      UPDATE_COMMAND ""
      CMAKE_ARGS "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>" ${_scfa_dxc_options} -DENABLE_SPIRV_CODEGEN=OFF
      BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target llvm-tblgen clang-tblgen -j${_scfa_external_jobs}
      INSTALL_COMMAND ""
      BUILD_BYPRODUCTS "${_scfa_dxc_host}/bin/llvm-tblgen" "${_scfa_dxc_host}/bin/clang-tblgen")
    set(_scfa_dxc_after DEPENDS scfa_dxc_tablegen)
    # The NDK, the ABI, the API level and the C++ library of this build. The app packages the library beside the client,
    # where DxcGlue.cpp finds it on the library path.
    set(_scfa_dxc_target "-DSCFA_ANDROID_NDK=${SCFA_ANDROID_NDK}" "-DCMAKE_SHARED_LINKER_FLAGS=${_scfa_dxc_link}"
      # The build machine's table generators: DXC's cross build doesn't configure a native build of its own.
      "-DLLVM_NATIVE_BUILD=${_scfa_dxc_host}"
      "-DLLVM_TABLEGEN=${_scfa_dxc_host}/bin/llvm-tblgen" "-DCLANG_TABLEGEN=${_scfa_dxc_host}/bin/clang-tblgen")
  else()
    # The compiler, the linker and the C++ library of this build. Options named here take the place of the toolchain
    # file's own, so those stand here too.
    set(_scfa_dxc_target "-DSCFA_LINUX_LLVM_ROOT=${SCFA_LINUX_LLVM_ROOT}"
      "-DCMAKE_CXX_FLAGS=-w ${CMAKE_CXX_FLAGS_INIT}"
      "-DCMAKE_SHARED_LINKER_FLAGS=${CMAKE_SHARED_LINKER_FLAGS_INIT} ${_scfa_dxc_link}")
  endif()
  ExternalProject_Add(scfa_dxc_build
    SOURCE_DIR "${SCFA_DEPENDENCIES_DIR}/dxc-source"
    BINARY_DIR "${_scfa_dxc_prefix}/build"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>" ${_scfa_dxc_options}
      "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}" ${_scfa_dxc_target}
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target dxcompiler -j${_scfa_external_jobs}
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${_scfa_dxc_prefix}/build/lib/libdxcompiler.so"
    ${_scfa_dxc_after})
  # cmake/ScfaDependencies.cmake writes this file with every version that it unpacks, so a new pin is built in a folder
  # that was kept. Sources that somebody put there by hand have none.
  # https://github.com/Draiget/scfa-re/issues/645
  set(_scfa_dxc_pins "")
  foreach(_part dxc-source dxc-spirv-headers dxc-spirv-tools dxc-directx-headers)
    if(EXISTS "${SCFA_DEPENDENCIES_DIR}/${_part}/.scfa-download")
      list(APPEND _scfa_dxc_pins "${SCFA_DEPENDENCIES_DIR}/${_part}/.scfa-download")
    endif()
  endforeach()
  if(TARGET scfa_dxc_tablegen)
    ExternalProject_Add_StepDependencies(scfa_dxc_tablegen configure ${_scfa_dxc_pins})
  endif()
  ExternalProject_Add_StepDependencies(scfa_dxc_build configure ${_scfa_dxc_pins})
  set(_scfa_dxc_library "${_scfa_dxc_prefix}/build/lib/libdxcompiler.so")
endif()
if(_scfa_dxc_library) # beside the client, which loads it from there, and from where the app takes it
  # A step of its own, which follows the library: after the link of the client a new DXC would stay behind until
  # something else links it. The client is linked after it instead of depending on its target: its own sources need not
  # wait for DXC. https://github.com/Draiget/scfa-re/issues/645
  cmake_path(GET _scfa_dxc_library FILENAME _scfa_dxc_copy)
  string(PREPEND _scfa_dxc_copy "${CMAKE_CURRENT_BINARY_DIR}/")
  add_custom_command(OUTPUT "${_scfa_dxc_copy}"
    COMMAND "${CMAKE_COMMAND}" -E copy "${_scfa_dxc_library}" "${_scfa_dxc_copy}"
    DEPENDS scfa_dxc_build "${_scfa_dxc_library}"
    VERBATIM)
  add_custom_target(scfa_dxc DEPENDS "${_scfa_dxc_copy}")
  set_property(TARGET scfa_client APPEND PROPERTY LINK_DEPENDS "${_scfa_dxc_copy}")
  if(NOT CMAKE_GENERATOR MATCHES "^Ninja") # the others know the order of targets only
    add_dependencies(scfa_client scfa_dxc)
  endif()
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

# Which submissions the GPU is done with (SubmissionTracker.h), as Windows runs it (tests/vulkan).
add_executable(scfa_vulkan_submission_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/vulkan/SubmissionTrackerTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/scfa/gal/backends/vulkan/SubmissionTracker.cpp")
target_include_directories(scfa_vulkan_submission_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/win32" "${CMAKE_BINARY_DIR}/win32-alias")
target_link_libraries(scfa_vulkan_submission_tests PRIVATE gtest_main)
add_test(NAME vulkan_submissions COMMAND scfa_vulkan_submission_tests)

# Vulkan's memory allocator (VulkanMemoryAllocator.cpp), as Windows runs it (tests/vulkan): over functions of the test's
# own, no driver.
add_executable(scfa_vulkan_allocator_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/MemoryAllocatorTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/scfa/gal/backends/vulkan/VulkanMemoryAllocator.cpp")
target_include_directories(scfa_vulkan_allocator_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/win32" "${CMAKE_BINARY_DIR}/win32-alias"
  "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
target_link_libraries(scfa_vulkan_allocator_tests PRIVATE gtest_main)
add_test(NAME vulkan_allocator COMMAND scfa_vulkan_allocator_tests)

# A developer window takes its owner only when shown (src/platform/sdl/ToolWindow.cpp, issue #593); it makes real
# windows, so it skips where the window system can't start.
add_executable(scfa_tool_window_owner_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/ToolWindowOwnerTests.cpp")
target_include_directories(scfa_tool_window_owner_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_tool_window_owner_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main)
set_target_properties(scfa_tool_window_owner_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME tool_window_owner COMMAND scfa_tool_window_owner_tests)
set_tests_properties(tool_window_owner PROPERTIES LABELS "Shell")

# The macOS client's app bundle, and the test of what Game Mode needs: the built bundle, and a full screen that covers
# the display (tests/shell, on SDL's dummy video driver: no window appears).
if(SCFA_PLATFORM_MACOS)
  # GUARDED(speed): on macOS the client is an app bundle, scfa_client.app, that declares itself a game.
  #   Why: macOS turns Game Mode (the CPU and the GPU for the game first) on only for a bundle whose Info.plist does;
  #     for a bare executable, one with an embedded Info.plist included, it stays off.
  #   Evidence: https://github.com/Draiget/scfa-re/blob/master/docs/playing/DISPLAY.md#game-mode-on-macos
  #   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/shell/MacGameModeTests.cpp fails without the bundle,
  #     its keys or the links below.
  #   To change it: repeat that section's measurement, then update this block, the section and the test together.
  set(SCFA_APP_NAME "Forged Alliance")
  set(SCFA_APP_IDENTIFIER io.github.draiget.scfa-re.client) # another app than the packaged one, for macOS
  set(SCFA_APP_PROGRAM scfa_client)
  set(SCFA_APP_SHOWN 0.0.0) # macOS wants numbers; the game shows its version itself
  set(SCFA_APP_NUMBERS 0.0.0)
  set(SCFA_APP_MIN_MACOS "${CMAKE_OSX_DEPLOYMENT_TARGET}")
  configure_file("${PROJECT_SOURCE_DIR}/tools/release/macos/Info.plist.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/ClientInfo.plist" @ONLY)
  # The Dock's picture, also without the packaged app: https://github.com/Draiget/scfa-re/issues/878
  set(SCFA_CLIENT_ICON "${CMAKE_CURRENT_BINARY_DIR}/generated/AppIcon.icns")
  add_custom_command(OUTPUT "${SCFA_CLIENT_ICON}"
    COMMAND "${CMAKE_COMMAND}" "-DLOGO=${PROJECT_SOURCE_DIR}/docs/images/logo.png" "-DICON=${SCFA_CLIENT_ICON}"
            -P "${PROJECT_SOURCE_DIR}/cmake/ScfaMacosIcon.cmake"
    DEPENDS "${PROJECT_SOURCE_DIR}/docs/images/logo.png" "${PROJECT_SOURCE_DIR}/cmake/ScfaMacosIcon.cmake"
    COMMENT "Making the client's icon"
    VERBATIM)
  target_sources(scfa_client PRIVATE "${SCFA_CLIENT_ICON}")
  set_source_files_properties("${SCFA_CLIENT_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(scfa_client PROPERTIES
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/generated/ClientInfo.plist")
  # The engine reads its files beside its program, in the bundle. They stay in the build folder, where the programs
  # built next to the client look for them too, and the bundle links to them. A link leads nowhere until its file is
  # there: scfa-ui.nx2 is optional, `server`, which the launcher starts to host a game, is a target of its own,
  # headless_live simulates carried players (cmake/ScfaPosix.cmake), and faf-uid is the player's. What the game writes
  # goes to the build folder too (platform/ProgramFolder.h).
  set(_scfa_client_links)
  foreach(_file scfa scfa-lua.nx2 scfa-ui.nx2 libMoltenVK.dylib libdxcompiler.dylib server headless_live faf-uid)
    list(APPEND _scfa_client_links
      COMMAND "${CMAKE_COMMAND}" -E create_symlink "../../../${_file}" "$<TARGET_FILE_DIR:scfa_client>/${_file}")
  endforeach()
  # scfa_client in the build folder starts the program in the bundle, Game Mode included. It also takes the place of
  # the bare executable that an older build left there, which would go on starting the old version.
  add_custom_command(TARGET scfa_client POST_BUILD
    ${_scfa_client_links}
    COMMAND "${CMAKE_COMMAND}" -E create_symlink "scfa_client.app/Contents/MacOS/scfa_client"
            "${CMAKE_CURRENT_BINARY_DIR}/scfa_client"
    VERBATIM)

  add_executable(scfa_mac_game_mode_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/MacGameModeTests.cpp")
  target_include_directories(scfa_mac_game_mode_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_compile_definitions(scfa_mac_game_mode_tests PRIVATE
    "SCFA_TEST_CLIENT_BUNDLE=\"${CMAKE_CURRENT_BINARY_DIR}/scfa_client.app\""
    "SCFA_TEST_CLIENT_PROGRAM=\"$<TARGET_FILE:scfa_client>\""
    "SCFA_TEST_BUILD_FOLDER=\"${CMAKE_CURRENT_BINARY_DIR}\"")
  target_link_libraries(scfa_mac_game_mode_tests PRIVATE
    scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main
    "$<LINK_LIBRARY:FRAMEWORK,CoreFoundation>")
  add_dependencies(scfa_mac_game_mode_tests scfa_client) # the tests read the built bundle
  set_target_properties(scfa_mac_game_mode_tests PROPERTIES FOLDER "Tests/Shell")
  add_test(NAME mac_game_mode COMMAND scfa_mac_game_mode_tests)
  set_tests_properties(mac_game_mode PROPERTIES LABELS "Shell")
endif()

# A player's quit arrives in the game (src/platform/sdl/WindowSdl.cpp, issue #881), and a Linux desktop finds the entry of
# the game's window: SDL's dummy driver, no window.
add_executable(scfa_quit_queue_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/shell/QuitQueueTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/shell/DesktopAppIdTests.cpp" "${PROJECT_SOURCE_DIR}/tests/shell/ShellInputTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/shell/WindowScriptTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/shell/scripted-input/ToolModifierReleaseTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/shell/RelativeMouseReleaseTests.cpp")
target_include_directories(scfa_quit_queue_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_quit_queue_tests PRIVATE
  scfa_sim scfa_client_objs scfa_client_dxc scfa_client_imaging scfa_directxtex_linux gtest_main scfa_dummy_mouse_capture)
if(SCFA_PLATFORM_MACOS)
  target_link_libraries(scfa_quit_queue_tests PRIVATE scfa_mac_quit_application)
endif()
set_target_properties(scfa_quit_queue_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME quit_queue COMMAND scfa_quit_queue_tests)
set_tests_properties(quit_queue PROPERTIES LABELS "Shell")
if(SCFA_PLATFORM_MACOS) # MoltenVK comes with the client
  # The engine and SDL load the same Vulkan library, wherever the client is started (tests/vulkan). Only the start of
  # the window layer, the loader and what these two call, so that a workflow builds it in minutes. What they name of the
  # renderer the linker drops, as no code of this program reaches it.
  set(_scfa_library_sources platform/posix/FpEnvPosix.cpp platform/posix/SystemPosix.cpp platform/posix/Win32Shim.cpp
    platform/posix/Win32WindowPosix.cpp platform/posix/WindowSdlPosix.cpp ${SCFA_SCRIPTED_INPUT_SOURCES}
    platform/sdl/TouchSdl.cpp platform/sdl/WindowSdl.cpp scfa/core/containers/String.cpp scfa/core/utils/Global.cpp
    scfa/core/utils/Logging.cpp scfa/gal/backends/vulkan/Vulkan11.cpp scfa/gal/backends/vulkan/VulkanLoader.cpp
    legacy/containers/SlabAllocator.cpp legacy/containers/String.cpp)
  list(TRANSFORM _scfa_library_sources PREPEND "${PROJECT_SOURCE_DIR}/src/")
  add_executable(scfa_vulkan_library_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/vulkan/LibraryTests.cpp"
    ${_scfa_library_sources})
  target_include_directories(scfa_vulkan_library_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/src" "${SCFA_DEPENDENCIES_DIR}/vulkan/include"
    "${SCFA_DEPENDENCIES_DIR}/DirectX-Headers/include/directx")
  target_compile_options(scfa_vulkan_library_tests PRIVATE -Wno-nonportable-include-path)
  target_link_libraries(scfa_vulkan_library_tests PRIVATE scfa_sim_settings scfa_mac_quit
    scfa_scripted_mouse_source SDL3::SDL3-static gtest_main)
  add_dependencies(scfa_vulkan_library_tests scfa_moltenvk)
  set_target_properties(scfa_vulkan_library_tests PROPERTIES FOLDER "Tests/Vulkan")
  add_test(NAME vulkan_library COMMAND scfa_vulkan_library_tests)
  # macOS takes a library of the same name from there first, such as a Vulkan SDK's.
  set_tests_properties(vulkan_library PROPERTIES
    LABELS "Vulkan" ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=unset:")
  # The same with one that only this variable leads to: the file that the build copies from.
  get_filename_component(_scfa_moltenvk_folder "${_scfa_moltenvk}" DIRECTORY)
  add_test(NAME vulkan_library_of_the_variable
    COMMAND scfa_vulkan_library_tests "--gtest_filter=*OneOfTheVariableOfMacosDoesNotPartThem*")
  set_tests_properties(vulkan_library_of_the_variable PROPERTIES
    LABELS "Vulkan" ENVIRONMENT "DYLD_LIBRARY_PATH=${_scfa_moltenvk_folder}")
endif()
