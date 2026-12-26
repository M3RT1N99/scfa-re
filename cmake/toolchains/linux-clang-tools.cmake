# Where the LLVM for Linux is: for the toolchain (linux-clang-x64.cmake) and for `scfa check`, which says before a build
# what this computer lacks. The oldest clang and C library that a build takes are the rows LINUX llvm and glibc of
# cmake/settings/tools.cmake.
#
# One toolchain for every Linux build (the server, the parity and sanitizer runs, the downloadable client), installed by
# tools/linux/toolchain.sh, also in tools/linux/Dockerfile:
#
#   LLVM      clang, lld, libc++, libc++abi and libunwind from https://apt.llvm.org/. libc++ and libc++abi are linked
#             statically, so a program runs where neither is installed. llvm-ar and llvm-ranlib are for ThinLTO, the
#             profile runtime for `scfa profile`, the sanitizer runtime for the linux-clang-x64-asan preset
#   the rest  CMake and Ninja of their own releases, as Ubuntu's are older; Python 3, binutils and make (FFmpeg's
#             build) are Ubuntu's

include("${CMAKE_CURRENT_LIST_DIR}/../ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/../ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaTools.cmake")

set(SCFA_LINUX_INSTALLS "bash tools/linux/toolchain.sh --client")

# Sets <out> to the version of the clang in the LLVM folder <root>.
function(scfa_linux_clang out root)
  execute_process(COMMAND "${root}/bin/clang++" --version OUTPUT_VARIABLE banner ERROR_QUIET RESULT_VARIABLE none)
  scfa_clang_version(version "${banner}")
  set(${out} "${version}" PARENT_SCOPE)
endfunction()

# Sets <out> to the LLVM that the released game is built with, else to the newest one of this computer. One that is too old
# is taken only when all are, and without any it is the place where the first would be.
function(scfa_find_linux_llvm out)
  scfa_tool_of(release LINUX llvm RELEASE)
  string(REGEX MATCH "^[0-9]+" major "${release}")
  scfa_glob_pattern(folders "/usr/lib/llvm-*")
  file(GLOB others "/usr/lib/llvm-*")
  list(SORT others COMPARE NATURAL ORDER DESCENDING)
  set(there "")
  if(EXISTS "$ENV{LLVM_ROOT}/bin/clang++") # what a command of scfa fetched, or your own
    list(APPEND there "$ENV{LLVM_ROOT}")
  endif()
  foreach(folder IN ITEMS "/usr/lib/llvm-${major}" LISTS others)
    if(EXISTS "${folder}/bin/clang++")
      list(APPEND there "${folder}")
    endif()
  endforeach()
  scfa_first_new_enough(root LINUX llvm scfa_linux_clang ${there})
  if(root STREQUAL "")
    set(root "/usr/lib/llvm-${major}")
  endif()
  set(${out} "${root}" PARENT_SCOPE)
endfunction()

# Sets <clang> to the version of the clang in the LLVM folder <root>, and <glibc> to that of the C library.
function(scfa_linux_versions root clang glibc)
  scfa_linux_clang(version "${root}")
  set(${clang} "${version}" PARENT_SCOPE)
  execute_process(COMMAND getconf GNU_LIBC_VERSION OUTPUT_VARIABLE banner ERROR_QUIET RESULT_VARIABLE none)
  string(REGEX MATCH "[0-9.]+" banner "${banner}")
  set(${glibc} "${banner}" PARENT_SCOPE)
endfunction()
