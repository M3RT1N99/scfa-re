# Added in our engine implementation (dedicated-server plan, Phase D; macOS milestone #271): the
# Linux and macOS builds.
#
# Included by the top-level CMakeLists.txt, in place of the Windows project, when the toolchain
# is cmake/toolchains/linux-clang-x64.cmake or macos-clang-arm64.cmake. Without
# SCFA_POSIX_CLIENT they build the headless simulation only (plan D2, G6): no window, render
# device, audio, movie, window-shell or Win32 code.
#
#   cmake --preset linux-clang-x64-release && cmake --build --preset linux-clang-x64-release
#   cmake --preset macos-clang-arm64-release && cmake --build --preset macos-clang-arm64-release
#
# The Android toolchains (cmake/toolchains/android-*.cmake) build the Linux project with the NDK
# against bionic, for arm64-v8a and x86_64: the targets their build presets name (headless,
# scfa_sim_math_tests, the four scfa_x87_*_tests, scfa-sim-link and the toolchain check), not the
# difffuzz dump (scfa_math_dump), which reads x86's cpuid.
#
#   cmake --preset android-arm64-release && cmake --build --preset android-arm64-release

# The game starts only from inside itself: `/gpgnet` on the real command line is refused (moho/misc/StartupHelpers.cpp).
# Test builds for the multiplayer test rigs turn it on.
option(SCFA_EXTERNAL_LAUNCH_LINK "Test builds only: take the launcher link (/gpgnet) from the command line" OFF)
if(SCFA_EXTERNAL_LAUNCH_LINK)
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/moho/misc/StartupHelpers.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS SCFA_EXTERNAL_LAUNCH_LINK=1)
endif()

if(NOT SCFA_PLATFORM_POSIX)
  message(FATAL_ERROR "cmake/ScfaPosix.cmake needs a Linux, macOS or Android toolchain (cmake/toolchains/linux-clang-x64.cmake, macos-clang-arm64.cmake, android-*.cmake).")
endif()
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Apple)?Clang$" OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
  message(FATAL_ERROR "The POSIX build expects clang with the GNU driver: use a linux-clang-*, macos-clang-* or android-* preset.")
endif()
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")

# --- Build-wide settings ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(SCFA_PLATFORM_ANDROID)
  # Android's executables link bionic dynamically, as every program on a device does (the
  # emulator's ARM translation runs no other kind). SCFA_ANDROID_STATIC_EXECUTABLES links it
  # statically, so the same file also runs on a Linux host of its architecture, which has
  # no Android dynamic linker: CI runs the tests there.
  option(SCFA_ANDROID_STATIC_EXECUTABLES "Link bionic statically, to run the executables on a Linux host" OFF)
  if(SCFA_ANDROID_STATIC_EXECUTABLES)
    string(APPEND CMAKE_EXE_LINKER_FLAGS " -static")
  endif()
endif()

# --- Locations ------------------------------------------------------------------------
set(SCFA_DEPENDENCIES_DIR "${PROJECT_SOURCE_DIR}/dependencies" CACHE PATH
    "Third-party tree (dependencies/ in the repository)")

include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
# CMake builds with the compiler that a folder was first configured with, whatever the toolchain file names now.
if(SCFA_PLATFORM_MACOS AND NOT CMAKE_CXX_COMPILER STREQUAL SCFA_MACOS_CLANGXX)
  message(FATAL_ERROR "${CMAKE_BINARY_DIR} was configured for another compiler, ${CMAKE_CXX_COMPILER}, and the build now "
    "takes ${SCFA_MACOS_CLANGXX}. Configure it with --fresh; a command of scfa does that by itself.")
endif()
# Every option of the compiler and the linker, before the first target: cmake/settings has them.
include(ScfaApplySettings)
include(ScfaCompilerCache) # after them: it lets the compiler open the profile that they chose
include(ScfaCodegen)
include(ScfaMemoryFunctions)
include(ScfaHandlerSizes)
# Not for Android, which counts as Linux here: its NDK brings a library of its own, for the phone's processor, and nobody
# has stripped that one.
if(SCFA_PLATFORM_LINUX AND NOT SCFA_PLATFORM_ANDROID)
  include(ScfaLinuxLibcxx)
endif()

# --- Toolchain check ------------------------------------------------------------------
# tests/linux/ToolchainCheck.cpp: data model, char signedness, no FMA
# contraction, exceptions through extern "C", threads, default x87 and SSE
# control words. Run it after a toolchain change; `ldd` on it shows the C++
# library is linked statically.
enable_testing()
add_executable(scfa-linux-toolchain-check "${PROJECT_SOURCE_DIR}/tests/linux/ToolchainCheck.cpp")
target_link_libraries(scfa-linux-toolchain-check PRIVATE scfa_codegen gtest_main)
target_include_directories(scfa-linux-toolchain-check PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME linux_toolchain COMMAND scfa-linux-toolchain-check)

# --- Language dialect ---------------------------------------------------------------------
# clang-cl compiles the Windows build with -fms-extensions -fms-compatibility
# -fms-compatibility-version=19.33 -fms-volatile, also under /permissive-
# (`clang-cl -### /permissive-`). Linux takes the Microsoft keywords and
# intrinsics (-fms-extensions) and volatile semantics (-fms-volatile), not
# -fms-compatibility: without a Windows target it stops defining __GNUC__,
# __STDC__, __EXCEPTIONS and __GXX_RTTI, which glibc, libc++ and boost read.
# Code that relies on Microsoft lookup rules (unqualified names from dependent
# bases) is fixed in the source instead. clang defines no _MSC_VER or _WIN32
# here, so platform code takes its POSIX branches.
#
# macOS builds as plain native C++ without the Microsoft keywords: the shared code's
# Microsoft spellings are defined in platform/PlatformDefines.h and PosixCompat.h instead.
# -fms-volatile stays on both: a volatile access is acquire/release, as MSVC makes it, which
# matters on ARM64's weaker memory ordering for code that publishes through volatile fields.

# --- Dependencies -----------------------------------------------------------------------
# Fetched and patched first (cmake/ScfaDependencies.cmake; its Windows-only ones are skipped), as
# adding one reads its tree (cmake/deps): zlib; Monocypher for the net channel
# (src/remote/net); zstd; GoogleTest; Mbed TLS and libplum for scfa_online (below). With
# SCFA_FETCH_DEPENDENCIES=OFF they must already be in dependencies/. Only Mbed TLS may be missing,
# and only in a build without the client, which then leaves scfa_online out.
option(SCFA_FETCH_DEPENDENCIES "Fetch and patch dependencies/ at configure time" ON)
if(SCFA_FETCH_DEPENDENCIES)
  set(SCFA_DEPENDENCIES_ONLY zlib monocypher zstd googletest mbedtls libplum xz)
  include(ScfaDependencies)
endif()
# zlib, with the Windows builds' source list.
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/zlib" "${CMAKE_BINARY_DIR}/deps/zlib")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/monocypher" "${CMAKE_BINARY_DIR}/deps/monocypher")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/zstd" "${CMAKE_BINARY_DIR}/deps/zstd")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/googletest" "${CMAKE_BINARY_DIR}/deps/googletest")
add_subdirectory("${PROJECT_SOURCE_DIR}/src/remote/net" "${CMAKE_BINARY_DIR}/remote/net")
add_executable(scfa_netchannel_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/remote/net/NetChannelTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/remote/net/StreamCompressionTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/remote/net/CarryTunnelTests.cpp")
target_link_libraries(scfa_netchannel_tests PRIVATE scfa_netchannel scfa_monocypher gtest_main)
add_executable(scfa_gamelink_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/remote/net/GameLinkTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/remote/net/MeetingTests.cpp")
target_link_libraries(scfa_gamelink_tests PRIVATE scfa_netchannel scfa_monocypher gtest_main)
add_test(NAME remote_netchannel COMMAND scfa_netchannel_tests)
add_test(NAME remote_gamelink COMMAND scfa_gamelink_tests)
# Sealed console lines (moho/console/ConsoleTrailSeal.h): only the standard library and Monocypher.
add_executable(scfa_console_trail_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/console/ConsoleTrailSealTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/console/ConsoleTrailSeal.cpp")
target_include_directories(scfa_console_trail_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_console_trail_tests PRIVATE scfa_monocypher gtest_main)
add_test(NAME console_trail_seal COMMAND scfa_console_trail_tests)
# The blur behind the interface's glass (moho/render/GlassBlur.h): only the standard library. Its shaders are
# compiled by the Windows build's scfa_renderscale_tests, which holds the same file.
add_executable(scfa_glass_blur_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/renderscale/GlassBlurTests.cpp")
target_include_directories(scfa_glass_blur_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_features(scfa_glass_blur_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_glass_blur_tests PRIVATE gtest_main)
add_test(NAME glass_blur COMMAND scfa_glass_blur_tests)

# --- scfa_sim ----------------------------------------------------------------------------
# The simulation's translation units (src/sim_sources.cmake), in the engine's
# order, as an object library: every object is linked, so every static
# initialiser runs, as in the Windows executable.
include("${PROJECT_SOURCE_DIR}/src/sources.cmake")
include("${PROJECT_SOURCE_DIR}/src/sim_sources.cmake")

# The Windows platform services (call stacks, crash-report paths, message
# boxes); the POSIX implementation of the same functions is plan WPL.5.
list(FILTER SCFA_SIM_SOURCES EXCLUDE REGEX "^moho/misc/WinPlatform\\.cpp$")
# The crash diagnostics on dbghelp, vectored exception handlers, minidumps and debug
# registers; scfa/core/diagnostics/posix/DiagnosticsPosix.cpp implements their headers.
list(FILTER SCFA_SIM_SOURCES EXCLUDE REGEX "^scfa/core/diagnostics/(CrashHooks|CrashReport|ProbeWatch)\\.cpp$")
# The lockstep transport (moho/net's connectors and sockets) calls platform::net (issue #259):
# the Winsock implementation is left out here, and the POSIX one is added to scfa_sim below.
list(FILTER SCFA_SIM_SOURCES EXCLUDE REGEX "^platform/windows/")

set(_scfa_sim_files "")
foreach(_src IN LISTS SCFA_SIM_SOURCES)
  if(IS_ABSOLUTE "${_src}")
    list(APPEND _scfa_sim_files "${_src}")
  else()
    list(APPEND _scfa_sim_files "${PROJECT_SOURCE_DIR}/src/${_src}")
  endif()
endforeach()
list(LENGTH _scfa_sim_files _scfa_sim_count)
message(STATUS "scfa_sim: ${_scfa_sim_count} translation units")

file(WRITE "${CMAKE_BINARY_DIR}/win32-alias/windows.h" "#pragma once\n#include <Windows.h>\n")

# Whether the checkout lies on a disk that takes Windows.h and windows.h for one file. It is the disk that decides and
# not the system: a Mac has both kinds, and Linux meets this one in WSL, where it reads a disk of Windows.
set(SCFA_DISK_IGNORES_CASE OFF)
if(EXISTS "${PROJECT_SOURCE_DIR}/cmakelists.TXT")
  set(SCFA_DISK_IGNORES_CASE ON)
endif()

# The wire format of server-authoritative sessions (remote/sources.cmake, SCFA_REMOTE_SOURCES),
# after the engine's sources as in the Windows server-mode build: headless's wire checks
# use it, and the Linux game server will.
include("${PROJECT_SOURCE_DIR}/src/remote/sources.cmake")
# The client half too (SCFA_REMOTE_CLIENT_SOURCES), as Windows' server-mode scfa_engine links it:
# sim-side server-mode code (SetFocusArmy's driver lookup) calls into it.
foreach(_src IN LISTS SCFA_REMOTE_SOURCES SCFA_REMOTE_CLIENT_SOURCES)
  list(APPEND _scfa_sim_files "${PROJECT_SOURCE_DIR}/src/${_src}")
endforeach()

# On ARM64 one instruction joins a product and a minus, and turns the sign of a NaN that a PC leaves alone. No program has
# one in the simulation: cmake/ScfaCheckNanSign.cmake looks at the linked machine code, in seconds. With SHARED_WITH_DRAWING
# only at the functions that the objects of the simulation and of its software x87 define. Only an optimized build says it.
function(scfa_check_nan_sign _target)
  if(NOT SCFA_ARCH_ARM64)
    return()
  endif()
  # On a Windows host Git brings it, beside the programs in PATH.
  find_program(SCFA_GREP grep HINTS "$ENV{ProgramFiles}/Git/usr/bin")
  mark_as_advanced(SCFA_GREP)
  if(NOT SCFA_GREP OR NOT CMAKE_OBJDUMP OR NOT CMAKE_NM)
    message(FATAL_ERROR "An ARM64 build looks at its machine code (cmake/ScfaCheckNanSign.cmake) with grep "
      "('${SCFA_GREP}'), llvm-objdump ('${CMAKE_OBJDUMP}') and llvm-nm ('${CMAKE_NM}'). Install what is missing, or name "
      "it: -DSCFA_GREP=<path>, -DCMAKE_OBJDUMP=<path>, -DCMAKE_NM=<path>. On Windows Git has grep in usr/bin.")
  endif()
  set(_options "-DOBJDUMP=${CMAKE_OBJDUMP}" "-DGREP=${SCFA_GREP}" "-DPROGRAM=$<TARGET_FILE:${_target}>")
  if("${ARGN}" STREQUAL "SHARED_WITH_DRAWING")
    set(_objects "${CMAKE_CURRENT_BINARY_DIR}/nan-sign-objects-$<CONFIG>.txt")
    set(_simulation "$<TARGET_OBJECTS:scfa_sim>;$<TARGET_OBJECTS:scfa_x87_soft>")
    file(GENERATE OUTPUT "${_objects}" CONTENT "\"$<JOIN:$<FILTER:${_simulation},EXCLUDE,[.]pch$>,\"\n\">\"\n")
    list(APPEND _options "-DNM=${CMAKE_NM}" "-DSIMULATION=${_objects}")
  endif()
  add_custom_command(TARGET ${_target} POST_BUILD
    COMMAND "$<IF:$<CONFIG:Debug>,${CMAKE_COMMAND};-E;true,${CMAKE_COMMAND};${_options};-P;${PROJECT_SOURCE_DIR}/cmake/ScfaCheckNanSign.cmake>"
    COMMAND_EXPAND_LISTS
    COMMENT "Checking the machine code of ${_target} for a joined product and minus"
    VERBATIM)
endfunction()

add_library(scfa_sim OBJECT ${_scfa_sim_files})
# Its compile and link settings, which targets built from a few sim sources
# (tests/sim_math) share without depending on every scfa_sim object.
add_library(scfa_sim_settings INTERFACE)
target_link_libraries(scfa_sim PUBLIC scfa_sim_settings)

# The git commit for scfa/core/diagnostics/BuildInfo.cpp, read on every build.
include(ScfaBuildInfo)
if(SCFA_PLATFORM_MACOS)
  scfa_build_info(scfa_sim ${SCFA_TARGET_ARCH}-macos)
elseif(SCFA_PLATFORM_ANDROID)
  scfa_build_info(scfa_sim ${SCFA_TARGET_ARCH}-android)
else()
  scfa_build_info(scfa_sim ${SCFA_TARGET_ARCH}-linux)
endif()

# The x87 math: its implementation and its checks.
include(ScfaX87)
# scfa::gal::Math without D3DX (plan WPR.12; Windows' scfa_main links it too, #317).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/scfa/gal/MatrixPortable.cpp")
# The Win32 calls the shared code makes, on POSIX (plan WPL.5).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/Win32Shim.cpp")
# The system services the shim and the diagnostics read, per system (/proc on Linux, Mach on macOS).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/SystemPosix.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/GiveWay.cpp" "${PROJECT_SOURCE_DIR}/src/platform/posix/LoaderLift.cpp")
# What this process uses and how much memory the computer has (platform/ProcessUsage.h), for the client's panel and the
# Lua collector. Android has the Linux kernel, so the same one. Windows has its own in src/sources.cmake.
if(SCFA_PLATFORM_MACOS)
  target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/macos/ProcessUsageMacos.cpp")
else()
  target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/linux/ProcessUsageLinux.cpp")
endif()
if(SCFA_PLATFORM_MACOS) # the Trash
  target_link_libraries(scfa_sim PUBLIC "$<LINK_LIBRARY:FRAMEWORK,Foundation,CoreFoundation>" objc)
endif()
# platform::net (src/platform/Net.h) on BSD sockets, for moho/net's lockstep transport (issue #259).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/NetPosix.cpp")
# Android's stack walks for the diagnostics below: bionic declares backtrace(3) from API level 33
# only (platform/posix/Backtrace.h).
if(SCFA_PLATFORM_ANDROID)
  target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/Backtrace.cpp")
endif()
# The crash diagnostics' headers on POSIX (plan WPL.5).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/scfa/core/diagnostics/posix/DiagnosticsPosix.cpp")
# moho/misc/WinPlatform.cpp's platform services (call stacks, error text, message boxes) and
# the type_info of client classes the sim names (plan WPL.5).
target_sources(scfa_sim PRIVATE
  "${PROJECT_SOURCE_DIR}/src/moho/misc/posix/PlatformPosix.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/posix/ClientTypeInfoPosix.cpp")
# Every thread's floating-point control state as on Windows x64 (plan WPL.9), the main thread's
# from a constructor. On x86-64 every other thread's x87 control word and MXCSR from
# pthread_create, wrapped in every program that links the sim (lld --wrap; Linux starts threads
# at x87 precision 64). On ARM64 a new thread starts at FPCR 0, the simulation's value: macOS's
# default, and on Linux (Android) its creator's, which is 0 for the engine's threads; every
# simulation thread loads it again (platform/X87Precision.h).
# The wrapper also starts a thread with the process's CPUs rather than its creator's, on every
# architecture of Linux and Android: https://github.com/Draiget/scfa-re/issues/633
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/FpEnvPosix.cpp")
if(NOT SCFA_PLATFORM_MACOS)
  target_link_options(scfa_sim_settings INTERFACE "-Wl,--wrap=pthread_create")
endif()

# The Windows build's engine definitions without the Win32 ones (WIN32,
# _WINDOWS, WIN32_LEAN_AND_MEAN, UNICODE, _CRT_*).
target_compile_definitions(scfa_sim_settings INTERFACE
  LUAPLUS_LIB LUA_NUMBER=float
  # The server-mode build, as Windows' scfa_engine with SCFA_SERVER_MODE (src/CMakeLists.txt):
  # the Linux programs are the server and the replay runner.
  SCFA_SERVER_MODE=1)
target_include_directories(scfa_sim_settings INTERFACE
  "${PROJECT_SOURCE_DIR}/src"
  # <Windows.h> and <intrin.h> for the shared code (plan WPL.5), and <windows.h>, the
  # spelling some files use (the file system is case-sensitive here).
  "${PROJECT_SOURCE_DIR}/src/platform/posix/win32"
  "${CMAKE_BINARY_DIR}/win32-alias"
  "${SCFA_DEPENDENCIES_DIR}/zlib")
target_link_libraries(scfa_sim_settings INTERFACE scfa_codegen)
target_link_libraries(scfa_sim PUBLIC scfa_zlib scfa_monocypher scfa_zstd)
# The client half of server mode (remote/client/ServerConnect.cpp, /connectserver) holds the channel to the server:
# every program built from scfa_sim links the net channel, as Windows' server-mode scfa_main does.
target_link_libraries(scfa_sim PUBLIC scfa_netchannel)
# dlopen/dlsym (Win32Shim's LoadLibrary) and dladdr (symbol names in call stacks): part of
# glibc's libc since 2.34 and of macOS's libSystem, libdl on bionic.
if(SCFA_PLATFORM_ANDROID)
  target_link_libraries(scfa_sim_settings INTERFACE ${CMAKE_DL_LIBS})
endif()

scfa_options_for(_scfa_sim_options compile own ours)
target_compile_options(scfa_sim_settings INTERFACE ${_scfa_sim_options})
scfa_options_for(_scfa_options compile interpreter)
foreach(_src IN LISTS SCFA_INTERPRETER_SOURCES)
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/${_src}" APPEND PROPERTY COMPILE_OPTIONS ${_scfa_options})
endforeach()
target_compile_definitions(scfa_sim_settings INTERFACE $<$<BOOL:${SCFA_PLATFORM_MACOS}>:SCFA_NATIVE_DIALECT=1>)

include(ScfaPrecompiledHeaders)
scfa_precompile(scfa_sim)

# --- The game client (issue #255, macOS #273) ------------------------------------------------
option(SCFA_POSIX_CLIENT "Build the Linux / macOS / Android game client" OFF)
# The option's earlier name, which existing command lines and workflows pass.
option(SCFA_LINUX_CLIENT "Old name of SCFA_POSIX_CLIENT" OFF)
if(SCFA_POSIX_CLIENT OR SCFA_LINUX_CLIENT)
  include(ScfaPosixClient)
endif()

# --- scfa_online (in-game launcher plan) ------------------------------------------------------
# FAF's sign-in and lobby, HTTPS and WebSocket on Mbed TLS (src/online, src/platform/posix): in every Linux / macOS
# build, built only for what asks for it (scfa_online_tests, scfa_online_probe, and the client once it links them).
# Without the Mbed TLS download (SCFA_FETCH_DEPENDENCIES=OFF, or no network) a build without the client leaves them out;
# the client links scfa_online, so there cmake/deps/mbedtls stops with what to fetch.
if(TARGET scfa_mbedtls OR EXISTS "${SCFA_DEPENDENCIES_DIR}/mbedtls/library/ssl_tls.c" OR SCFA_POSIX_CLIENT
   OR SCFA_LINUX_CLIENT)
  if(NOT TARGET scfa_mbedtls)
    add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/mbedtls" "${CMAKE_BINARY_DIR}/deps/mbedtls" EXCLUDE_FROM_ALL)
  endif()
  add_subdirectory("${PROJECT_SOURCE_DIR}/src/online" "${CMAKE_BINARY_DIR}/online" EXCLUDE_FROM_ALL)
  # What the launcher and scfa-re-setup share (issue #648), and scfa-re-setup itself.
  add_subdirectory("${PROJECT_SOURCE_DIR}/src/update" "${CMAKE_BINARY_DIR}/update" EXCLUDE_FROM_ALL)
  # Forged Alliance's files from Steam, for scfa-re-setup and the Android app (issue #1355).
  if(NOT TARGET scfa_steampipe) # the Android client adds it for its import library (ScfaPosixClient.cmake)
    add_subdirectory("${PROJECT_SOURCE_DIR}/src/steampipe" "${CMAKE_BINARY_DIR}/steampipe" EXCLUDE_FROM_ALL)
  endif()
  add_subdirectory("${PROJECT_SOURCE_DIR}/tools/setup" "${CMAKE_BINARY_DIR}/setup")
  add_subdirectory("${PROJECT_SOURCE_DIR}/tools/release-sign" "${CMAKE_BINARY_DIR}/release-sign")
  add_executable(scfa_online_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/online/OnlineTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/LauncherHandoffTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/DiscordPresenceTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/HostedGameTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/SimulatingProgramTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/LiveOptionsTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/LiveOptions.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/ReplayFileTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/ReplayFile.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/HostReachTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/MasterRoomsTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/UpdateRulesTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/MapGeneratorTests.cpp" "${PROJECT_SOURCE_DIR}/src/moho/app/MapGenerator.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/FetchedFilesTests.cpp" "${PROJECT_SOURCE_DIR}/src/moho/app/FetchedFiles.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/KeptReplaysTests.cpp" "${PROJECT_SOURCE_DIR}/src/moho/app/KeptReplays.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/ResumableDownloadTests.cpp" "${PROJECT_SOURCE_DIR}/tests/online/TlsThreadingTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/SteamLinkTests.cpp" "${PROJECT_SOURCE_DIR}/tests/online/LanFilesTests.cpp" "${PROJECT_SOURCE_DIR}/tests/online/PhoneShareTests.cpp"
    "${PROJECT_SOURCE_DIR}/src/moho/app/SharedMods.cpp" "${PROJECT_SOURCE_DIR}/tests/online/QrCodeTests.cpp")
  target_include_directories(scfa_online_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_compile_definitions(scfa_online_tests PRIVATE "SCFA_SAMPLES_DIR=\"${PROJECT_SOURCE_DIR}/tests/samples\"")
  target_link_libraries(scfa_online_tests PRIVATE scfa_online scfa_update scfa_mbedtls gtest_main scfa_zlib scfa_zstd)
  # A hosted game, its server and a joining game without the engine, for tools/meeting-test/run.sh (issue #802).
  add_executable(scfa_meeting_test EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/meeting-test/MeetMain.cpp")
  target_include_directories(scfa_meeting_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_meeting_test PRIVATE scfa_online scfa_netchannel)
  add_dependencies(scfa_online_tests scfa_meeting_test) # so the Linux job sees when it no longer builds
  # The Steam client's library and overlay, as stand-ins the Steam status loads (issue #560, SteamLinkTests.cpp).
  add_library(scfa_fake_steamclient MODULE EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/online/FakeSteamClient.cpp")
  add_library(scfa_fake_steamoverlay MODULE EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/online/FakeSteamOverlay.cpp")
  foreach(_fake scfa_fake_steamclient scfa_fake_steamoverlay)
    target_include_directories(${_fake} PRIVATE "${PROJECT_SOURCE_DIR}/src")
  endforeach()
  add_dependencies(scfa_online_tests scfa_fake_steamclient scfa_fake_steamoverlay)
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/tests/online/SteamLinkTests.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "SCFA_FAKE_STEAMCLIENT=\"$<TARGET_FILE:scfa_fake_steamclient>\""
    "SCFA_FAKE_STEAMOVERLAY=\"$<TARGET_FILE:scfa_fake_steamoverlay>\"")
  include("${PROJECT_SOURCE_DIR}/cmake/ScfaTestParts.cmake")
  scfa_add_test_in_parts(online 4 scfa_online_tests) # most of its time is waiting
  # scfa-re-setup and scfa_update (issue #648).
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/setup" "${CMAKE_BINARY_DIR}/setup-tests")
else()
  message(STATUS "scfa_online: left out, no Mbed TLS in ${SCFA_DEPENDENCIES_DIR}/mbedtls (cmake -P cmake/ScfaDependencies.cmake)")
endif()

# --- scfa_sim_math_tests (plan WPL.23) ---------------------------------------------------
# The golden sim-math tests (tests/sim_math) on every scfa_sim object, as Windows runs
# them on scfa_engine: every golden case, the pathfinder's and the random stream's too.
add_executable(scfa_sim_math_tests "${PROJECT_SOURCE_DIR}/tests/sim_math/SimMathTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim_math/SimKernelTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim_math/CrtMathPathTests.cpp")
target_link_libraries(scfa_sim_math_tests PRIVATE scfa_sim gtest)
set_property(SOURCE "${PROJECT_SOURCE_DIR}/tests/sim_math/SimMathTests.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
  SCFA_SIM_MATH_GOLDEN="${PROJECT_SOURCE_DIR}/tests/sim_math/golden.txt")
# The platform's recorded differences from the golden file, named as the test names the platform.
if(SCFA_PLATFORM_MACOS)
  set(_scfa_sim_math_known "${PROJECT_SOURCE_DIR}/tests/sim_math/known_macos-${SCFA_TARGET_ARCH}.txt")
elseif(SCFA_PLATFORM_ANDROID)
  set(_scfa_sim_math_known "${PROJECT_SOURCE_DIR}/tests/sim_math/known_android-${SCFA_TARGET_ARCH}.txt")
else()
  set(_scfa_sim_math_known "${PROJECT_SOURCE_DIR}/tests/sim_math/known_linux-${SCFA_TARGET_ARCH}.txt")
endif()
if(EXISTS "${_scfa_sim_math_known}")
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/tests/sim_math/SimMathTests.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    SCFA_SIM_MATH_KNOWN="${_scfa_sim_math_known}")
endif()
set(_scfa_sim_math_args "${PROJECT_SOURCE_DIR}/tests/sim_math/golden.txt")
if(EXISTS "${_scfa_sim_math_known}")
  list(APPEND _scfa_sim_math_args --known "${_scfa_sim_math_known}")
endif()
# An Android build checks after the build only with a CMAKE_CROSSCOMPILING_EMULATOR. Otherwise its
# tests run where the target runs: a device, the emulator, or a Linux host of its architecture
# with SCFA_ANDROID_STATIC_EXECUTABLES, as CI runs them.
if(NOT SCFA_PLATFORM_ANDROID OR CMAKE_CROSSCOMPILING_EMULATOR)
  add_custom_command(TARGET scfa_sim_math_tests POST_BUILD
    COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} "$<TARGET_FILE:scfa_sim_math_tests>" ${_scfa_sim_math_args}
    COMMENT "Checking the simulation's arithmetic against tests/sim_math/golden.txt"
    VERBATIM)
endif()
add_test(NAME sim_math COMMAND scfa_sim_math_tests ${_scfa_sim_math_args})

# --- scfa_math_types_tests --------------------------------------------------------------
# The C library's transcendental cases are compared on Windows x64 only.
add_executable(scfa_math_types_tests "${PROJECT_SOURCE_DIR}/tests/math_types/MathTypesTests.cpp")
target_link_libraries(scfa_math_types_tests PRIVATE scfa_sim gtest)
set(_scfa_math_types_golden "${PROJECT_SOURCE_DIR}/tests/math_types/golden.txt")
if(NOT SCFA_PLATFORM_ANDROID OR CMAKE_CROSSCOMPILING_EMULATOR)
  add_custom_command(TARGET scfa_math_types_tests POST_BUILD
    COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} "$<TARGET_FILE:scfa_math_types_tests>" "${_scfa_math_types_golden}"
    COMMENT "Checking the geometry types against tests/math_types/golden.txt"
    VERBATIM)
endif()
add_test(NAME math_types COMMAND scfa_math_types_tests "${_scfa_math_types_golden}")

# --- scfa_math_dump (plan WPR.21) --------------------------------------------------------
# The difffuzz targets on every scfa_sim object, as Windows builds them on scfa_engine.
set(SCFA_MATH_DUMP_ENGINE scfa_sim)
include("${PROJECT_SOURCE_DIR}/tools/difffuzz/dump.cmake")

# --- scfa-sim-link -----------------------------------------------------------------------
# Every scfa_sim object linked into one executable with no entry point of its
# own, to list what the simulation references outside itself (plan WPL.3):
# `cmake --build ... --target scfa-sim-link` fails with that list until it is
# empty.
add_executable(scfa-sim-link "${PROJECT_SOURCE_DIR}/tests/linux/SimLinkMain.cpp")
target_link_libraries(scfa-sim-link PRIVATE scfa_sim)

# --- headless (plan WPL.7) --------------------------------------------------------------
# The headless replay runner on Linux: headless/sources.cmake on every scfa_sim object, as on
# Windows (a plain Lua state for sync packets and launch configs, no window-shell entry, no
# userInit.lua). Linux has one architecture, so the file is `headless`, without the
# Windows x64 build's `_x64`.
include("${PROJECT_SOURCE_DIR}/src/headless/sources.cmake")
set(_scfa_headless_files "")
foreach(_src IN LISTS SCFA_HEADLESS_SOURCES SCFA_HEADLESS_RECORDING_SOURCES)
  list(APPEND _scfa_headless_files "${PROJECT_SOURCE_DIR}/src/${_src}")
endforeach()
add_executable(headless ${_scfa_headless_files}
  "${PROJECT_SOURCE_DIR}/src/headless/ReplayTargetAudit.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/SeatIntake.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomRelay.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomScriptData.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomSignaller.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerNet.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerViews.cpp"
)
target_compile_definitions(headless PRIVATE SCFA_HEADLESS_NET=1)
target_link_libraries(headless PRIVATE scfa_netchannel scfa_monocypher)
target_link_libraries(headless PRIVATE scfa_sim)
scfa_check_start_order(headless)
scfa_check_memory_functions(headless)
scfa_check_handler_sizes(headless)
target_compile_definitions(headless PRIVATE SCFA_SERVER_MODE=1)
scfa_check_nan_sign(headless)
# Issue #529: headless as one player of a live lockstep game (`--live-match`, src/headless/LiveLockstep.cpp) links
# the other players over the game's native links (src/netlink on libjuice and libdatachannel), as the client does.
# Off by default: it needs those downloads, and only the network comparison (tools/netcompare) uses it.
option(SCFA_HEADLESS_LIVE "headless: the live lockstep player (--live-match), on the native links" OFF)
if(SCFA_HEADLESS_LIVE)
  if(NOT TARGET scfa_netlink)
    if(SCFA_FETCH_DEPENDENCIES)
      set(SCFA_DEPENDENCIES_ONLY libjuice libdatachannel usrsctp plog mbedtls)
      include(ScfaDependencies)
    endif()
    add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/libjuice" "${CMAKE_BINARY_DIR}/deps/libjuice")
    add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/libdatachannel" "${CMAKE_BINARY_DIR}/deps/libdatachannel")
    add_subdirectory("${PROJECT_SOURCE_DIR}/src/netlink" "${CMAKE_BINARY_DIR}/netlink")
  endif()
  target_link_libraries(headless PRIVATE scfa_netlink)
  target_compile_definitions(headless PRIVATE SCFA_HEADLESS_LIVE=1)
  # The name a game without the live player inside looks for beside itself (moho/app/SimulateStart.cpp). The Linux and
  # macOS clients have it inside (cmake/ScfaPosixClient.cmake), whatever this option says.
  add_custom_command(TARGET headless POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:headless>" "$<TARGET_FILE_DIR:headless>/headless_live"
    VERBATIM)
endif()
if(TARGET scfa_netlink)
  # The links' own tests (tests/CMakeLists.txt builds them on Windows), with their own main (--bind, --marker):
  # wherever the links are built, for the client or for headless.
  add_executable(scfa_netlink_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/netlink/NetlinkTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/netlink/RelayPairingTests.cpp" "${PROJECT_SOURCE_DIR}/tests/netlink/GameCountersTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/netlink/ThreadPlacerTests.cpp" "${PROJECT_SOURCE_DIR}/tests/netlink/DelayedSenderTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/netlink/RelayPairingProbe.c")
  # The probe alone reads libjuice's internal headers.
  set_source_files_properties("${PROJECT_SOURCE_DIR}/tests/netlink/RelayPairingProbe.c" PROPERTIES
    INCLUDE_DIRECTORIES "${SCFA_DEPENDENCIES_DIR}/libjuice/src;${SCFA_DEPENDENCIES_DIR}/libjuice/include/juice")
  target_link_libraries(scfa_netlink_tests PRIVATE scfa_netlink scfa_codegen gtest)
  # On this address, as a firewall can drop what comes to all addresses, and on macOS asks the user first.
  add_test(NAME netlink COMMAND scfa_netlink_tests --bind 127.0.0.1)
  # The program's one thread for delayed copies is placed by the first test that uses it, so each of these has a process
  # of its own; in the run of all they skip.
  foreach(_scfa_alone DelayedCopyCloseFromAnotherThreadWaitsForThePlacer DelayedCopyPlacerClosingItsOwnLinkSkipsTheSend)
    add_test(NAME netlink_${_scfa_alone} COMMAND scfa_netlink_tests --gtest_filter=*.${_scfa_alone})
    set_tests_properties(netlink_${_scfa_alone} PROPERTIES FAIL_REGULAR_EXPRESSION "SKIPPED;Running 0 tests")
  endforeach()
endif()

# --- server (plan WP1.1) --------------------------------------------------------------------
# The dedicated server, Linux only (plan D2): the sim, and what `headless` shares for loading a game.
add_executable(server
  "${PROJECT_SOURCE_DIR}/src/server/ServerMain.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ControlChannel.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ControlListener.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RestListener.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ArmyBoard.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ReplayLog.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ObserverListener.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/LiveReplaySender.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/SeatIntake.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomRelay.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomScriptData.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomSignaller.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/HostedLaunch.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerNet.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerViews.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpEncoder.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpRouter.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpRecorder.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RecoveryFeed.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SessionLoad.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/ReplayLuaState.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/StateDigest.cpp"
  "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp"
)
target_link_libraries(server PRIVATE scfa_sim scfa_netchannel scfa_monocypher)
scfa_check_nan_sign(server)
scfa_check_start_order(server)
scfa_check_memory_functions(server)
scfa_check_handler_sizes(server)
target_compile_definitions(server PRIVATE SCFA_SERVER_MODE=1)

add_executable(scfa_server_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/server/SpeedWatchTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/NftablesTests.cpp")
target_include_directories(scfa_server_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_server_tests PRIVATE scfa_netchannel scfa_monocypher gtest_main)
add_test(NAME server_speed_watch COMMAND scfa_server_tests)

add_executable(scfa_seat_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/server/SeatTests.cpp" "${PROJECT_SOURCE_DIR}/src/server/SeatIntake.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/ControlChannelTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/ReplayLogTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/ArmyBoardTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/ListenerLimitTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/SaveVoteTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/RecoveryTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/HostedLaunchTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/ServerViewsTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/server/StandingGameTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerNet.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerViews.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpEncoder.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpRouter.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpRecorder.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RecoveryFeed.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ArmyBoard.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ObserverListener.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ControlChannel.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ControlListener.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RestListener.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ReplayLog.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/LiveReplaySender.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomRelay.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomScriptData.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomSignaller.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/HostedLaunch.cpp"
  "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp")
target_link_libraries(scfa_seat_tests PRIVATE scfa_sim scfa_netchannel scfa_monocypher gtest_main)
target_compile_definitions(scfa_seat_tests PRIVATE SCFA_SERVER_MODE=1)
add_test(NAME server_seat COMMAND scfa_seat_tests)

# Plan WP17.2: a client of the control API, for operators and tests.
add_executable(scfa_server_control EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/server-control/ControlMain.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ControlChannel.cpp")
target_include_directories(scfa_server_control PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_server_control PRIVATE scfa_netchannel scfa_monocypher)
scfa_ours(scfa_server_control)

add_executable(scfa_server_probe EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/server-probe/ProbeMain.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomScriptData.cpp"
  "${PROJECT_SOURCE_DIR}/tools/server-probe/ProbeRebuild.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SessionLoad.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/ReplayLuaState.cpp")
target_link_libraries(scfa_server_probe PRIVATE scfa_sim scfa_netchannel scfa_monocypher)
target_compile_definitions(scfa_server_probe PRIVATE SCFA_SERVER_MODE=1)

# --- scfa_remote_tests -------------------------------------------------------------------
# The wire format's tests (tests/remote/WireTests.cpp) on the Linux objects, as Windows'
# server-mode build runs them on scfa_engine.
add_executable(scfa_remote_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/remote/WireTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/remote/EffectHostingTests.cpp"
  # Plan WP12.2: the launcher's connection string and the commands a game on a game server ignores.
  "${PROJECT_SOURCE_DIR}/tests/remote/LaunchPathTests.cpp"
  # The Lua Sync routing policy as a file, and the committed policy against the compiled table.
  "${PROJECT_SOURCE_DIR}/tests/remote/SyncPolicyTests.cpp"
  # Plan WP6.9: the server's view audit (srv_ViewAudit).
  "${PROJECT_SOURCE_DIR}/tests/remote/ViewAuditTests.cpp"
  # Plan WP5.14: the command-records lane, the server's per-view routes and the client's applier.
  "${PROJECT_SOURCE_DIR}/tests/remote/CommandLaneTests.cpp"
  # The decals and sounds lanes: their framing, the server's per-army decal routes, the client's receiver.
  "${PROJECT_SOURCE_DIR}/tests/remote/DecalSoundLaneTests.cpp"
  # Issue #795: the path lane: its bytes, the server's per-client sender, a route's corners.
  "${PROJECT_SOURCE_DIR}/tests/remote/PathLaneTests.cpp"
  # The client's walk lead: a looping track moved on a pose's bones.
  "${PROJECT_SOURCE_DIR}/tests/remote/AnimationTracksTests.cpp"
  # What a view gets of another army's unit's pose, and who sees the unit.
  "${PROJECT_SOURCE_DIR}/tests/remote/PoseTrackerTests.cpp"
  # Own shots made while their unit is shown ahead.
  "${PROJECT_SOURCE_DIR}/tests/remote/ShotLeadTests.cpp"
  # A game client's UI edits of orders, held until the server's data has their commands.
  "${PROJECT_SOURCE_DIR}/tests/remote/CommandCookiesTests.cpp"
  # The state digest's Lua Sync part: equal in two processes though tostring's addresses differ (issue #637).
  "${PROJECT_SOURCE_DIR}/tests/remote/StateDigestTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/StateDigest.cpp"
  # The server's content tables by name, and units a client has no blueprint for.
  "${PROJECT_SOURCE_DIR}/tests/remote/ContentNamesTests.cpp"
  # What a view's client gets of a contact its army never saw.
  "${PROJECT_SOURCE_DIR}/tests/remote/UnknownContactsTests.cpp"
  # What engineers go for first on an attack-move or a patrol.
  "${PROJECT_SOURCE_DIR}/tests/remote/FirstTargetsTests.cpp"
  # Where the client says an own unit has room.
  "${PROJECT_SOURCE_DIR}/tests/remote/GuessRouteTests.cpp"
  # What headless's --bot-obs tells of a team, and what it keeps of the enemy's.
  "${PROJECT_SOURCE_DIR}/tests/remote/BotTeamViewTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/BotTeamView.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/BotObsText.cpp"
  # Plan WP9.5: a beam's create parameters from the server's recorder, through the lane, into the client's beam.
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpEncoder.cpp" "${PROJECT_SOURCE_DIR}/src/server/EffectOpRecorder.cpp")
target_link_libraries(scfa_remote_tests PRIVATE scfa_sim gtest_main)
target_compile_definitions(scfa_remote_tests PRIVATE SCFA_SERVER_MODE=1)
set_property(SOURCE "${PROJECT_SOURCE_DIR}/tests/remote/SyncPolicyTests.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
  SCFA_SYNC_POLICY_DIR="${PROJECT_SOURCE_DIR}/tools/sync-routing/policy")
add_test(NAME remote_wire COMMAND scfa_remote_tests)
# The Sync routing policy generator (tools/sync-routing/policy_gen.py) and its acceptance rule.
find_program(SCFA_PYTHON3 NAMES python3 python)
if(SCFA_PYTHON3)
  add_test(NAME sync_policy_gen COMMAND "${SCFA_PYTHON3}" "${PROJECT_SOURCE_DIR}/tools/sync-routing/test_policy_gen.py")
endif()

# One argument in a command line as CommandLineToArgvW reads it back (src/platform/CommandLineQuote.h), and the
# Win32 shim's GetCommandLine over it: started with an argument holding a space and one holding a quote.
add_executable(scfa_command_line_quote_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/platform/CommandLineQuoteTests.cpp")
target_link_libraries(scfa_command_line_quote_tests PRIVATE scfa_sim gtest_main)
add_test(NAME command_line_quote COMMAND scfa_command_line_quote_tests "two words" "a\"b")
# The bits of a NaN are a PC's on every machine (src/platform/NanSign.h, issue #978).
add_executable(scfa_nan_sign_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/platform/NanSignTests.cpp")
target_include_directories(scfa_nan_sign_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_nan_sign_tests PRIVATE gtest_main)
target_compile_definitions(scfa_nan_sign_tests PRIVATE "SCFA_NAN_SIGN_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
add_test(NAME nan_sign COMMAND scfa_nan_sign_tests)
# platform::net on BSD sockets (issue #259): loopback sockets and the socket events moho/net's
# lockstep transport waits on.
add_executable(scfa_platform_net_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/PlatformNetTests.cpp")
target_link_libraries(scfa_platform_net_tests PRIVATE scfa_sim gtest_main)
add_test(NAME platform_net COMMAND scfa_platform_net_tests)
# What the lobby puts on the wire for another player (LOBMSG_NewPeer), as Windows runs it: the
# Windows game's bytes, which an LP64 u_long does not have.
add_executable(scfa_lobby_wire_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/MatchLobbyWireTests.cpp")
target_link_libraries(scfa_lobby_wire_tests PRIVATE scfa_sim gtest_main)
add_test(NAME lobby_wire COMMAND scfa_lobby_wire_tests)
# Who simulates and who carries whom in a game where the slower PCs are carried (moho/net/CarryChoice.h, issue #722).
add_executable(
  scfa_carry_choice_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/CarryChoiceTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/net/CarryPlanTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/net/StateVoteTests.cpp"
)
target_link_libraries(scfa_carry_choice_tests PRIVATE scfa_sim gtest_main)
add_test(NAME carry_choice COMMAND scfa_carry_choice_tests)
# A multiplayer save passed over the lobby link (moho/net/SessionSave.cpp, issue #576).
add_executable(scfa_session_save_transfer_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/SessionSaveTransferTests.cpp")
target_link_libraries(scfa_session_save_transfer_tests PRIVATE scfa_sim gtest_main)
add_test(NAME session_save_transfer COMMAND scfa_session_save_transfer_tests)
# Recon blip records: entity update scroll snapshots, and the blip max health a multiplayer save keeps (issue #578).
add_executable(scfa_recon_scroll_packet_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/ReconScrollPacketTests.cpp")
target_link_libraries(scfa_recon_scroll_packet_tests PRIVATE scfa_sim gtest_main)
add_test(NAME recon_scroll_packet COMMAND scfa_recon_scroll_packet_tests)
# Allied intel range-ring sync overrides (moho/sim/UnitUpdateFill.h).
add_executable(scfa_allied_range_rings_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/AlliedRangeRingsTests.cpp")
target_link_libraries(scfa_allied_range_rings_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_allied_range_rings_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME allied_range_rings COMMAND scfa_allied_range_rings_tests)
# The default animation skeleton saved through a pose's shared_ptr (issue #578).
add_executable(scfa_default_skeleton_archive_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/DefaultSkeletonArchiveTests.cpp")
target_link_libraries(scfa_default_skeleton_archive_tests PRIVATE scfa_sim gtest_main)
add_test(NAME default_skeleton_archive COMMAND scfa_default_skeleton_archive_tests)
# Which formation counts as the one a unit remembers never depends on a thread.
add_executable(scfa_sim_block_lane_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/SimBlockLaneTests.cpp")
target_link_libraries(scfa_sim_block_lane_tests PRIVATE scfa_sim gtest_main)
add_test(NAME sim_block_lane COMMAND scfa_sim_block_lane_tests)
# A pose update reuses the pose it retired earlier once the client let go of it (sim_PoseSpare).
add_executable(scfa_pose_spare_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/PoseSpareTests.cpp")
target_link_libraries(scfa_pose_spare_tests PRIVATE scfa_sim gtest_main)
add_test(NAME pose_spare COMMAND scfa_pose_spare_tests)
# A builder arm with a target turns on a worker only when no script needs to run (sim_ParallelPoseBuilderArm).
add_executable(scfa_builder_arm_job_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/BuilderArmJobTests.cpp")
target_link_libraries(scfa_builder_arm_job_tests PRIVATE scfa_sim gtest_main)
add_test(NAME builder_arm_job COMMAND scfa_builder_arm_job_tests)
# The game's TCP stream (launcher link's link, a live replay's stream) over loopback sockets, as Windows
# runs it.
add_executable(scfa_tcp_stream_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/TcpStreamTests.cpp")
target_link_libraries(scfa_tcp_stream_tests PRIVATE scfa_sim gtest_main)
add_test(NAME net_tcp_stream COMMAND scfa_tcp_stream_tests)
# The Win32 shim's handles when one thread closes what another still uses, its shell folders and
# its shell deletes (Windows' behaviour).
add_executable(scfa_win32_shim_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/linux/Win32ShimHandleTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/linux/Win32ShimFolderTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/linux/Win32ShimFileOperationTests.cpp"
  # File times before 1970 (issue #620).
  "${PROJECT_SOURCE_DIR}/tests/linux/Win32ShimTimeTests.cpp"
  # The process and system CPU masks (Linux reads the online CPU list at every call, #633).
  "${PROJECT_SOURCE_DIR}/tests/linux/Win32ShimAffinityTests.cpp"
  # Mixed-case mod folders listed through the VFS (issue #530).
  "${PROJECT_SOURCE_DIR}/tests/linux/VfsMixedCaseTests.cpp"
  # Two threads' first searches of one archive at once (the archives' lowered names).
  "${PROJECT_SOURCE_DIR}/tests/linux/VfsZipNameRaceTests.cpp"
  # The launcher's paths (issue #522), which read the engine's own through the shim.
  "${PROJECT_SOURCE_DIR}/tests/linux/LauncherPathsTests.cpp"
  # A hidden program of the game ends with the game (issue #720).
  "${PROJECT_SOURCE_DIR}/tests/linux/ExitWithParentTests.cpp"
  # A folder that can't be made is named in full.
  "${PROJECT_SOURCE_DIR}/tests/prefs/CreateFolderTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/online/LauncherPathTextTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/app/LauncherPaths.cpp" "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp"
  # FAF game files staged by the launcher, put in place at the next start.
  "${PROJECT_SOURCE_DIR}/tests/online/GameFilesUpdateTests.cpp"
  # A preferences file whose write failed is not put in place.
  "${PROJECT_SOURCE_DIR}/tests/prefs/PrefsSaveTests.cpp")
target_link_libraries(scfa_win32_shim_tests PRIVATE scfa_sim gtest_main)
add_test(NAME win32_shim_handles COMMAND scfa_win32_shim_tests)
# ThreadSanitizer reports locks that are taken in two orders. On macOS it does so only with two options of the preset
# macos-arm64-races (CMakePresets.json).
if(SCFA_TSAN)
  add_executable(scfa_lock_order_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/platform/LockOrderTests.cpp")
  target_link_libraries(scfa_lock_order_tests PRIVATE scfa_sim gtest_main)
  set_target_properties(scfa_lock_order_tests PROPERTIES FOLDER "Tests/Platform")
  add_test(NAME lock_order COMMAND scfa_lock_order_tests)
  set_tests_properties(lock_order PROPERTIES LABELS "Platform")
endif()
# On macOS the worker pools' dispatches ask the kernel for the CPU count at most once per refresh
# period (issue #633): the test defines sysctlbyname itself and counts the engine's queries. The UI
# pool belongs to the client, so its one file is compiled in here.
if(SCFA_PLATFORM_MACOS)
  add_executable(scfa_macos_worker_pool_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/macos/WorkerPoolCpuQueryTests.cpp"
    "${PROJECT_SOURCE_DIR}/src/moho/app/UserWorkerPool.cpp")
  target_link_libraries(scfa_macos_worker_pool_tests PRIVATE scfa_sim gtest_main)
  set_target_properties(scfa_macos_worker_pool_tests PROPERTIES FOLDER "Tests/Sim")
  add_test(NAME macos_worker_pool_cpu_queries COMMAND scfa_macos_worker_pool_tests
    --gtest_filter=-MacOsWorkerPool.WithTheCacheOff*:MacOsWorkerPool.AMatchsLaunchArgumentsLeaveTheCacheOn)
  # The switch is read once per process, so its tests run in processes of their own.
  add_test(NAME macos_worker_pool_cpu_queries_uncached
    COMMAND scfa_macos_worker_pool_tests /nocpucountcache --gtest_filter=MacOsWorkerPool.WithTheCacheOff*)
  add_test(NAME macos_worker_pool_cpu_queries_launch_args
    COMMAND scfa_macos_worker_pool_tests --gtest_filter=MacOsWorkerPool.AMatchsLaunchArgumentsLeaveTheCacheOn)
  set_tests_properties(macos_worker_pool_cpu_queries macos_worker_pool_cpu_queries_uncached
    macos_worker_pool_cpu_queries_launch_args PROPERTIES LABELS "Sim")
endif()
# The rules of the launch commands and of the caches.
if(NOT SCFA_PLATFORM_ANDROID)
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/launch" "${CMAKE_BINARY_DIR}/launch-tests")
  # The planner of `scfa check --plan`.
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/plan" "${CMAKE_BINARY_DIR}/plan-tests")
  # The network model.
  add_subdirectory("${PROJECT_SOURCE_DIR}/tests/netmodel" "${CMAKE_BINARY_DIR}/netmodel-tests")
endif()
# Two CNetUDPConnectors in one process over loopback sockets and through peer transports, as
# Windows runs them (tests/CMakeLists.txt).
add_executable(scfa_peer_transport_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/PeerTransportTests.cpp")
target_link_libraries(scfa_peer_transport_tests PRIVATE scfa_sim gtest)
add_test(NAME net_peer_transport COMMAND scfa_peer_transport_tests)
add_executable(scfa_fast_retransmit_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/FastRetransmitTests.cpp")
target_link_libraries(scfa_fast_retransmit_tests PRIVATE scfa_sim gtest_main)
add_test(NAME net_fast_retransmit COMMAND scfa_fast_retransmit_tests)
# The end of a UDP connector (Destroy, the goodbyes, the connector deleted), as Windows runs it.
add_executable(scfa_udp_connector_lifetime_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/net/UdpConnectorLifetimeTests.cpp")
target_link_libraries(scfa_udp_connector_lifetime_tests PRIVATE scfa_sim gtest_main)
add_test(NAME net_udp_connector_lifetime COMMAND scfa_udp_connector_lifetime_tests)
# The network bench (tests/net/NetBench.cpp, tools/netbench): not a test, as on Windows.
add_executable(scfa_netbench EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/NetBench.cpp")
target_link_libraries(scfa_netbench PRIVATE scfa_sim scfa_netchannel scfa_monocypher)
target_compile_definitions(scfa_netbench PRIVATE SCFA_SERVER_MODE=1)

# The libm gate: the scfa_sim objects call no host libm transcendental outside tests/linux/libm_allowlist.txt; neither
# headless nor the client is built while one does:
# https://github.com/Draiget/scfa-re/blob/master/cmake/gates/MathCalls.h
include(ScfaGates)
include(ScfaMathCheck)
set(_scfa_libm_gate_inputs "$<TARGET_OBJECTS:scfa_sim>")
if(NOT SCFA_ARCH_X87 OR SCFA_SOFT_X87) # the software x87 where the simulation runs it
  list(APPEND _scfa_libm_gate_inputs "$<TARGET_OBJECTS:scfa_x87_soft>")
endif()
scfa_math_check(scfa_sim_libm_gate "${CMAKE_NM}" "${CMAKE_OBJDUMP}" "${CMAKE_CXX_COMPILER}" _scfa_libm_gate_inputs)
set(_scfa_programs "")
foreach(_scfa_program headless scfa_client server) # each alone: nobody builds headless for the other two
  if(TARGET ${_scfa_program})
    list(APPEND _scfa_programs ${_scfa_program})
  endif()
endforeach()
scfa_need_math_check(scfa_sim_libm_gate ${_scfa_programs})

# The software x87's objects (legacy/math/x87) call nothing but the compiler's own support: a
# host math library's results differ between hosts, and a call in a fast path costs more than the path.
# - __udivti3 and the like: 128-bit integers, in the compiler's runtime.
# - __start_asan_globals and __stop_asan_globals: no calls, but where the linker begins and ends a section.
if(NOT SCFA_ARCH_X87 OR SCFA_SOFT_X87)
  set(_scfa_x87_soft_calls "__float(un)?tidf|__u?(div|mod)ti3|bzero|mem(cpy|set|move)")
  string(APPEND _scfa_x87_soft_calls "|_GLOBAL_OFFSET_TABLE_|__stack_chk_(fail|guard)"
    "|__((start|stop)_)?(asan|tsan|ubsan|llvm)_.*")
  # Unoptimized code still refers to the exception runtime, though nothing in the files throws, and macOS probes the stack
  # for its larger frames.
  string(APPEND _scfa_x87_soft_calls
    "$<$<CONFIG:Debug>:|_Unwind_Resume|_ZSt9terminatev|__cxa_begin_catch|__gxx_personality_v0|__chkstk_darwin>")
  scfa_gate(scfa_x87_soft_calls_gate
    COMMENT "Checking that the software x87 calls no math library"
    COMMAND "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}" "-DAPPLE_NAMES=$<BOOL:${APPLE}>"
            "-DOBJECTS=$<TARGET_OBJECTS:scfa_x87_soft>" "-DALLOWED=${_scfa_x87_soft_calls}"
            -P "${PROJECT_SOURCE_DIR}/cmake/ScfaCheckObjectCalls.cmake"
    DEPENDS "${PROJECT_SOURCE_DIR}/cmake/ScfaCheckObjectCalls.cmake" "${CMAKE_NM}" "$<TARGET_OBJECTS:scfa_x87_soft>")
  add_dependencies(headless scfa_x87_soft_calls_gate)
  # The game links the same objects, and its build does not include headless.
  if(TARGET scfa_client)
    add_dependencies(scfa_client scfa_x87_soft_calls_gate)
  endif()
endif()
# How it was compiled: the tests and checks that keep its options and its fast paths' machine code.
scfa_x87_codegen_guards()

# --- scfa_registration_dump_sim (plan WPL.4) ----------------------------------------------
# What the static initialisers of the Linux scfa_sim objects registered (tests/registry): its
# sections must equal Windows' scfa_registration_dump_sim (src/CMakeLists.txt).
add_executable(scfa_registration_dump_sim EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/registry/RegistrationDump.cpp")
target_link_libraries(scfa_registration_dump_sim PRIVATE scfa_sim)
scfa_check_memory_functions(scfa_registration_dump_sim)

# Memory between C++'s library and the engine. The release for macOS runs it (cmake/launch/release/macos.cmake).
add_executable(scfa_library_memory_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/core/LibraryMemoryTests.cpp")
target_link_libraries(scfa_library_memory_tests PRIVATE scfa_sim gtest_main)
scfa_check_memory_functions(scfa_library_memory_tests)
add_test(NAME library_memory COMMAND scfa_library_memory_tests)

# Regression for lua damage stack; no game data required.
add_executable(scfa_damage_callback_stack_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/lua/DamageCallbackStackTests.cpp")
target_link_libraries(scfa_damage_callback_stack_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_damage_callback_stack_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME damage_callback_stack COMMAND scfa_damage_callback_stack_tests)
set_tests_properties(damage_callback_stack PROPERTIES LABELS "Sim")

# Occupation manager lifecycle, plus a linker-wrap trace of which new/delete
# overloads it calls; no game data required. Not on macOS: Apple's ld has no --wrap.
if(SCFA_PLATFORM_LINUX) # Android too
  add_executable(scfa_occupation_manager_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/collision_allocator/OccupationManagerTests.cpp")
  target_link_libraries(scfa_occupation_manager_tests PRIVATE scfa_sim gtest_main)
  set_target_properties(scfa_occupation_manager_tests PROPERTIES FOLDER "Tests/Sim")
  add_test(NAME occupation_manager COMMAND scfa_occupation_manager_tests)
  set_tests_properties(occupation_manager PROPERTIES LABELS "Sim")
  target_compile_definitions(scfa_occupation_manager_tests PRIVATE SCFA_OCCUPATION_DELETE_TRACE=1)
  target_link_options(scfa_occupation_manager_tests PRIVATE -Wl,--wrap=_Znwm -Wl,--wrap=_Znam -Wl,--wrap=_ZdlPv -Wl,--wrap=_ZdaPv)
endif()

# The skeleton of a model made in memory, asked for by one thread and by eight together; no game data required.
add_executable(scfa_scm_skeleton_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/resource/ScmSkeletonTests.cpp")
target_link_libraries(scfa_scm_skeleton_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_scm_skeleton_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME scm_skeleton COMMAND scfa_scm_skeleton_tests)
set_tests_properties(scm_skeleton PROPERTIES LABELS "Sim")

# The sim job stream's FinishAll with the pool's one worker held by an older job; no game data required.
add_executable(scfa_jobstream_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/JobStreamTests.cpp")
target_link_libraries(scfa_jobstream_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_jobstream_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME jobstream COMMAND scfa_jobstream_tests)
set_tests_properties(jobstream PROPERTIES LABELS "Sim")

# sim_WorkerOrderCheck: the pieces of a parallel phase in another order on one thread; no game data required. Only a
# build with SCFA_WORKER_ORDER_CHECK has the switch (cmake/settings/modes.cmake).
if(SCFA_WORKER_ORDER_CHECK)
  add_executable(scfa_worker_order_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/WorkerOrderTests.cpp")
  target_link_libraries(scfa_worker_order_tests PRIVATE scfa_sim gtest_main)
  set_target_properties(scfa_worker_order_tests PROPERTIES FOLDER "Tests/Sim")
  add_test(NAME worker_order COMMAND scfa_worker_order_tests)
  set_tests_properties(worker_order PROPERTIES TIMEOUT 60 LABELS "Sim")
endif()

# The load records of headless --load-trace (issue #779); no game data required.
add_executable(scfa_sim_load_trace_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/SimLoadTraceTests.cpp")
target_link_libraries(scfa_sim_load_trace_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_sim_load_trace_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_load_trace COMMAND scfa_sim_load_trace_tests)
set_tests_properties(sim_load_trace PROPERTIES LABELS "Sim")

# Headless plays a replay only with the mod versions it was recorded with; no game data required.
add_executable(scfa_replay_mod_check_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/ReplayModCheckTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/ReplayModCheck.cpp")
target_link_libraries(scfa_replay_mod_check_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_replay_mod_check_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME replay_mod_check COMMAND scfa_replay_mod_check_tests)
set_tests_properties(replay_mod_check PROPERTIES LABELS "Sim")

# The sim-speed probe's curve text and when it is measured again (issue #779); no game data required.
add_executable(scfa_sim_probe_curve_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/SimProbeCurveTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/SimProbePumpTests.cpp" "${PROJECT_SOURCE_DIR}/tests/sim/SimProbeMeasureTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SimProbeCurve.cpp" "${PROJECT_SOURCE_DIR}/src/headless/SimProbeMeasure.cpp")
target_link_libraries(scfa_sim_probe_curve_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_sim_probe_curve_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_probe_curve COMMAND scfa_sim_probe_curve_tests)
set_tests_properties(sim_probe_curve PROPERTIES LABELS "Sim")

# A packed keyframe is there only when it is whole and within its limits; no game data required.
add_executable(scfa_keyframe_file_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/KeyframeFileTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/KeyframeFile.cpp")
target_link_libraries(scfa_keyframe_file_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_keyframe_file_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME keyframe_file COMMAND scfa_keyframe_file_tests)
set_tests_properties(keyframe_file PROPERTIES LABELS "Sim")

# The lobby's sim-speed prediction against tools/simspeed/lobby.py (issue #779); no game data required.
add_executable(scfa_sim_speed_predict_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/SimSpeedPredictTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/SimSpeedCompactTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/SimSpeedCompact.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/SimSpeedReportTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/SimSpeedReport.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/SimSpeedWorkerTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/SimSpeedWorker.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SimSpeedPredict.cpp" "${PROJECT_SOURCE_DIR}/src/headless/SimProbeCurve.cpp")
target_compile_definitions(scfa_sim_speed_predict_tests PRIVATE SCFA_SIMSPEED_DATA="${PROJECT_SOURCE_DIR}/data/scfa/simspeed")
target_link_libraries(scfa_sim_speed_predict_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_sim_speed_predict_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_speed_predict COMMAND scfa_sim_speed_predict_tests)
set_tests_properties(sim_speed_predict PROPERTIES LABELS "Sim")

# The checksum warning headless reads back is the one the sim writes (issue #864); no game data required.
add_executable(scfa_sim_checksum_message_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/SimChecksumMessageTests.cpp")
target_link_libraries(scfa_sim_checksum_message_tests PRIVATE gtest_main)
target_include_directories(scfa_sim_checksum_message_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
set_target_properties(scfa_sim_checksum_message_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_checksum_message COMMAND scfa_sim_checksum_message_tests)
set_tests_properties(sim_checksum_message PROPERTIES TIMEOUT 60 LABELS "Sim")

# The Lua collections' own worker pool (lua_GcWorkers), and the client's, whose one file is compiled in here; no game
# data required.
add_executable(scfa_collector_pool_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/CollectorPoolTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/UserWorkerPoolTests.cpp" "${PROJECT_SOURCE_DIR}/tests/sim/WorkerPoolStartTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/app/UserWorkerPool.cpp")
target_link_libraries(scfa_collector_pool_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_collector_pool_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME collector_pool COMMAND scfa_collector_pool_tests)
set_tests_properties(collector_pool PROPERTIES TIMEOUT 60 LABELS "Sim")

# Path cluster builds whose boundary contacts outgrow the node list's inline storage.
add_executable(scfa_cluster_build_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/ClusterBuildTests.cpp")
target_link_libraries(scfa_cluster_build_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_cluster_build_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME cluster_build COMMAND scfa_cluster_build_tests)
set_tests_properties(cluster_build PROPERTIES TIMEOUT 30 LABELS "Sim")

# A path search without the cluster edges that can't change it (sim_PathSkipReached).
add_executable(scfa_path_reached_nodes_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/PathReachedNodesTests.cpp")
target_link_libraries(scfa_path_reached_nodes_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_path_reached_nodes_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME path_reached_nodes COMMAND scfa_path_reached_nodes_tests)
set_tests_properties(path_reached_nodes PROPERTIES TIMEOUT 300 LABELS "Sim")

# Same-walk retries for attached entities: a parked parent ends the child's retries at once (issue #672). Sleeping
# tasks, and what wakes an idle steering (sim_SteeringSleep).
add_executable(scfa_task_stage_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/sim/EffectStepsTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/EndedOrderTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/ShieldDamageTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/SteeringSleepTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/TaskStageTests.cpp"
)
target_link_libraries(scfa_task_stage_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_task_stage_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME task_stage COMMAND scfa_task_stage_tests)
set_tests_properties(task_stage PROPERTIES TIMEOUT 30 LABELS "Sim")

# The client's copy of the steering rule against the simulation's own (remote/client/PredictSteering.h).
add_executable(scfa_predict_steering_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/sim/PredictSteeringTests.cpp"
)
target_link_libraries(scfa_predict_steering_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_predict_steering_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME predict_steering COMMAND scfa_predict_steering_tests)
set_tests_properties(predict_steering PROPERTIES TIMEOUT 60 LABELS "Sim")

# Intel grid writes held on worker threads and made later, grouped by grid (sim_ParallelIntel).
add_executable(scfa_intel_grid_deferred_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/IntelGridDeferredTests.cpp")
target_link_libraries(scfa_intel_grid_deferred_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_intel_grid_deferred_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME intel_grid_deferred COMMAND scfa_intel_grid_deferred_tests)
set_tests_properties(intel_grid_deferred PROPERTIES TIMEOUT 60 LABELS "Sim")

# The sync walk in chunks (sim_SyncWalkChunks) and the array beside the dirty list (sim_DirtyEntityOrder).
add_executable(scfa_sync_walk_chunks_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/SyncWalkChunksTests.cpp")
target_link_libraries(scfa_sync_walk_chunks_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_sync_walk_chunks_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sync_walk_chunks COMMAND scfa_sync_walk_chunks_tests)
set_tests_properties(sync_walk_chunks PROPERTIES TIMEOUT 30 LABELS "Sim")

# A scenario whose map didn't load is loaded again on the next request.
add_executable(scfa_wld_session_loader_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/WldSessionLoaderTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/MapFileLimitsTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/SimDriverStateTests.cpp")
target_link_libraries(scfa_wld_session_loader_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_wld_session_loader_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME wld_session_loader COMMAND scfa_wld_session_loader_tests)
set_tests_properties(wld_session_loader PROPERTIES TIMEOUT 30 LABELS "Sim")

# Where an engineer stands to build its queued buildings (sim_FixBuildFromReach).
add_executable(scfa_build_reach_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/BuildReachTests.cpp")
target_link_libraries(scfa_build_reach_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_build_reach_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME build_reach COMMAND scfa_build_reach_tests)
set_tests_properties(build_reach PROPERTIES TIMEOUT 60 LABELS "Sim")

# Added in our engine implementation: the walk along a chain of assisting units, and which orders have a real place.
add_executable(scfa_unit_rule_fix_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/OrderPlacesTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/sim/UnitRuleFixTests.cpp")
target_link_libraries(scfa_unit_rule_fix_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_unit_rule_fix_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME unit_rule_fixes COMMAND scfa_unit_rule_fix_tests)
set_tests_properties(unit_rule_fixes PROPERTIES TIMEOUT 60 LABELS "Sim")

# --- Portable unit tests ------------------------------------------------------------------
# The suites Windows builds that need no Windows API: header-only ones on their own, and the
# scfa/core and container suites on scfa_sim's objects, as Windows runs them on scfa_engine.
# _scfa_linux_portable_test(<target> <test name> <source relative to the root>...)
function(_scfa_linux_portable_test target test)
  list(TRANSFORM ARGN PREPEND "${PROJECT_SOURCE_DIR}/" OUTPUT_VARIABLE sources)
  add_executable(${target} EXCLUDE_FROM_ALL ${sources})
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(${target} PRIVATE scfa_codegen gtest_main)
  add_test(NAME ${test} COMMAND ${target})
endfunction()
_scfa_linux_portable_test(scfa_shadow_fit_tests shadow_stable_fit tests/render/ShadowStableFitTests.cpp tests/render/ShadowCasterRegionTests.cpp)
_scfa_linux_portable_test(scfa_adapter_pick_tests adapter_pick tests/gal/AdapterPickTests.cpp)
# Which words of the command line are options, and an item moved within a factory's queue.
_scfa_linux_portable_test(scfa_command_line_words_tests command_line_words tests/startup/CommandLineWordsTests.cpp)
_scfa_linux_portable_test(scfa_queue_reorder_tests queue_reorder tests/sim/QueueReorderPlanTests.cpp
  src/moho/ui/QueueReorderPlan.cpp)
set_target_properties(scfa_command_line_words_tests PROPERTIES FOLDER "Tests/Startup")
set_target_properties(scfa_queue_reorder_tests PROPERTIES FOLDER "Tests/Sim")
# The share of the window the 3D picture is drawn at.
_scfa_linux_portable_test(scfa_render_share_tests render_share tests/renderscale/RenderShareTests.cpp)
set_target_properties(scfa_render_share_tests PROPERTIES FOLDER "Tests/Render")
set_tests_properties(render_share PROPERTIES LABELS "Render")
# Which state calls a recording command list already holds (d3d_StateFilter).
_scfa_linux_portable_test(scfa_repeated_state_tests repeated_state tests/gal/RepeatedStateTests.cpp)
_scfa_linux_portable_test(scfa_dynamic_resolution_tests dynamic_resolution tests/gal/DynamicResolutionTests.cpp)
# Where the time of a slow frame went (d3d_SlowFrameLog).
_scfa_linux_portable_test(scfa_slow_frame_tests slow_frame tests/gal/SlowFrameTests.cpp)
# What the long frame log says and how often (ren_LongFrameLog), and the thread behind ren_ReleaseThread.
_scfa_linux_portable_test(scfa_long_frame_tests long_frame tests/gal/LongFrameTests.cpp
  src/scfa/gal/LongFrameLines.cpp)
_scfa_linux_portable_test(scfa_append_capped_tests append_capped tests/render/AppendCappedTests.cpp)
_scfa_linux_portable_test(scfa_shield_ripple_tests shield_ripple_math tests/render/ShieldRippleMathTests.cpp)
# Bright effects over lit ground (ren_HdrEffectCover): the text patches of particle.fx, mesh.fx and frame.fx.
_scfa_linux_portable_test(scfa_effect_cover_tests effect_cover_patch tests/render/EffectCoverPatchTests.cpp
  src/moho/render/EffectCoverPatch.cpp src/moho/particles/ParticleEffectPatch.cpp)
# The particle patch reads its off switch with getenv_s, which the Windows stand-in header has here.
target_include_directories(scfa_effect_cover_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/win32")
target_compile_options(scfa_effect_cover_tests PRIVATE "SHELL:-include platform/PlatformDefines.h" "SHELL:-include Windows.h")
# The modern lighting, weather and wet ground shader texts and their patches.
_scfa_linux_portable_test(scfa_modern_lighting_tests modern_lighting_patch tests/lighting/ModernLightingPatchTests.cpp
  tests/lighting/SkyIrradianceTests.cpp src/moho/render/lighting/ModernLightingPatch.cpp
  src/moho/render/lighting/SkyIrradiance.cpp src/moho/render/lights/LightTexture.cpp
  src/moho/render/shadow/ShadowEffectPatch.cpp src/moho/render/lights/LightEffectPatch.cpp
  src/moho/terrain/water/TerrainWaterLevelPatch.cpp src/moho/terrain/water/WaterEffectPatch.cpp)
# Units behind the ground (ren_HiddenUnits): which materials count and the pass's constants; its shader runs on Windows.
_scfa_linux_portable_test(scfa_hidden_units_tests hidden_units tests/render/HiddenUnitsTests.cpp)
# How many points the ray-traced passes trace over a view (ren_RayPoints); its filter's shader runs on Windows.
_scfa_linux_portable_test(scfa_ray_points_tests ray_points tests/render/RayPointsGridTests.cpp)
# The ground's shaders read only the layers that show (ren_TerrainStrataSkip): the patch of terrain.fx, text in, text out.
_scfa_linux_portable_test(scfa_terrain_strata_tests terrain_strata_patch
  tests/terrain/TerrainStrataPatchTests.cpp src/moho/terrain/TerrainStrataPatch.cpp
  src/moho/terrain/TerrainDecalPatch.cpp src/moho/render/lighting/ModernLightingPatch.cpp
  src/moho/render/lights/LightTexture.cpp src/moho/render/shadow/ShadowEffectPatch.cpp
  src/moho/render/lights/LightEffectPatch.cpp src/moho/terrain/water/TerrainWaterLevelPatch.cpp
  src/moho/terrain/water/WaterEffectPatch.cpp)
# The other patches of the game's effect files, text in, text out, as Windows runs them (tests/CMakeLists.txt). The Linux
# workflow has the game's files for them (tests/StockEffects.h).
_scfa_linux_portable_test(scfa_terrain_decal_tests terrain_decal_patch
  tests/terrain/TerrainDecalPatchTests.cpp
  src/moho/terrain/TerrainDecalPatch.cpp src/moho/render/lighting/ModernLightingPatch.cpp
  src/moho/render/lights/LightTexture.cpp src/moho/render/shadow/ShadowEffectPatch.cpp
  src/moho/render/lights/LightEffectPatch.cpp src/moho/terrain/water/TerrainWaterLevelPatch.cpp
  src/moho/terrain/water/WaterEffectPatch.cpp)
_scfa_linux_portable_test(scfa_terrain_water_tests terrain_water_levels tests/water/TerrainWaterLevelTests.cpp
  src/moho/terrain/water/TerrainWaterLevelPatch.cpp)
_scfa_linux_portable_test(scfa_water_tests water_effect_patch tests/water/WaterEffectPatchTests.cpp
  tests/water/WaterNoiseTests.cpp src/moho/terrain/water/WaterEffectPatch.cpp
  src/moho/terrain/water/WaterReflectionPatch.cpp)
_scfa_linux_portable_test(scfa_river_flow_tests river_flow tests/water/RiverFlowTests.cpp
  src/moho/terrain/water/RiverFlowPatch.cpp)
_scfa_linux_portable_test(scfa_water_bank_tests water_banks tests/water/WaterBankTests.cpp
  src/moho/terrain/water/WaterBankGrowth.cpp src/moho/terrain/water/WaterBankPatch.cpp
  src/moho/terrain/water/RiverFlowPatch.cpp)
foreach(_scfa_source WaterEffectPatchTests RiverFlowTests WaterBankTests)
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/tests/water/${_scfa_source}.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    SCFA_WATER_HD_FX="${PROJECT_SOURCE_DIR}/data/scfa/effects/water_hd.fx")
endforeach()
_scfa_linux_portable_test(scfa_particle_tests particle_effect_patch tests/particles/ParticleEffectPatchTests.cpp
  src/moho/particles/ParticleEffectPatch.cpp)
target_include_directories(scfa_particle_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/win32")
target_compile_options(scfa_particle_tests PRIVATE "SHELL:-include platform/PlatformDefines.h" "SHELL:-include Windows.h")
# These two count their checks themselves (scfa_add_tests_target in cmake/ScfaTests.cmake), so they are no GoogleTest programs.
set(_scfa_light_sources tests/lights/LightCollectorTests.cpp tests/lights/LightGridTests.cpp
  tests/lights/LightEffectPatchTests.cpp tests/lights/LightTextureTests.cpp tests/lights/LightMeshEmissionTests.cpp
  tests/lights/LightWaterLevelTests.cpp src/moho/render/lights/LightCollector.cpp
  src/moho/render/lights/LightGrid.cpp src/moho/render/lights/LightEffectPatch.cpp
  src/moho/render/lights/WreckGlowPatch.cpp src/moho/render/lights/LightTexture.cpp
  src/moho/render/lights/LightMeshEmission.cpp src/moho/terrain/water/WaterEffectPatch.cpp)
set(_scfa_shadow_sources tests/shadow/ShadowEffectPatchTests.cpp src/moho/render/shadow/ShadowEffectPatch.cpp
  src/moho/render/lights/LightEffectPatch.cpp)
foreach(_scfa_kind light shadow)
  list(TRANSFORM _scfa_${_scfa_kind}_sources PREPEND "${PROJECT_SOURCE_DIR}/")
  add_executable(scfa_${_scfa_kind}_tests EXCLUDE_FROM_ALL ${_scfa_${_scfa_kind}_sources})
  target_include_directories(scfa_${_scfa_kind}_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_${_scfa_kind}_tests PRIVATE scfa_codegen)
endforeach()
add_test(NAME dynamic_lights COMMAND scfa_light_tests)
add_test(NAME shadow_filter_patch COMMAND scfa_shadow_tests)
add_test(NAME dynamic_lights_stock COMMAND scfa_light_tests --stock)
add_test(NAME shadow_filter_stock COMMAND scfa_shadow_tests --stock)
set_tests_properties(dynamic_lights_stock shadow_filter_stock PROPERTIES SKIP_RETURN_CODE 77)
# Which call of a view draws the light layer (ren_LightLayer); its shaders run on Windows.
_scfa_linux_portable_test(scfa_light_layer_tests light_layer tests/render/LightLayerPlanTests.cpp)
# Which rows of a view the computed sky shows in (ren_SkySimRows) and the rectangle that holds the interface drawn in the
# world (ren_HdrUiRect); the passes' shaders run on Windows.
_scfa_linux_portable_test(scfa_frame_chain_tests frame_chain tests/render/SkyRowsTests.cpp
  tests/render/ScreenCoverTests.cpp)
# The kept heights of the sea bed and which units reach under water (ren_WaterUnitShapes); the water's shaders run on
# Windows.
_scfa_linux_portable_test(scfa_water_shapes_tests water_shapes tests/water/BedHeightsTests.cpp
  tests/water/UnderWaterTests.cpp)
# The circles of vision the fog of war leaves out (ren_FogCover).
_scfa_linux_portable_test(scfa_vision_cover_tests vision_cover tests/render/VisionCoverTests.cpp)
# The /NUMA node search with the CPU counts large Linux hosts report (issue #639).
_scfa_linux_portable_test(scfa_numa_node_search_tests numa_node_search tests/sim/NumaNodeSearchTests.cpp)
# Which units an order of FAF's orders panel goes to: factories alone get an attack-move as their rally point.
_scfa_linux_portable_test(scfa_script_order_route_tests script_order_route tests/sim/ScriptOrderRouteTests.cpp)
_scfa_linux_portable_test(scfa_visual_preset_tests visual_preset
  tests/render/VisualPresetTests.cpp src/moho/render/VisualPreset.cpp)
_scfa_linux_portable_test(scfa_device_class_tests device_class
  tests/render/DeviceClassTests.cpp src/moho/render/DeviceClass.cpp src/moho/render/VisualPreset.cpp)
# The sizes nobody chose, the 3D picture's share of the window, and who may give the display another mode.
_scfa_linux_portable_test(scfa_display_tests display
  tests/shell/DefaultSizeTests.cpp tests/shell/WindowPlaceTests.cpp tests/shell/RendererChoiceTests.cpp tests/platform/DisplayModeRuleTests.cpp tests/platform/DisplayModesTests.cpp)
target_compile_definitions(scfa_display_tests PRIVATE SCFA_TEST_SRC_DIR="${PROJECT_SOURCE_DIR}/src")
_scfa_linux_portable_test(scfa_scripted_decal_tests scripted_decal_placement tests/scripted_decal/PlacementTests.cpp)
_scfa_linux_portable_test(scfa_effect_scan_tests effect_scan tests/effect_scan/EffectScanTests.cpp)
# The Moho Log's text selection, wrapping and severity blocks (src/moho/app/LogViewModel.h).
_scfa_linux_portable_test(scfa_log_view_model_tests log_view_model tests/app/LogViewModelTests.cpp)
_scfa_linux_portable_test(scfa_effect_op_encoder_tests effect_op_encoder
  tests/server/EffectOpEncoderTests.cpp tests/server/EffectOpRouterTests.cpp tests/server/EffectLaneApplierTests.cpp
  src/server/EffectOpEncoder.cpp src/server/EffectOpRouter.cpp src/remote/wire/EffectLane.cpp
  src/remote/client/EffectLaneApplier.cpp)
_scfa_linux_portable_test(scfa_interp_buffer_tests interp_buffer
  tests/remote/InterpBufferTests.cpp src/remote/client/InterpBuffer.cpp src/remote/client/BeatSynthesis.cpp
  src/remote/client/DisplayModel.cpp src/remote/client/BeatClock.cpp)
_scfa_linux_portable_test(scfa_own_unit_predictor_tests own_unit_predictor
  tests/remote/OwnUnitPredictorTests.cpp tests/remote/WalkPhaseTests.cpp tests/remote/PredictRouteTests.cpp
  src/remote/client/OwnUnitPredictor.cpp src/remote/client/PredictRoute.cpp src/remote/client/PredictSteering.cpp
  src/remote/client/BeatSynthesis.cpp)
# Recorded games through that prediction (tools/predict-replay).
_scfa_linux_portable_test(scfa_predict_replay_tests predict_replay
  tests/remote/PredictReplayTests.cpp tools/predict-replay/PredictReplayCore.cpp
  src/remote/client/OwnUnitPredictor.cpp src/remote/client/InterpBuffer.cpp src/remote/client/BeatSynthesis.cpp
  src/remote/client/PredictRoute.cpp src/remote/client/PredictSteering.cpp
  src/remote/wire/Quantize.cpp src/remote/wire/PathLane.cpp src/remote/net/Datagram.cpp)
target_include_directories(scfa_predict_replay_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/predict-replay")
_scfa_linux_portable_test(scfa_texture_quality_tests texture_quality tests/image_codec/TextureQualityTests.cpp)
_scfa_linux_portable_test(scfa_profiler_tests profiler_facade tests/profiling/ProfilerFacadeTests.cpp)
_scfa_linux_portable_test(scfa_spirv_reflect_tests spirv_reflect
  tests/gal/SpirvReflectTests.cpp src/scfa/gal/effects/SpirvReflect.cpp)
# ren_PipelineList's lines and the player's file (scfa/gal/PipelineList.h).
_scfa_linux_portable_test(scfa_pipeline_list_tests pipeline_list
  tests/gal/PipelineListTests.cpp src/scfa/gal/PipelineList.cpp)
# What a driver did with the pipelines it was given (scfa/gal/PipelineBuildWatch.h).
_scfa_linux_portable_test(scfa_pipeline_build_watch_tests pipeline_build_watch
  tests/gal/PipelineBuildWatchTests.cpp src/scfa/gal/PipelineBuildWatch.cpp)
# The order the shader workers take their jobs in (scfa/gal/effects/ShaderJobQueue.h).
_scfa_linux_portable_test(scfa_shader_job_queue_tests shader_job_queue tests/gal/ShaderJobQueueTests.cpp)
_scfa_linux_portable_test(scfa_sfd_parser_tests sfd_header_parser
  tests/movie/SfdHeaderParserTests.cpp src/moho/movie/sfd/SfdHeaderParser.cpp)
_scfa_linux_portable_test(scfa_vulkan_surface_lifecycle_tests vulkan_surface_lifecycle
  tests/vulkan/SurfaceLifecycleTests.cpp)
# When the Vulkan pipeline cache's file is written (scfa/gal/backends/vulkan/PipelineCacheSchedule.h).
_scfa_linux_portable_test(scfa_vulkan_cache_schedule_tests vulkan_pipeline_cache_schedule
  tests/vulkan/PipelineCacheScheduleTests.cpp)

scfa_glob_pattern(_scfa_root_pattern "${PROJECT_SOURCE_DIR}")
file(GLOB _scfa_core_test_sources "${_scfa_root_pattern}/tests/core/*.cpp")
# What a bug report packs (moho/app) and the shader workers are the client's; their sources need only the zip writer
# beside the sim.
add_executable(scfa_core_tests EXCLUDE_FROM_ALL ${_scfa_core_test_sources}
  "${PROJECT_SOURCE_DIR}/src/moho/app/BugReport.cpp" "${PROJECT_SOURCE_DIR}/src/online/Zip.cpp"
  "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp" "${PROJECT_SOURCE_DIR}/src/scfa/gal/effects/ShaderWorkers.cpp")
target_compile_definitions(scfa_core_tests PRIVATE "SCFA_SAMPLES_DIR=\"${PROJECT_SOURCE_DIR}/tests/samples\"")
target_link_libraries(scfa_core_tests PRIVATE scfa_sim gtest_main)
add_test(NAME core COMMAND scfa_core_tests)
# A first use is over once another test had it: these start a program of their own.
add_test(NAME core_first_log_name COMMAND scfa_core_tests
  --gtest_filter=FirstUseSettings.EveryThreadGetsTheWholeDiagnosticsLogName --gtest_fail_if_no_test_selected)
add_test(NAME core_first_wait_handles COMMAND scfa_core_tests
  --gtest_filter=FirstUseSettings.EveryThreadGetsTheSameWaitHandleSet --gtest_fail_if_no_test_selected)
add_test(NAME core_first_report_name COMMAND scfa_core_tests
  --gtest_filter=FirstUseSettings.EveryThreadGetsTheWholeNewestReportName --gtest_fail_if_no_test_selected)

add_executable(scfa_netcore_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/netcore/NetCoreTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/netcore/NetStampTests.cpp")
target_link_libraries(scfa_netcore_tests PRIVATE scfa_sim gtest_main)
add_test(NAME netcore COMMAND scfa_netcore_tests /rejoinkeyfile "${CMAKE_CURRENT_BINARY_DIR}/rejoin_test_seat.key")

# The touch controls' gestures and the touch scheme Griff's rules (issue #480), as tests/CMakeLists.txt builds them on
# Windows; no engine, SDL or system needed, so CI's Linux job runs them.
file(GLOB _scfa_touch_test_sources "${_scfa_root_pattern}/tests/touch/*.cpp")
add_executable(scfa_touch_tests EXCLUDE_FROM_ALL ${_scfa_touch_test_sources}
  "${PROJECT_SOURCE_DIR}/src/platform/touch/TouchInput.cpp" "${PROJECT_SOURCE_DIR}/src/platform/touch/Stroke.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/touch/Rail.cpp" "${PROJECT_SOURCE_DIR}/src/platform/touch/Draft.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/touch/PageInput.cpp")
target_include_directories(scfa_touch_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_touch_tests PRIVATE scfa_codegen gtest_main)
add_test(NAME touch_controls COMMAND scfa_touch_tests)

# The map's weather and time of day, a storm's lightning and a lobby's weather options, as tests/CMakeLists.txt builds
# them on Windows; pure C++, so CI's Linux job runs them.
file(GLOB _scfa_environment_test_sources "${_scfa_root_pattern}/tests/environment/*.cpp")
add_executable(scfa_environment_tests EXCLUDE_FROM_ALL ${_scfa_environment_test_sources}
  "${PROJECT_SOURCE_DIR}/src/moho/render/environment/EnvironmentModel.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/environment/EnvironmentSpec.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/environment/LobbyEnvironment.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/environment/LowGround.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/render/lightning/LightningModel.cpp")
target_include_directories(scfa_environment_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_environment_tests PRIVATE scfa_codegen gtest_main)
add_test(NAME environment_model COMMAND scfa_environment_tests)

file(GLOB _scfa_container_test_sources "${_scfa_root_pattern}/tests/containers/*.cpp")
add_executable(scfa_container_tests EXCLUDE_FROM_ALL ${_scfa_container_test_sources})
target_link_libraries(scfa_container_tests PRIVATE scfa_sim gtest_main)
add_test(NAME containers COMMAND scfa_container_tests)

file(GLOB _scfa_reflection_test_sources "${_scfa_root_pattern}/tests/reflection/*.cpp")
add_executable(scfa_reflection_tests EXCLUDE_FROM_ALL ${_scfa_reflection_test_sources})
target_link_libraries(scfa_reflection_tests PRIVATE scfa_sim gtest_main)
add_test(NAME reflection COMMAND scfa_reflection_tests)
include("${PROJECT_SOURCE_DIR}/tests/reflection/AloneTests.cmake")

# Recorded games played back by headless (tests/replay/ReplayPlaybackTests.cpp); skipped without SCFA_REPLAY_DATA.
add_executable(scfa_replay_playback_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/replay/ReplayPlaybackTests.cpp")
target_link_libraries(scfa_replay_playback_tests PRIVATE scfa_codegen gtest_main)
# scfa_codegen brings no include path: the test includes platform/PlatformDefines.h from src.
target_include_directories(scfa_replay_playback_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(scfa_replay_playback_tests PRIVATE SCFA_HEADLESS_EXE="$<TARGET_FILE:headless>" SCFA_HEADLESS_SERVER_MODE=1
  SCFA_REPLAY_ZOO_DIR="${PROJECT_SOURCE_DIR}/tests/replay/zoo")
add_dependencies(scfa_replay_playback_tests headless)
include("${PROJECT_SOURCE_DIR}/cmake/ScfaTestParts.cmake")
scfa_add_test_by_case(replay_playback scfa_replay_playback_tests
  "${PROJECT_SOURCE_DIR}/tests/replay/ReplayPlaybackTests.cpp" TIMEOUT 7200)

# The replay viewer's keyframe spacing (tests/replay/ReplayKeyframePacingTests.cpp, header only), which the Android
# viewer uses; Windows builds it into scfa_replay_scan_tests.
add_executable(scfa_replay_pacing_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/replay/ReplayKeyframePacingTests.cpp")
target_include_directories(scfa_replay_pacing_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_replay_pacing_tests PRIVATE gtest_main)
add_test(NAME replay_pacing COMMAND scfa_replay_pacing_tests)

# The Lua VM, parser, libraries and LuaObject API (tests/lua/Lua*.cpp; the folder's two other
# files are executables of their own).
file(GLOB _scfa_lua_test_sources "${_scfa_root_pattern}/tests/lua/Lua*.cpp")
# A profile as a file, the folder of a mod and what a mod of a LAN game says of itself (moho/app), and the reader of a control's handler for the touch controls
# (moho/ui), and the compiler of the interface's vector drawings (moho/ui) are the client's; their sources need nothing
# else of it.
add_executable(scfa_lua_tests EXCLUDE_FROM_ALL ${_scfa_lua_test_sources}
  "${PROJECT_SOURCE_DIR}/src/moho/app/ProfileFile.cpp" "${PROJECT_SOURCE_DIR}/src/online/Json.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/app/ModFolder.cpp" "${PROJECT_SOURCE_DIR}/src/moho/app/LauncherPaths.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/app/LanModInfo.cpp" "${PROJECT_SOURCE_DIR}/src/online/ModInfo.cpp"
  "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp" "${PROJECT_SOURCE_DIR}/src/moho/ui/TouchHandlers.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/ui/UiVecSvg.cpp")
target_link_libraries(scfa_lua_tests PRIVATE scfa_sim gtest_main)
target_compile_definitions(scfa_lua_tests PRIVATE
  "SCFA_LAUNCHER_UPDATES_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher/updates.lua\""
  "SCFA_LAUNCHER_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher\""
  "SCFA_GRIFF_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/griff\""
  "SCFA_GAME_UI_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/game\""
  "SCFA_USER_INIT_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/lua/userInit.lua\""
  "SCFA_HOOK_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/lua\""
  "SCFA_FA_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/fa-lua\""
  "SCFA_TEST_LUA_DIR=\"${PROJECT_SOURCE_DIR}/tests/lua\"")
include("${PROJECT_SOURCE_DIR}/cmake/ScfaTestParts.cmake")
add_test(NAME lua COMMAND scfa_lua_tests "--gtest_filter=-LuaGcThreads.*:LuaGcUpdate.*:LuaGcDroppedCoroutines.*")
# The collector that updates its marks: about five minutes, four threads each.
scfa_add_test_in_parts(lua_gc 5 scfa_lua_tests "--gtest_filter=LuaGcUpdate.*:LuaGcDroppedCoroutines.*")
# The sim's worker threads and the collector's bit arrays stay once a thread collected as the sim's: a program of its own.
add_test(NAME lua_gc_threads COMMAND scfa_lua_tests --gtest_filter=LuaGcThreads.* --gtest_fail_if_no_test_selected)

# The startup helpers' path tests (tests/startup), as Windows runs them: scfa_sim compiles
# moho/misc/StartupHelpers.cpp. StartupArgsTests.cpp swaps the MSVC CRT's __argc and __argv, which
# only Windows' <cstdlib> declares.
add_executable(scfa_startup_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/startup/StartupPathTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/startup/EnvNamesTests.cpp")
target_link_libraries(scfa_startup_tests PRIVATE scfa_sim gtest_main)
add_test(NAME startup COMMAND scfa_startup_tests)

# scfa-lua.nx2 and the mounted archives (tests/zip), as Windows runs them: scfa_sim compiles the zip
# reader and the file system, among them the launcher's game-file update without a restart, which
# swaps archives under a running game.
include("${PROJECT_SOURCE_DIR}/cmake/ScfaLuaArchive.cmake")
add_executable(scfa_fa_lua_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/zip/ScfaLuaOverridesTests.cpp")
target_link_libraries(scfa_fa_lua_tests PRIVATE scfa_sim gtest_main)
add_dependencies(scfa_fa_lua_tests scfa_fa_lua_archive)
target_compile_definitions(scfa_fa_lua_tests PRIVATE
  "SCFA_FA_LUA_ARCHIVE=\"${SCFA_FA_LUA_ARCHIVE}\"" "SCFA_FA_LUA_SOURCE=\"${SCFA_FA_LUA_DIR}\"")
set_target_properties(scfa_fa_lua_tests PROPERTIES FOLDER "Tests/Zip")
add_test(NAME fa_lua_overrides COMMAND scfa_fa_lua_tests)
set_tests_properties(fa_lua_overrides PROPERTIES LABELS "Zip")

# Formation instances given units that are not Unit (the UI's own), as Windows runs them.
add_executable(scfa_formation_iunit_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/ai/FormationInstanceIUnitTests.cpp")
target_link_libraries(scfa_formation_iunit_tests PRIVATE scfa_sim gtest_main)
add_test(NAME formation_iunit COMMAND scfa_formation_iunit_tests)

# --- scfa_tests --------------------------------------------------------------------------
# Every GoogleTest executable of the Linux build (cmake/ScfaTests.cmake).
include(ScfaTests)
scfa_add_tests_target("${PROJECT_SOURCE_DIR}")

# --- The macOS app (#272) -------------------------------------------------------------------
# "Forged Alliance (scfa-re).app" from the client, the server and setup (cmake/ScfaMacosApp.cmake), once all three exist.
if(SCFA_PLATFORM_MACOS AND TARGET scfa_client AND TARGET scfa_re_setup)
  include(ScfaMacosApp)
endif()
