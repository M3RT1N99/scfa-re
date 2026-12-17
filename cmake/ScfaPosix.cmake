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
# scfa_sim_math_tests, scfa_x87_soft_tests, scfa-sim-link and the toolchain check), not the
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

# Added in our engine implementation (#118): a profile-guided build, for a server's speed. The
# linux-clang-x64-release preset uses the stored profile, linux-clang-x64-release-plain none, -pgogen
# records one (tools/pgo/record.sh). See docs/SWITCHES.md. SCFA_PGO_GENERATE=ON                counts
# what the code does; a replay writes the counts on exit (LLVM_PROFILE_FILE names the file),
# llvm-profdata merges them. SCFA_PGO_PROFILE=<file.profdata>    ThinLTO with those counts. Needs
# llvm-ar (package llvm-18).
option(SCFA_PGO_GENERATE "Build headless to record a profile for SCFA_PGO_PROFILE" OFF)
set(SCFA_PGO_PROFILE "" CACHE FILEPATH "Merged LLVM profile to optimise with")
option(SCFA_THINLTO "With SCFA_PGO_PROFILE: ThinLTO as well (off measures the profile alone)" ON)
option(SCFA_WHOLE_PROGRAM_VTABLES "With ThinLTO: devirtualize calls whose class has one implementation (-fwhole-program-vtables)" ON)
option(SCFA_BOLT_RELOCS "Keep relocations in the linked binaries (-Wl,--emit-relocs), the input llvm-bolt needs" OFF)
if(SCFA_BOLT_RELOCS)
  add_link_options(-Wl,--emit-relocs)
endif()
if(SCFA_PGO_GENERATE AND SCFA_PGO_PROFILE)
  message(FATAL_ERROR "SCFA_PGO_GENERATE and SCFA_PGO_PROFILE exclude each other.")
endif()
if(SCFA_PGO_GENERATE)
  add_compile_options(-fprofile-generate)
  add_link_options(-fprofile-generate)
  add_compile_definitions(SCFA_COVERAGE_PROFILE=1)
elseif(SCFA_PGO_PROFILE)
  # The compiler reads the profile, but nothing tells the build that: a new profile under the same name left every
  # object as it was. Its hash in a definition makes a changed profile rebuild everything; CMake configures again when
  # the file changes.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SCFA_PGO_PROFILE}")
  file(MD5 "${SCFA_PGO_PROFILE}" _scfa_pgo_profile_md5)
  add_compile_definitions(SCFA_PGO_PROFILE_ID=${_scfa_pgo_profile_md5})
  find_program(SCFA_LLVM_AR NAMES llvm-ar HINTS "${SCFA_LINUX_LLVM_ROOT}/bin")
  find_program(SCFA_LLVM_RANLIB NAMES llvm-ranlib HINTS "${SCFA_LINUX_LLVM_ROOT}/bin")
  if(NOT SCFA_LLVM_AR OR NOT SCFA_LLVM_RANLIB)
    message(FATAL_ERROR "A profile-guided build needs llvm-ar and llvm-ranlib: install llvm-18, or use the linux-clang-x64-release-plain preset.")
  endif()
  set(CMAKE_AR "${SCFA_LLVM_AR}")
  set(CMAKE_RANLIB "${SCFA_LLVM_RANLIB}")
  # A profile from older source still applies to the functions that did not change.
  add_compile_options("-fprofile-use=${SCFA_PGO_PROFILE}" -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin)
  add_link_options("-fprofile-use=${SCFA_PGO_PROFILE}")
  if(SCFA_THINLTO)
    add_compile_options(-flto=thin)
    add_link_options(-flto=thin)
    if(SCFA_WHOLE_PROGRAM_VTABLES)
      # Calls through a virtual function with one implementation in the program become direct (and can inline). The
      # headless and server binaries link everything statically, so hidden visibility hides nothing anyone uses.
      # Every object needs -fsplit-lto-unit, the C ones too, or lld refuses to mix them.
      add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fwhole-program-vtables> -fsplit-lto-unit -fvisibility=hidden)
      add_link_options(-fwhole-program-vtables)
    endif()
  endif()
endif()

# AddressSanitizer (the linux-clang-x64-asan preset, the asan workflow): every target is built to stop
# with a report at an out-of-bounds access, a use after free or a double free. Needs the sanitizer
# runtime (package libclang-rt-18-dev). The x64 small-block pool hides blocks of 4 KB or less from
# it, so an ASan build starts with the pool off (src/scfa/core/utils/Global.cpp).
option(SCFA_ASAN "Build with AddressSanitizer" OFF)
if(SCFA_ASAN)
  if(SCFA_PGO_GENERATE OR SCFA_PGO_PROFILE)
    message(FATAL_ERROR "SCFA_ASAN builds without a profile: use the linux-clang-x64-asan preset.")
  endif()
  add_compile_options(-fsanitize=address -fno-omit-frame-pointer -fno-optimize-sibling-calls)
  add_link_options(-fsanitize=address)
endif()

# ThreadSanitizer (the linux-clang-x64-tsan preset): reports two threads touching the same memory without ordering,
# among them two flags packed into one byte that sim workers write at once. Like ASan it turns the pool off by itself
# to see heap blocks of 4 KB or less, and keeps its runtime's global new and delete (src/scfa/core/utils/Global.cpp).
option(SCFA_TSAN "Build with ThreadSanitizer" OFF)
if(SCFA_TSAN)
  if(SCFA_ASAN OR SCFA_PGO_GENERATE OR SCFA_PGO_PROFILE)
    message(FATAL_ERROR "SCFA_TSAN builds alone, without ASan or a profile: use the linux-clang-x64-tsan preset.")
  endif()
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()

if(NOT SCFA_PLATFORM_POSIX)
  message(FATAL_ERROR "cmake/ScfaPosix.cmake needs a Linux, macOS or Android toolchain (cmake/toolchains/linux-clang-x64.cmake, macos-clang-arm64.cmake, android-*.cmake).")
endif()
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Apple)?Clang$" OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
  message(FATAL_ERROR "The POSIX build expects clang with the GNU driver: use a linux-clang-*, macos-clang-* or android-* preset.")
endif()
# The combinations the build is made for. SCFA_TARGET_ARCH comes from cmake/ScfaPlatform.cmake;
# Android is Linux there, as in platform/PlatformDefines.h.
if(NOT ((SCFA_PLATFORM_LINUX AND SCFA_ARCH_X64) OR SCFA_PLATFORM_MACOS_ARM64 OR
        (SCFA_PLATFORM_ANDROID AND SCFA_ARCH_ARM64)))
  message(FATAL_ERROR "The POSIX build targets Linux x86_64, macOS arm64 and Android arm64 and x86_64 (this is ${CMAKE_SYSTEM_NAME} ${SCFA_TARGET_ARCH}).")
endif()

# Every executable links with its whole list of undefined symbols rather than the first few (lld);
# Apple's ld always lists them all and has no such option.
if(SCFA_PLATFORM_LINUX)
  set(SCFA_LINK_ALL_ERRORS -Wl,--error-limit=0)
else()
  set(SCFA_LINK_ALL_ERRORS "")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")

# --- Build-wide settings ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Release optimises as the Windows builds' /O2 does: CMake appends its GNU
# default (-O3 -DNDEBUG) after the toolchain's -O2, so the later -O3 would win.
foreach(_lang C CXX ASM)
  string(REPLACE "-O3" "-O2" CMAKE_${_lang}_FLAGS_RELEASE "${CMAKE_${_lang}_FLAGS_RELEASE}")
  string(REPLACE "-O2 -DNDEBUG -O2 -DNDEBUG" "-O2 -DNDEBUG" CMAKE_${_lang}_FLAGS_RELEASE "${CMAKE_${_lang}_FLAGS_RELEASE}")
endforeach()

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

include(ScfaCoverage)
include(ScfaCodegen)
include(ScfaWarnings)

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
if(SCFA_PLATFORM_MACOS)
  set(SCFA_POSIX_MS_DIALECT -fms-volatile -DSCFA_NATIVE_DIALECT=1)
else()
  set(SCFA_POSIX_MS_DIALECT -fms-extensions -fms-volatile)
endif()

# --- Dependencies -----------------------------------------------------------------------
# Fetched and patched first (cmake/ScfaDependencies.cmake; its Windows-only ones are skipped), as
# adding one reads its tree (cmake/deps): zlib with its patch; Monocypher for the net channel
# (src/remote/net); zstd; GoogleTest; Mbed TLS for scfa_online (below). With
# SCFA_FETCH_DEPENDENCIES=OFF they must already be in dependencies/. Only Mbed TLS may be missing,
# and only in a build without the client, which then leaves scfa_online out.
option(SCFA_FETCH_DEPENDENCIES "Fetch and patch dependencies/ at configure time" ON)
if(SCFA_FETCH_DEPENDENCIES)
  set(SCFA_DEPENDENCIES_ONLY zlib-1.2.3 monocypher zstd googletest mbedtls)
  include(ScfaDependencies)
endif()
# zlib 1.2.3, with the Windows builds' source list.
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/zlib" "${CMAKE_BINARY_DIR}/deps/zlib")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/monocypher" "${CMAKE_BINARY_DIR}/deps/monocypher")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/zstd" "${CMAKE_BINARY_DIR}/deps/zstd")
add_subdirectory("${PROJECT_SOURCE_DIR}/cmake/deps/googletest" "${CMAKE_BINARY_DIR}/deps/googletest")
add_subdirectory("${PROJECT_SOURCE_DIR}/src/remote/net" "${CMAKE_BINARY_DIR}/remote/net")
add_executable(scfa_netchannel_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/remote/net/NetChannelTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/remote/net/StreamCompressionTests.cpp")
target_link_libraries(scfa_netchannel_tests PRIVATE scfa_netchannel scfa_monocypher gtest_main)
add_executable(scfa_gamelink_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/remote/net/GameLinkTests.cpp")
target_link_libraries(scfa_gamelink_tests PRIVATE scfa_netchannel scfa_monocypher gtest_main)
add_test(NAME remote_netchannel COMMAND scfa_netchannel_tests)
add_test(NAME remote_gamelink COMMAND scfa_gamelink_tests)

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

# The wire format of server-authoritative sessions (remote/sources.cmake, SCFA_REMOTE_SOURCES),
# after the engine's sources as in the Windows server-mode build: headless's wire checks
# use it, and the Linux game server will.
include("${PROJECT_SOURCE_DIR}/src/remote/sources.cmake")
# The client half too (SCFA_REMOTE_CLIENT_SOURCES), as Windows' server-mode scfa_engine links it:
# sim-side server-mode code (SetFocusArmy's driver lookup) calls into it.
foreach(_src IN LISTS SCFA_REMOTE_SOURCES SCFA_REMOTE_CLIENT_SOURCES)
  list(APPEND _scfa_sim_files "${PROJECT_SOURCE_DIR}/src/${_src}")
endforeach()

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

# The 64-bit half of legacy/math/X87Math.cpp (the msvc8_x87_* routines, legacy/math/X87Routines.h):
# on x86-64 the x87 unit runs them, in GNU syntax for System V (plan WPL.10); without one (ARM64)
# they are software, bit for bit the same (legacy/math/X87Soft.cpp, #262). SCFA_SOFT_X87 takes the
# software on x86-64 too, to compare.
option(SCFA_SOFT_X87 "Run legacy/math's x87 routines in software even where an x87 unit exists" OFF)
if(SCFA_ARCH_X87 AND NOT SCFA_SOFT_X87)
  enable_language(ASM)
  target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Math64.S")
else()
  target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Soft.cpp")
  target_compile_definitions(scfa_sim_settings INTERFACE SCFA_SOFT_X87=1)
endif()
# scfa::gal::Math without D3DX (plan WPR.12; Windows' scfa_main links it too, #317).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/scfa/gal/MatrixPortable.cpp")
# The Win32 calls the shared code makes, on POSIX (plan WPL.5).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/Win32Shim.cpp")
# The system services the shim and the diagnostics read, per system (/proc on Linux, Mach on macOS).
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/SystemPosix.cpp")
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
target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/FpEnvPosix.cpp")
if(SCFA_ARCH_X64)
  target_link_options(scfa_sim_settings INTERFACE "-Wl,--wrap=pthread_create")
endif()

# The Windows build's engine definitions without the Win32 ones (WIN32,
# _WINDOWS, WIN32_LEAN_AND_MEAN, NOMINMAX, UNICODE, _CRT_*).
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
  "${SCFA_DEPENDENCIES_DIR}/zlib-1.2.3")
target_link_libraries(scfa_sim_settings INTERFACE scfa_codegen)
target_link_libraries(scfa_sim PUBLIC zlib123 scfa_monocypher scfa_zstd)
# The client half of server mode (remote/client/ServerConnect.cpp, /connectserver) holds the channel to the server:
# every program built from scfa_sim links the net channel, as Windows' server-mode scfa_main does.
target_link_libraries(scfa_sim PUBLIC scfa_netchannel)
# dlopen/dlsym (Win32Shim's LoadLibrary) and dladdr (symbol names in call stacks): part of
# glibc's libc since 2.34 and of macOS's libSystem, libdl on bionic.
if(SCFA_PLATFORM_ANDROID)
  target_link_libraries(scfa_sim_settings INTERFACE ${CMAKE_DL_LIBS})
endif()

set(_scfa_sim_options
  # SCFA_PLATFORM_LINUX and the other platform macros (see the header).
  "SHELL:-include platform/PlatformDefines.h"
  # The Windows names the shared code uses (plan WPL.5).
  "SHELL:-include platform/PosixCompat.h"
  ${SCFA_POSIX_MS_DIALECT}
  # std::thread and the pthread calls in src/legacy/thread.
  -pthread
  -Wall
  ${SCFA_WARNING_OPTIONS}
  # Options clang 18 does not know yet (the Windows build uses a newer clang).
  -Wno-unknown-warning-option)
target_compile_options(scfa_sim_settings INTERFACE "$<$<COMPILE_LANGUAGE:C,CXX>:${_scfa_sim_options}>")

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
  add_subdirectory("${PROJECT_SOURCE_DIR}/tools/setup" "${CMAKE_BINARY_DIR}/setup")
  add_subdirectory("${PROJECT_SOURCE_DIR}/tools/release-sign" "${CMAKE_BINARY_DIR}/release-sign")
  add_executable(scfa_online_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/online/OnlineTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/LauncherHandoffTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/DiscordPresenceTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/HostedGameTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/UpdateRulesTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/MapGeneratorTests.cpp" "${PROJECT_SOURCE_DIR}/src/moho/app/MapGenerator.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/ResumableDownloadTests.cpp" "${PROJECT_SOURCE_DIR}/tests/online/TlsThreadingTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/SteamLinkTests.cpp" "${PROJECT_SOURCE_DIR}/tests/online/PhoneShareTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/online/QrCodeTests.cpp")
  target_include_directories(scfa_online_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_online_tests PRIVATE scfa_online scfa_update scfa_mbedtls gtest_main zlib123 scfa_zstd)
  # The Steam client's library and overlay, as stand-ins the Steam status loads (issue #560, SteamLinkTests.cpp).
  add_library(scfa_fake_steamclient MODULE EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/online/FakeSteamClient.cpp")
  add_library(scfa_fake_steamoverlay MODULE EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/online/FakeSteamOverlay.cpp")
  foreach(_fake scfa_fake_steamclient scfa_fake_steamoverlay)
    target_include_directories(${_fake} PRIVATE "${PROJECT_SOURCE_DIR}/src")
  endforeach()
  add_dependencies(scfa_online_tests scfa_fake_steamclient scfa_fake_steamoverlay)
  target_compile_definitions(scfa_online_tests PRIVATE
    "SCFA_FAKE_STEAMCLIENT=\"$<TARGET_FILE:scfa_fake_steamclient>\""
    "SCFA_FAKE_STEAMOVERLAY=\"$<TARGET_FILE:scfa_fake_steamoverlay>\"")
  add_test(NAME online COMMAND scfa_online_tests)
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
target_compile_definitions(scfa_sim_math_tests PRIVATE
  SCFA_SIM_MATH_GOLDEN="${PROJECT_SOURCE_DIR}/tests/sim_math/golden.txt"
)
# The platform's recorded differences from the golden file, named as the test names the platform.
if(SCFA_PLATFORM_MACOS)
  set(_scfa_sim_math_known "${PROJECT_SOURCE_DIR}/tests/sim_math/known_macos-${SCFA_TARGET_ARCH}.txt")
elseif(SCFA_PLATFORM_ANDROID)
  set(_scfa_sim_math_known "${PROJECT_SOURCE_DIR}/tests/sim_math/known_android-${SCFA_TARGET_ARCH}.txt")
else()
  set(_scfa_sim_math_known "${PROJECT_SOURCE_DIR}/tests/sim_math/known_linux-${SCFA_TARGET_ARCH}.txt")
endif()
if(EXISTS "${_scfa_sim_math_known}")
  target_compile_definitions(scfa_sim_math_tests PRIVATE SCFA_SIM_MATH_KNOWN="${_scfa_sim_math_known}")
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
add_test(NAME sim_math COMMAND "$<TARGET_FILE:scfa_sim_math_tests>" ${_scfa_sim_math_args})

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
add_test(NAME math_types COMMAND "$<TARGET_FILE:scfa_math_types_tests>" "${_scfa_math_types_golden}")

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
target_link_options(scfa-sim-link PRIVATE ${SCFA_LINK_ALL_ERRORS})

# --- headless (plan WPL.7) --------------------------------------------------------------
# The headless replay runner on Linux: headless/sources.cmake on every scfa_sim object, as on
# Windows (a plain Lua state for sync packets and launch configs, no window-shell entry, no
# userInit.lua). Linux has one architecture, so the file is `headless`, without the
# Windows x64 build's `_x64`.
include("${PROJECT_SOURCE_DIR}/src/headless/sources.cmake")
set(_scfa_headless_files "")
foreach(_src IN LISTS SCFA_HEADLESS_SOURCES)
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
target_compile_definitions(headless PRIVATE SCFA_SERVER_MODE=1)
target_link_options(headless PRIVATE ${SCFA_LINK_ALL_ERRORS})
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
  # The links' own tests (tests/CMakeLists.txt builds them on Windows), with their own main (--bind, --marker).
  add_executable(scfa_netlink_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/netlink/NetlinkTests.cpp"
    "${PROJECT_SOURCE_DIR}/tests/netlink/RelayPairingTests.cpp" "${PROJECT_SOURCE_DIR}/tests/netlink/RelayPairingProbe.c")
  # The probe alone reads libjuice's internal headers.
  set_source_files_properties("${PROJECT_SOURCE_DIR}/tests/netlink/RelayPairingProbe.c" PROPERTIES
    INCLUDE_DIRECTORIES "${SCFA_DEPENDENCIES_DIR}/libjuice/src;${SCFA_DEPENDENCIES_DIR}/libjuice/include/juice")
  target_link_libraries(scfa_netlink_tests PRIVATE scfa_netlink scfa_codegen gtest)
  add_test(NAME netlink COMMAND scfa_netlink_tests)
  target_compile_definitions(headless PRIVATE SCFA_HEADLESS_LIVE=1)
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
  "${PROJECT_SOURCE_DIR}/src/server/ServerNet.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ServerViews.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpEncoder.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpRouter.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpRecorder.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RecoveryFeed.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SessionLoad.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/ReplayLuaState.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/StateDigest.cpp"
)
target_link_libraries(server PRIVATE scfa_sim scfa_netchannel scfa_monocypher)
target_compile_definitions(server PRIVATE SCFA_SERVER_MODE=1)
target_link_options(server PRIVATE ${SCFA_LINK_ALL_ERRORS})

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
  "${PROJECT_SOURCE_DIR}/src/server/RoomSignaller.cpp")
target_link_libraries(scfa_seat_tests PRIVATE scfa_sim scfa_netchannel scfa_monocypher gtest_main)
target_compile_definitions(scfa_seat_tests PRIVATE SCFA_SERVER_MODE=1)
target_link_options(scfa_seat_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME server_seat COMMAND scfa_seat_tests)

# Plan WP17.2: a client of the control API, for operators and tests.
add_executable(scfa_server_control EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/server-control/ControlMain.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/ControlChannel.cpp")
target_include_directories(scfa_server_control PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_server_control PRIVATE scfa_netchannel scfa_monocypher)

add_executable(scfa_server_probe EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/server-probe/ProbeMain.cpp"
  "${PROJECT_SOURCE_DIR}/src/server/RoomScriptData.cpp"
  "${PROJECT_SOURCE_DIR}/tools/server-probe/ProbeRebuild.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/SessionLoad.cpp"
  "${PROJECT_SOURCE_DIR}/src/headless/ReplayLuaState.cpp")
target_link_libraries(scfa_server_probe PRIVATE scfa_sim scfa_netchannel scfa_monocypher)
target_compile_definitions(scfa_server_probe PRIVATE SCFA_SERVER_MODE=1)
target_link_options(scfa_server_probe PRIVATE ${SCFA_LINK_ALL_ERRORS})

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
  # The client's walk lead: a looping track moved on a pose's bones.
  "${PROJECT_SOURCE_DIR}/tests/remote/AnimationTracksTests.cpp"
  # Own shots made while their unit is shown ahead.
  "${PROJECT_SOURCE_DIR}/tests/remote/ShotLeadTests.cpp"
  # The state digest's Lua Sync part: equal in two processes though tostring's addresses differ (issue #637).
  "${PROJECT_SOURCE_DIR}/tests/remote/StateDigestTests.cpp" "${PROJECT_SOURCE_DIR}/src/headless/StateDigest.cpp"
  # Plan WP9.5: a beam's create parameters from the server's recorder, through the lane, into the client's beam.
  "${PROJECT_SOURCE_DIR}/src/server/EffectOpEncoder.cpp" "${PROJECT_SOURCE_DIR}/src/server/EffectOpRecorder.cpp")
target_link_libraries(scfa_remote_tests PRIVATE scfa_sim gtest_main)
target_compile_definitions(scfa_remote_tests PRIVATE SCFA_SERVER_MODE=1
  SCFA_SYNC_POLICY_DIR="${PROJECT_SOURCE_DIR}/tools/sync-routing/policy")
target_link_options(scfa_remote_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME remote_wire COMMAND scfa_remote_tests)
# The Sync routing policy generator (tools/sync-routing/policy_gen.py) and its acceptance rule.
find_program(SCFA_PYTHON3 NAMES python3 python)
if(SCFA_PYTHON3)
  add_test(NAME sync_policy_gen COMMAND "${SCFA_PYTHON3}" "${PROJECT_SOURCE_DIR}/tools/sync-routing/test_policy_gen.py")
endif()

# platform::net on BSD sockets (issue #259): loopback sockets and the socket events moho/net's
# lockstep transport waits on.
add_executable(scfa_platform_net_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/PlatformNetTests.cpp")
target_link_libraries(scfa_platform_net_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_platform_net_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME platform_net COMMAND scfa_platform_net_tests)
# What the lobby puts on the wire for another player (LOBMSG_NewPeer), as Windows runs it: the
# Windows game's bytes, which an LP64 u_long does not have.
add_executable(scfa_lobby_wire_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/MatchLobbyWireTests.cpp")
target_link_libraries(scfa_lobby_wire_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_lobby_wire_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME lobby_wire COMMAND scfa_lobby_wire_tests)
# A multiplayer save passed over the lobby link (moho/net/SessionSave.cpp, issue #576).
add_executable(scfa_session_save_transfer_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/SessionSaveTransferTests.cpp")
target_link_libraries(scfa_session_save_transfer_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_session_save_transfer_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME session_save_transfer COMMAND scfa_session_save_transfer_tests)
# Recon blip records: entity update scroll snapshots, and the blip max health a multiplayer save keeps (issue #578).
add_executable(scfa_recon_scroll_packet_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/ReconScrollPacketTests.cpp")
target_link_libraries(scfa_recon_scroll_packet_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_recon_scroll_packet_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME recon_scroll_packet COMMAND scfa_recon_scroll_packet_tests)
# The default animation skeleton saved through a pose's shared_ptr (issue #578).
add_executable(scfa_default_skeleton_archive_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/DefaultSkeletonArchiveTests.cpp")
target_link_libraries(scfa_default_skeleton_archive_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_default_skeleton_archive_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME default_skeleton_archive COMMAND scfa_default_skeleton_archive_tests)
# The game's TCP stream (launcher link's link, a live replay's stream) over loopback sockets, as Windows
# runs it.
add_executable(scfa_tcp_stream_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/TcpStreamTests.cpp")
target_link_libraries(scfa_tcp_stream_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_tcp_stream_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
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
  "${PROJECT_SOURCE_DIR}/tests/online/LauncherPathTextTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/moho/app/LauncherPaths.cpp" "${PROJECT_SOURCE_DIR}/src/update/Utf8Path.cpp"
  # FAF game files staged by the launcher, put in place at the next start.
  "${PROJECT_SOURCE_DIR}/tests/online/GameFilesUpdateTests.cpp")
target_link_libraries(scfa_win32_shim_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_win32_shim_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME win32_shim_handles COMMAND scfa_win32_shim_tests)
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
# Two CNetUDPConnectors in one process over loopback sockets and through peer transports, as
# Windows runs them (tests/CMakeLists.txt).
add_executable(scfa_peer_transport_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/PeerTransportTests.cpp")
target_link_libraries(scfa_peer_transport_tests PRIVATE scfa_sim gtest)
target_link_options(scfa_peer_transport_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME net_peer_transport COMMAND scfa_peer_transport_tests)
add_executable(scfa_fast_retransmit_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/FastRetransmitTests.cpp")
target_link_libraries(scfa_fast_retransmit_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_fast_retransmit_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME net_fast_retransmit COMMAND scfa_fast_retransmit_tests)
# The end of a UDP connector (Destroy, the goodbyes, the connector deleted), as Windows runs it.
add_executable(scfa_udp_connector_lifetime_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/net/UdpConnectorLifetimeTests.cpp")
target_link_libraries(scfa_udp_connector_lifetime_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_udp_connector_lifetime_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME net_udp_connector_lifetime COMMAND scfa_udp_connector_lifetime_tests)
# The network bench (tests/net/NetBench.cpp, tools/netbench): not a test, as on Windows.
add_executable(scfa_netbench EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/net/NetBench.cpp")
target_link_libraries(scfa_netbench PRIVATE scfa_sim scfa_netchannel scfa_monocypher)
target_compile_definitions(scfa_netbench PRIVATE SCFA_SERVER_MODE=1)
target_link_options(scfa_netbench PRIVATE ${SCFA_LINK_ALL_ERRORS})

# The libm gate (plan WPL.13): the scfa_sim objects call no host libm transcendental outside
# tests/linux/libm_allowlist.txt; headless is not built while one does. Linux and macOS run it with
# python3, nm and objdump from PATH. Android runs it with the NDK's llvm-nm and llvm-objdump, which
# read its objects (AArch64's, and a Windows host has no nm or objdump), so a failure of either
# fails the gate (LibmGate.py), and with the Python sync_policy_gen runs; the object list goes in
# a response file, as on a Windows host it is longer than a command line may be.
if(SCFA_PLATFORM_ANDROID)
  if(NOT CMAKE_NM OR NOT CMAKE_OBJDUMP OR NOT SCFA_PYTHON3)
    message(FATAL_ERROR "The libm gate needs the NDK's llvm-nm and llvm-objdump and Python 3 (CMAKE_NM "
                        "'${CMAKE_NM}', CMAKE_OBJDUMP '${CMAKE_OBJDUMP}', SCFA_PYTHON3 '${SCFA_PYTHON3}').")
  endif()
  # One file per configuration, for the multi-configuration generators, without the precompiled
  # header, which TARGET_OBJECTS lists and no nm reads.
  set(_scfa_libm_gate_list "${CMAKE_BINARY_DIR}/scfa_sim_objects-$<CONFIG>.rsp")
  file(GENERATE OUTPUT "${_scfa_libm_gate_list}"
       CONTENT "$<JOIN:$<FILTER:$<TARGET_OBJECTS:scfa_sim>,EXCLUDE,\\.pch$>,\n>\n")
  set(_scfa_libm_gate_command "${CMAKE_COMMAND}" -E env "SCFA_NM=${CMAKE_NM}" "SCFA_OBJDUMP=${CMAKE_OBJDUMP}"
      "${SCFA_PYTHON3}")
  set(_scfa_libm_gate_objects "@${_scfa_libm_gate_list}")
else()
  set(_scfa_libm_gate_command python3)
  set(_scfa_libm_gate_objects "$<TARGET_OBJECTS:scfa_sim>")
endif()
add_custom_target(scfa_sim_libm_gate
  COMMAND ${_scfa_libm_gate_command} "${PROJECT_SOURCE_DIR}/tests/linux/LibmGate.py"
          "${PROJECT_SOURCE_DIR}/tests/linux/libm_allowlist.txt" "${_scfa_libm_gate_objects}"
  DEPENDS scfa_sim
  COMMAND_EXPAND_LISTS
  COMMENT "Checking scfa_sim's libm transcendental calls against tests/linux/libm_allowlist.txt"
  VERBATIM)
add_dependencies(headless scfa_sim_libm_gate)

# --- scfa_registration_dump_sim (plan WPL.4) ----------------------------------------------
# What the static initialisers of the Linux scfa_sim objects registered (tests/registry): its
# sections must equal Windows' scfa_registration_dump_sim (src/CMakeLists.txt).
add_executable(scfa_registration_dump_sim EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/registry/RegistrationDump.cpp")
target_link_libraries(scfa_registration_dump_sim PRIVATE scfa_sim)

# Regression for lua damage stack; no game data required.
add_executable(scfa_damage_callback_stack_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/lua/DamageCallbackStackTests.cpp")
target_link_libraries(scfa_damage_callback_stack_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_damage_callback_stack_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME damage_callback_stack COMMAND scfa_damage_callback_stack_tests)
set_tests_properties(damage_callback_stack PROPERTIES LABELS "Sim")

# Occupation manager lifecycle, plus a linker-wrap trace of which new/delete
# overloads it calls; no game data required. Linux only: Apple's ld has no --wrap.
if(SCFA_PLATFORM_LINUX)
  add_executable(scfa_occupation_manager_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/collision_allocator/OccupationManagerTests.cpp")
  target_link_libraries(scfa_occupation_manager_tests PRIVATE scfa_sim gtest_main)
  set_target_properties(scfa_occupation_manager_tests PROPERTIES FOLDER "Tests/Sim")
  add_test(NAME occupation_manager COMMAND scfa_occupation_manager_tests)
  set_tests_properties(occupation_manager PROPERTIES LABELS "Sim")
  target_compile_definitions(scfa_occupation_manager_tests PRIVATE SCFA_OCCUPATION_DELETE_TRACE=1)
  target_link_options(scfa_occupation_manager_tests PRIVATE -Wl,--wrap=_Znwm -Wl,--wrap=_Znam -Wl,--wrap=_ZdlPv -Wl,--wrap=_ZdaPv)
endif()

# RScmResource::GetSkeleton from eight threads at once (#396); no game data required.
add_executable(scfa_skeleton_build_thread_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/resource/SkeletonBuildThreadTests.cpp")
target_link_libraries(scfa_skeleton_build_thread_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_skeleton_build_thread_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME skeleton_build_threads COMMAND scfa_skeleton_build_thread_tests)
set_tests_properties(skeleton_build_threads PROPERTIES LABELS "Sim")

# The sim job stream's FinishAll with the pool's one worker held by an older job; no game data required.
add_executable(scfa_jobstream_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/JobStreamTests.cpp")
target_link_libraries(scfa_jobstream_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_jobstream_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME jobstream COMMAND scfa_jobstream_tests)
set_tests_properties(jobstream PROPERTIES LABELS "Sim")

# Path cluster builds whose boundary contacts outgrow the node list's inline storage.
add_executable(scfa_cluster_build_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/ClusterBuildTests.cpp")
target_link_libraries(scfa_cluster_build_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_cluster_build_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME cluster_build COMMAND scfa_cluster_build_tests)
set_tests_properties(cluster_build PROPERTIES TIMEOUT 30 LABELS "Sim")

# Same-walk retries for attached entities: a parked parent ends the child's retries at once (issue #672).
add_executable(scfa_task_stage_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/TaskStageTests.cpp")
target_link_libraries(scfa_task_stage_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_task_stage_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME task_stage COMMAND scfa_task_stage_tests)
set_tests_properties(task_stage PROPERTIES TIMEOUT 30 LABELS "Sim")

# A scenario whose map didn't load is loaded again on the next request.
add_executable(scfa_wld_session_loader_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/sim/WldSessionLoaderTests.cpp")
target_link_libraries(scfa_wld_session_loader_tests PRIVATE scfa_sim gtest_main)
set_target_properties(scfa_wld_session_loader_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME wld_session_loader COMMAND scfa_wld_session_loader_tests)
set_tests_properties(wld_session_loader PROPERTIES TIMEOUT 30 LABELS "Sim")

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
# The /NUMA node search with the CPU counts large Linux hosts report (issue #639).
_scfa_linux_portable_test(scfa_numa_node_search_tests numa_node_search tests/sim/NumaNodeSearchTests.cpp)
# Which units an order of FAF's orders panel goes to: factories alone get an attack-move as their rally point.
_scfa_linux_portable_test(scfa_script_order_route_tests script_order_route tests/sim/ScriptOrderRouteTests.cpp)
_scfa_linux_portable_test(scfa_visual_preset_tests visual_preset
  tests/render/VisualPresetTests.cpp src/moho/render/VisualPreset.cpp)
_scfa_linux_portable_test(scfa_device_class_tests device_class
  tests/render/DeviceClassTests.cpp src/moho/render/DeviceClass.cpp src/moho/render/VisualPreset.cpp)
_scfa_linux_portable_test(scfa_scripted_decal_tests scripted_decal_placement tests/scripted_decal/PlacementTests.cpp)
_scfa_linux_portable_test(scfa_effect_scan_tests effect_scan tests/effect_scan/EffectScanTests.cpp)
_scfa_linux_portable_test(scfa_effect_op_encoder_tests effect_op_encoder
  tests/server/EffectOpEncoderTests.cpp tests/server/EffectOpRouterTests.cpp tests/server/EffectLaneApplierTests.cpp
  src/server/EffectOpEncoder.cpp src/server/EffectOpRouter.cpp src/remote/wire/EffectLane.cpp
  src/remote/client/EffectLaneApplier.cpp)
_scfa_linux_portable_test(scfa_interp_buffer_tests interp_buffer
  tests/remote/InterpBufferTests.cpp src/remote/client/InterpBuffer.cpp src/remote/client/BeatSynthesis.cpp
  src/remote/client/DisplayModel.cpp src/remote/client/BeatClock.cpp)
_scfa_linux_portable_test(scfa_own_unit_predictor_tests own_unit_predictor
  tests/remote/OwnUnitPredictorTests.cpp tests/remote/WalkPhaseTests.cpp src/remote/client/OwnUnitPredictor.cpp
  src/remote/client/BeatSynthesis.cpp)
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

# The software x87 (legacy/math/X87Soft.cpp, #262): its double fast path against its exact model,
# on every target.
add_executable(scfa_x87_soft_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87SoftTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Soft.cpp")
target_include_directories(scfa_x87_soft_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_x87_soft_tests PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_x87_soft_tests PRIVATE scfa_codegen gtest_main)
add_test(NAME x87_soft COMMAND scfa_x87_soft_tests)
set_target_properties(scfa_x87_soft_tests PROPERTIES FOLDER "Tests/Sim")
set_tests_properties(x87_soft PROPERTIES LABELS "Sim")
# The tools that measure it (tools/x87-oracle): one hash per routine over every float input and a seeded corpus: equal on x86-64 and ARM64 means
# the ARM64 build gives the bits the oracle below proves against the x87 unit.
add_executable(scfa_x87_soft_digest EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87SoftDigest.cpp"
  "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Soft.cpp")
target_include_directories(scfa_x87_soft_digest PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_x87_soft_digest PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_x87_soft_digest PRIVATE scfa_codegen -pthread)
# The same routines against the x87 unit itself (legacy/math/X87Math64.S), where there is one: all
# 2^32 inputs of the one-argument routines and random corpora of the rest (tools/x87-oracle/X87Oracle.cpp).
if(SCFA_ARCH_X87)
  enable_language(ASM)
  add_executable(scfa_x87_oracle EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87Oracle.cpp"
    "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Soft.cpp" "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Math64.S")
  target_include_directories(scfa_x87_oracle PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_compile_options(scfa_x87_oracle PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include platform/PlatformDefines.h>")
  target_link_libraries(scfa_x87_oracle PRIVATE scfa_codegen -pthread)
endif()

file(GLOB _scfa_core_test_sources "${PROJECT_SOURCE_DIR}/tests/core/*.cpp")
add_executable(scfa_core_tests EXCLUDE_FROM_ALL ${_scfa_core_test_sources})
target_link_libraries(scfa_core_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_core_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME core COMMAND scfa_core_tests)

add_executable(scfa_netcore_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/netcore/NetCoreTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/netcore/NetStampTests.cpp")
target_link_libraries(scfa_netcore_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_netcore_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME netcore COMMAND scfa_netcore_tests /rejoinkeyfile "${CMAKE_CURRENT_BINARY_DIR}/rejoin_test_seat.key")

# The touch controls' gestures and the touch scheme Griff's rules (issue #480), as tests/CMakeLists.txt builds them on
# Windows; no engine, SDL or system needed, so CI's Linux job runs them.
file(GLOB _scfa_touch_test_sources "${PROJECT_SOURCE_DIR}/tests/touch/*.cpp")
add_executable(scfa_touch_tests EXCLUDE_FROM_ALL ${_scfa_touch_test_sources}
  "${PROJECT_SOURCE_DIR}/src/platform/touch/TouchInput.cpp" "${PROJECT_SOURCE_DIR}/src/platform/touch/Stroke.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/touch/Rail.cpp" "${PROJECT_SOURCE_DIR}/src/platform/touch/Draft.cpp"
  "${PROJECT_SOURCE_DIR}/src/platform/touch/PageInput.cpp")
target_include_directories(scfa_touch_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_touch_tests PRIVATE scfa_codegen gtest_main)
target_link_options(scfa_touch_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME touch_controls COMMAND scfa_touch_tests)

file(GLOB _scfa_container_test_sources "${PROJECT_SOURCE_DIR}/tests/containers/*.cpp")
add_executable(scfa_container_tests EXCLUDE_FROM_ALL ${_scfa_container_test_sources})
target_link_libraries(scfa_container_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_container_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME containers COMMAND scfa_container_tests)

file(GLOB _scfa_reflection_test_sources "${PROJECT_SOURCE_DIR}/tests/reflection/*.cpp")
add_executable(scfa_reflection_tests EXCLUDE_FROM_ALL ${_scfa_reflection_test_sources})
target_link_libraries(scfa_reflection_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_reflection_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME reflection COMMAND scfa_reflection_tests)

# Recorded games played back by headless (tests/replay/ReplayPlaybackTests.cpp); skipped without SCFA_REPLAY_DATA.
add_executable(scfa_replay_playback_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/replay/ReplayPlaybackTests.cpp")
target_link_libraries(scfa_replay_playback_tests PRIVATE scfa_codegen gtest_main)
# scfa_codegen brings no include path: the test includes platform/PlatformDefines.h from src.
target_include_directories(scfa_replay_playback_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(scfa_replay_playback_tests PRIVATE SCFA_HEADLESS_EXE="$<TARGET_FILE:headless>" SCFA_HEADLESS_SERVER_MODE=1
  SCFA_REPLAY_ZOO_DIR="${PROJECT_SOURCE_DIR}/tests/replay/zoo")
add_dependencies(scfa_replay_playback_tests headless)
add_test(NAME replay_playback COMMAND scfa_replay_playback_tests)
set_tests_properties(replay_playback PROPERTIES TIMEOUT 7200)

# The Lua VM, parser, libraries and LuaObject API (tests/lua/Lua*.cpp; the folder's two other
# files are executables of their own).
file(GLOB _scfa_lua_test_sources "${PROJECT_SOURCE_DIR}/tests/lua/Lua*.cpp")
add_executable(scfa_lua_tests EXCLUDE_FROM_ALL ${_scfa_lua_test_sources})
target_link_libraries(scfa_lua_tests PRIVATE scfa_sim gtest_main)
target_compile_definitions(scfa_lua_tests PRIVATE
  "SCFA_LAUNCHER_UPDATES_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher/updates.lua\""
  "SCFA_LAUNCHER_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher\""
  "SCFA_GRIFF_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/griff\""
  "SCFA_USER_INIT_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/lua/userInit.lua\""
  "SCFA_HOOK_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/lua\"")
target_link_options(scfa_lua_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME lua COMMAND scfa_lua_tests)

# The startup helpers' path tests (tests/startup), as Windows runs them: scfa_sim compiles
# moho/misc/StartupHelpers.cpp. StartupArgsTests.cpp swaps the MSVC CRT's __argc and __argv, which
# only Windows' <cstdlib> declares.
add_executable(scfa_startup_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/startup/StartupPathTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/startup/EnvNamesTests.cpp")
target_link_libraries(scfa_startup_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_startup_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME startup COMMAND scfa_startup_tests)

# scfa-lua.nx2 and the mounted archives (tests/zip), as Windows runs them: scfa_sim compiles the zip
# reader and the file system, among them the launcher's game-file update without a restart, which
# swaps archives under a running game.
include("${PROJECT_SOURCE_DIR}/cmake/ScfaLuaArchive.cmake")
add_executable(scfa_fa_lua_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/zip/ScfaLuaOverridesTests.cpp")
target_link_libraries(scfa_fa_lua_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_fa_lua_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_dependencies(scfa_fa_lua_tests scfa_fa_lua_archive)
target_compile_definitions(scfa_fa_lua_tests PRIVATE
  "SCFA_FA_LUA_ARCHIVE=\"${SCFA_FA_LUA_ARCHIVE}\"" "SCFA_FA_LUA_SOURCE=\"${SCFA_FA_LUA_DIR}\"")
set_target_properties(scfa_fa_lua_tests PROPERTIES FOLDER "Tests/Zip")
add_test(NAME fa_lua_overrides COMMAND scfa_fa_lua_tests)
set_tests_properties(fa_lua_overrides PROPERTIES LABELS "Zip")

# Formation instances given units that are not Unit (the UI's own), as Windows runs them.
add_executable(scfa_formation_iunit_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/ai/FormationInstanceIUnitTests.cpp")
target_link_libraries(scfa_formation_iunit_tests PRIVATE scfa_sim gtest_main)
target_link_options(scfa_formation_iunit_tests PRIVATE ${SCFA_LINK_ALL_ERRORS})
add_test(NAME formation_iunit COMMAND scfa_formation_iunit_tests)

# --- scfa_tests --------------------------------------------------------------------------
# Every GoogleTest executable of the Linux build (cmake/ScfaTests.cmake).
include(ScfaTests)
scfa_add_tests_target("${PROJECT_SOURCE_DIR}")
