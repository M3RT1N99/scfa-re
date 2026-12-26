# Added in our engine implementation (macOS milestone, #271): macOS on Apple silicon (arm64) with the
# LLVM of the other systems, native code with the GNU driver - no clang-cl, no MSVC ABI. Used by the
# macos-clang-arm64-* presets.
#
#   cmake --preset macos-clang-arm64-release && cmake --build --preset macos-clang-arm64-release
#
# The top-level CMakeLists.txt sees this file's name and builds the POSIX project
# (cmake/ScfaPosix.cmake) instead of the Windows one.
#
# Code generation (what the simulation's results depend on) is in cmake/settings/exact.cmake, shared
# with the other toolchains. Here: the target, the tools and the compiler.

include("${CMAKE_CURRENT_LIST_DIR}/scfa-legacy-names.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaTools.cmake")

set(CMAKE_SYSTEM_NAME Darwin)
set(CMAKE_SYSTEM_PROCESSOR arm64)
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "One architecture per build (cmake/ScfaPlatform.cmake)")
scfa_tool_of(_scfa_oldest_macos MACOS oldest-macos RELEASE)
set(CMAKE_OSX_DEPLOYMENT_TARGET ${_scfa_oldest_macos} CACHE STRING "Oldest macOS the build runs on")

# ---- Xcode: the SDK, the linker, Metal's tools and the signing ----

# A Mac can have several: one that is new enough is taken, also when an older one is active.
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaXcode.cmake")
scfa_tool_of(_scfa_oldest MACOS sdk RELEASE)
set(_scfa_released "")
if(SCFA_TOOLS_OF_RELEASE OR SCFA_EXPECT_VERSION) # as scfa_at_least asks below
  set(_scfa_released RELEASED)
endif()
scfa_use_xcode("${_scfa_oldest}" ${_scfa_released})

# The SDK of that Xcode, as its linker is used. A newer SDK beside an older linker
# fails the link ("tapi error: malformed file ... unknown architecture arm64e"), as after a macOS update brings newer
# Command Line Tools. The name without a version (MacOSX.sdk) stays valid when that Xcode updates. -D
# CMAKE_OSX_SYSROOT=<path> names another.
# FORCE: a build folder from before this line has the name in its cache, and nothing behind it.
if(NOT CMAKE_OSX_SYSROOT)
  # SDKROOT is left out of the query: one left in the environment by another tool can name another Xcode's SDK.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=SDKROOT xcrun --show-sdk-path
    OUTPUT_VARIABLE _scfa_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT IS_DIRECTORY "${_scfa_sdk}")
    message(FATAL_ERROR "xcrun names no macOS SDK: reinstall Xcode or the Command Line Tools (xcode-select --install), "
                        "or name one with -DCMAKE_OSX_SYSROOT=<path>")
  endif()
  set(CMAKE_OSX_SYSROOT "${_scfa_sdk}" CACHE PATH "The macOS SDK, from the active Xcode or Command Line Tools" FORCE)
endif()

scfa_sdk_version(_scfa_sdk_version "${CMAKE_OSX_SYSROOT}")
set(_scfa_xcode "the newest Xcode, from the App Store or beside yours from https://xcodereleases.com")
if(_scfa_released) # the newest one can be what does not fit
  string(CONCAT _scfa_xcode "an Xcode with the macOS SDK ${_scfa_oldest}, beside yours from https://xcodereleases.com, "
    "which names the SDK of each")
endif()
scfa_at_least(MACOS sdk "${_scfa_sdk_version}" "a macOS SDK" "${_scfa_xcode}")

# ---- LLVM ----

# The one that scfa fetches (cmake/ScfaBringTools.cmake), or another one that is new enough: -DSCFA_MACOS_LLVM_ROOT, or
# LLVM_ROOT in the environment. No other of this computer is looked for, and none of Xcode.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES SCFA_MACOS_LLVM_ROOT)
if(NOT SCFA_MACOS_LLVM_ROOT)
  if(EXISTS "$ENV{LLVM_ROOT}/bin/clang++")
    set(SCFA_MACOS_LLVM_ROOT "$ENV{LLVM_ROOT}")
  else()
    include("${CMAKE_CURRENT_LIST_DIR}/../ScfaBringTools.cmake")
    scfa_fetched_llvm(SCFA_MACOS_LLVM_ROOT MACOS)
  endif()
endif()
set(_scfa_clang_banner "")
if(SCFA_MACOS_LLVM_ROOT)
  execute_process(COMMAND "${SCFA_MACOS_LLVM_ROOT}/bin/clang++" --version OUTPUT_VARIABLE _scfa_clang_banner
    ERROR_QUIET RESULT_VARIABLE _scfa_none)
endif()
scfa_clang_version(_scfa_clang_version "${_scfa_clang_banner}")
scfa_at_least(MACOS llvm "${_scfa_clang_version}" "LLVM" "scfa fetch")
set(_scfa_clang "${SCFA_MACOS_LLVM_ROOT}/bin/clang")
set(_scfa_clangxx "${SCFA_MACOS_LLVM_ROOT}/bin/clang++")
# Its own, as Apple's read no object that this LLVM writes for the linker's optimization.
set(CMAKE_AR "${SCFA_MACOS_LLVM_ROOT}/bin/llvm-ar" CACHE FILEPATH "Makes the libraries" FORCE)
set(CMAKE_RANLIB "${SCFA_MACOS_LLVM_ROOT}/bin/llvm-ranlib" CACHE FILEPATH "Makes the libraries' index" FORCE)
set(CMAKE_NM "${SCFA_MACOS_LLVM_ROOT}/bin/llvm-nm" CACHE FILEPATH "Lists names" FORCE)
# --no-default-config: a file in ~/.config/clang would add its options to each command, and nothing would tell.
set(SCFA_MACOS_COMPILER_OPTION --no-default-config)
foreach(_language IN ITEMS C OBJC)
  set(CMAKE_${_language}_COMPILER "${_scfa_clang}" ${SCFA_MACOS_COMPILER_OPTION})
  set(CMAKE_${_language}XX_COMPILER "${_scfa_clangxx}" ${SCFA_MACOS_COMPILER_OPTION})
endforeach()
set(SCFA_MACOS_CLANGXX "${_scfa_clangxx}")

foreach(_kind EXE SHARED MODULE)
  set(CMAKE_${_kind}_LINKER_FLAGS_INIT "-pthread")
endforeach()
