# FAF engine (recovered Forged Alliance / Moho engine).
#
# The engine and every library it uses, built from source with clang-cl, with
# the C/C++ runtime linked statically (/MT), so the executables import no MSVC
# runtime DLL. Configure fetches and patches dependencies/ (ScfaDependencies).
#
#   cmake --preset clang-x64-release && cmake --build --preset clang-x64-release
#   cmake --preset clang-x86-release && cmake --build --preset clang-x86-release
#
# See CMakePresets.json and cmake/toolchains/ for the toolchain setup; build.ps1
# builds and copies the result into the FAF run folders. Visual Studio 2022
# (Open Folder) and VS Code (CMake Tools) use the same presets.

include("${CMAKE_CURRENT_LIST_DIR}/cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
if(CMAKE_VERSION VERSION_LESS _scfa_release)
  message(FATAL_ERROR "The build needs CMake ${_scfa_release} or newer, and this one is ${CMAKE_VERSION}.\n"
    "`scfa build` brings the right one by itself. For a build of your own: scfa fetch, which says where it is")
endif()
cmake_minimum_required(VERSION ${_scfa_release})
# CMake 4.5 advises against commands for a whole folder, such as add_compile_options, and our presets take a warning for
# an error. The options of a build are for every target on purpose (cmake/settings), and the dependencies use them too.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
  cmake_diagnostic(SET CMD_NON_TARGET_DIRECTIVE IGNORE)
endif()
# Options given under their names before 2026-12-08 (FAF_<name>) count for SCFA_<name>.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/ScfaLegacyNames.cmake")

# Temporary: branches written before the gpg -> scfa namespace rename still compile. Remove once they have moved over.
add_compile_definitions(
  gpg=scfa GPG_ASSERT=SCFA_ASSERT GPG_PREREGISTER_INIT=SCFA_PREREGISTER_INIT GPG_NONVIRTUAL_DESTROY=SCFA_NONVIRTUAL_DESTROY
  GPG_UNREACHABLE=SCFA_ASSERT_UNREACHABLE
)

# Experimental flow-field pathing (docs/modding/PEER_FEATURES.md, `FlowFieldPathing`): one shared search per move goal instead
# of one per unit. Compiled in by default and off at run time (`path_FlowField`); a game with it on plays only with
# players who have it on too. Off, the build has none of it and never announces it.
# Set before the Linux and macOS block below, which returns early.
option(SCFA_FLOWFIELD_PATHING "Build the experimental flow-field pathing" ON)
if(SCFA_FLOWFIELD_PATHING)
  add_compile_definitions(SCFA_FLOWFIELD_PATHING=1)
endif()

# What the build is for, before CMake asks for a configuration: cmake/settings/modes.cmake
include("${CMAKE_CURRENT_LIST_DIR}/cmake/ScfaSettings.cmake")
scfa_choose_mode()

# Engine addition (dedicated-server plan WPL.2): the Linux and macOS builds, chosen by their
# toolchain files (cmake/toolchains/linux-clang-*.cmake, macos-clang-*.cmake, read by project())
# and described in cmake/ScfaPosix.cmake. The Android toolchains (cmake/toolchains/android-*.cmake)
# build the Linux project against bionic. Nothing below this block runs for them.
if(CMAKE_TOOLCHAIN_FILE MATCHES "/((linux|macos)-clang|android)-[^/]*\\.cmake$")
  project(scfa_engine LANGUAGES C CXX)
  include(cmake/ScfaPlatform.cmake)
  include(cmake/ScfaPosix.cmake)
  include(cmake/ScfaLegacyTargets.cmake)
  scfa_check_settings()
  return()
endif()

project(scfa_engine LANGUAGES C CXX RC)
include(cmake/ScfaPlatform.cmake)

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  message(FATAL_ERROR "This build expects clang-cl: use a preset from CMakePresets.json.")
endif()
# The Windows build has the x87 unit's routines only (src/legacy/math/X87Math64.asm, X87Math.cpp).
if(NOT SCFA_ARCH_X87 OR SCFA_SOFT_X87)
  message(FATAL_ERROR "The Windows build runs the x87 math on the x87 unit: it targets x86 and x64, without SCFA_SOFT_X87.")
endif()

# SCFA_TARGET_ARCH (x86 or x64) comes from cmake/ScfaPlatform.cmake.
if(SCFA_TARGET_ARCH STREQUAL "x64")
  enable_language(ASM_MASM)
  # CMake maps the Embedded debug format to ml64's -Zi, which llvm-ml64 does
  # not support and ignores with a warning; the object is the same without it.
  set(CMAKE_ASM_MASM_COMPILE_OPTIONS_MSVC_DEBUG_INFORMATION_FORMAT_Embedded "")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# --- Build-wide settings ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
# compile_commands.json for editors (VS Code's C/C++ extension, clangd).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static C/C++ runtime everywhere (/MT): no MSVCP140/VCRUNTIME140/api-ms-win-crt
# imports.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Checked iterators off in Debug as well, for every target, the dependencies' and the tests' too: the setting changes the
# size of every std container, and the linker refuses two values in one program (/failifmismatch).
add_compile_definitions($<$<CONFIG:Debug>:_ITERATOR_DEBUG_LEVEL=0>)
# CodeView in the objects (/Z7) - no shared compiler PDB for parallel builds to
# contend on; the linker writes the executable's PDB.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded)

# Exception handling is chosen per target (the engine needs /EHs, see
# src/CMakeLists.txt), so drop CMake's default /EHsc.
string(REGEX REPLACE "/EH[a-z-]+" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
# CMake's /W1-/W4 defaults are replaced per target.
string(REGEX REPLACE "/W[0-4]" "" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}")
string(REGEX REPLACE "/W[0-4]" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")

# --- Locations ------------------------------------------------------------------------
set(SCFA_DEPENDENCIES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies" CACHE PATH
    "Third-party tree (dependencies/ in the repository)")
# Submodules, pinned downloads and patches: see cmake/ScfaDependencies.cmake.
option(SCFA_FETCH_DEPENDENCIES "Fetch and patch dependencies/ at configure time" ON)
if(SCFA_FETCH_DEPENDENCIES)
  include(ScfaDependencies)
endif()
if(DEFINED ENV{DXSDK_DIR})
  file(TO_CMAKE_PATH "$ENV{DXSDK_DIR}" _scfa_dxsdk_default)
else()
  set(_scfa_dxsdk_default "C:/Program Files (x86)/Microsoft DirectX SDK (June 2010)")
endif()
string(REGEX REPLACE "/$" "" _scfa_dxsdk_default "${_scfa_dxsdk_default}")
set(SCFA_DXSDK_DIR "${_scfa_dxsdk_default}" CACHE PATH "DirectX SDK (June 2010): D3DX9, XACT3, X3DAudio")
if(NOT EXISTS "${SCFA_DXSDK_DIR}/Include/d3dx9.h")
  message(FATAL_ERROR "DirectX SDK (June 2010) not found: SCFA_DXSDK_DIR=${SCFA_DXSDK_DIR}")
endif()

# Every option of the compiler and the linker, before the first target: cmake/settings has them.
include(ScfaCompilerCache) # before them: it decides how a source is named, and the stored profile has these names
include(ScfaApplySettings)
include(ScfaCodegen)

# Server-authoritative sessions (docs/reference/SWITCHES.md, "Server mode"): the client's side of games
# on our servers (the launcher's, `/connectserver`). On by default: it runs only in such a game,
# and every other game is the same lockstep game. Off, the build contains none of it.
option(SCFA_SERVER_MODE "Build the client side of server-authoritative sessions (games on our servers)" ON)

# headless and the server link the simulation's objects out of scfa_engine (src/CMakeLists.txt, scfa_sim). Off, a build
# of them compiles all of scfa_engine first, the client's sources too. On, it compiles only the objects they link: the
# same objects, in the same order, by the same commands; such a build folder does not build the game. `scfa check
# --plan --same <off>=<on>` compares two build folders in exactly that, and nothing turns this on by itself.
option(SCFA_SIM_ALONE "A build folder for headless and the server alone: they wait for the objects they link only" OFF)

# The game starts only from inside itself: `/gpgnet` on the real command line is refused, so no outside program can
# start it and drive its lobby (moho/misc/StartupHelpers.cpp). Test builds for the multiplayer test rigs turn it on
# (build.ps1 -Name). Only that one file sees the define, so switching it rebuilds one object.
option(SCFA_EXTERNAL_LAUNCH_LINK "Test builds only: take the launcher link (/gpgnet) from the command line" OFF)
function(scfa_apply_external_launch_link)
  if(SCFA_EXTERNAL_LAUNCH_LINK)
    set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/moho/misc/StartupHelpers.cpp"
      APPEND PROPERTY COMPILE_DEFINITIONS SCFA_EXTERNAL_LAUNCH_LINK=1)
  endif()
endfunction()

# --- Dependencies (built here, /MT, read-only sources) ----------------------------------
add_subdirectory(cmake/deps/libjuice)
add_subdirectory(cmake/deps/libdatachannel)
add_subdirectory(cmake/deps/zlib)
add_subdirectory(cmake/deps/monocypher)
add_subdirectory(cmake/deps/zstd)
add_subdirectory(cmake/deps/freetype)
add_subdirectory(cmake/deps/msdfgen)
add_subdirectory(cmake/deps/lunasvg)
add_subdirectory(cmake/deps/meshoptimizer)
add_subdirectory(cmake/deps/googletest)
add_subdirectory(cmake/deps/directxtex)
add_subdirectory(cmake/deps/imgui)
add_subdirectory(cmake/deps/sdl3)

# --- Profiler (optional Tracy integration) --------------------------------------------
if(SCFA_ENABLE_TRACY)
  include(FetchContent)
  include(ScfaTools)
  scfa_library_of(_scfa_tracy tracy)
  FetchContent_Declare(tracy URL ${_scfa_tracy_URLS} URL_HASH SHA256=${_scfa_tracy_SHA256})
  # Tracy's own CMake builds the TracyClient target. A static client that only
  # collects while a profiler is connected.
  set(TRACY_ENABLE ON)
  set(TRACY_ON_DEMAND ON)
  set(TRACY_STATIC ON)
  FetchContent_MakeAvailable(tracy)
  # scfa_codegen's options, not a link to it: Tracy exports TracyClient, and an
  # export cannot reference scfa_codegen.
  target_compile_options(TracyClient PRIVATE $<TARGET_PROPERTY:scfa_codegen,INTERFACE_COMPILE_OPTIONS>)
  target_compile_definitions(TracyClient PRIVATE $<TARGET_PROPERTY:scfa_codegen,INTERFACE_COMPILE_DEFINITIONS>)
endif()

# --- Peer links (issue #229) -------------------------------------------------------------
add_subdirectory(src/netlink)
# FAF sign-in, HTTP and WebSocket for the map editor and the in-game launcher (.plans/ingame-launcher).
add_subdirectory(src/online)
# What the launcher and scfa-re-setup share to install and update the engine and FAF's game files (issue #648).
add_subdirectory(src/update)

# --- Engine -----------------------------------------------------------------------------
add_subdirectory(src)

# --- scfa-re-setup and the release signing tool (issue #648), on the engine's own code ---------------------------
add_subdirectory(tools/setup)
add_subdirectory(tools/release-sign)

# --- Tests ------------------------------------------------------------------------------
enable_testing()
add_subdirectory(tests)

# Old target names (faf_<name>) for scripts written before 2026-12-08.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/ScfaLegacyTargets.cmake")

scfa_check_settings()
