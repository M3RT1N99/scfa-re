# Linux with clang, libc++ and lld: what the toolchain files of its processors share (linux-clang-x64.cmake and
# linux-clang-arm64.cmake, which say in SCFA_LINUX_PROCESSOR which one they are for). The top-level CMakeLists.txt sees
# SCFA_LINUX and builds the POSIX project (cmake/ScfaPosix.cmake) instead of the Windows one.
#
#   SCFA_LINUX_LLVM_ROOT               LLVM install with clang, clang++ and
#                                     ld.lld. Default: linux-clang-tools.cmake
#                                     says which.
#
# Code generation (what the simulation's results depend on) is in
# cmake/settings/exact.cmake, shared with the Windows toolchains. Here: the tools,
# the C++ library (libc++, linked statically: plan D9) and the linker.

include("${CMAKE_CURRENT_LIST_DIR}/scfa-legacy-names.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/linux-clang-tools.cmake")

# A build is for the processor of this computer: nothing here compiles for another one.
cmake_host_system_information(RESULT _scfa_host_processor QUERY OS_PLATFORM)
string(REGEX REPLACE "^(x86_64|amd64)$" "x64" _scfa_host_processor "${_scfa_host_processor}")
string(REGEX REPLACE "^aarch64$" "arm64" _scfa_host_processor "${_scfa_host_processor}")
if(NOT _scfa_host_processor STREQUAL SCFA_LINUX_PROCESSOR)
  message(FATAL_ERROR "This preset builds for ${SCFA_LINUX_PROCESSOR}, and this computer is ${_scfa_host_processor}. Take the "
                      "preset with ${_scfa_host_processor} in its name.")
endif()

set(SCFA_LINUX ON)

# try_compile projects re-read this file; pass the settings on.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES SCFA_LINUX_LLVM_ROOT)

if(NOT SCFA_LINUX_LLVM_ROOT)
  scfa_find_linux_llvm(SCFA_LINUX_LLVM_ROOT)
endif()
set(SCFA_LINUX_LLVM_ROOT "${SCFA_LINUX_LLVM_ROOT}" CACHE PATH "LLVM install root (clang, clang++, ld.lld)")

if(NOT EXISTS "${SCFA_LINUX_LLVM_ROOT}/bin/clang++")
  message(FATAL_ERROR "clang++ not found under SCFA_LINUX_LLVM_ROOT=${SCFA_LINUX_LLVM_ROOT}. On Ubuntu 22.04 this "
                      "installs it:\n  ${SCFA_LINUX_INSTALLS}")
endif()

scfa_linux_versions("${SCFA_LINUX_LLVM_ROOT}" _scfa_clang_version _scfa_glibc_version)
scfa_at_least(LINUX llvm "${_scfa_clang_version}" "clang" "${SCFA_LINUX_INSTALLS}")
scfa_at_least(LINUX glibc "${_scfa_glibc_version}" "a system with glibc" "a newer system, or a container of one")

# --- Tools ----------------------------------------------------------------------------------
set(CMAKE_C_COMPILER   "${SCFA_LINUX_LLVM_ROOT}/bin/clang")
set(CMAKE_CXX_COMPILER "${SCFA_LINUX_LLVM_ROOT}/bin/clang++")
# ar, ranlib and nm: the system's binutils (the LLVM packages have no
# llvm-ar).

# libc++, linked statically (-static-libstdc++ links libc++.a and libc++abi.a
# with -stdlib=libc++); glibc, libm and libgcc_s stay shared. lld links.
set(CMAKE_CXX_FLAGS_INIT "-stdlib=libc++")
# Some distributions' clang drivers do not add libc++abi for static libc++.
# Name both archives explicitly so those builds resolve the C++ ABI as well.
set(CMAKE_CXX_STANDARD_LIBRARIES_INIT "-Wl,--start-group -l:libc++.a -l:libc++abi.a -Wl,--end-group")
foreach(_kind EXE SHARED MODULE)
  set(CMAKE_${_kind}_LINKER_FLAGS_INIT "-fuse-ld=lld -stdlib=libc++ -static-libstdc++ -pthread")
endforeach()
