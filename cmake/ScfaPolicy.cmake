# Added in our engine implementation (https://github.com/Draiget/scfa-re/issues/1090): CMake behaves in each file of the
# project as the release in the row "ALL cmake" of cmake/settings/tools.cmake does. A file that `cmake -P` can start, and
# one with functions, begins with
#
#   include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
#
# An older CMake goes on here, as the first commands of scfa run in one to fetch the right one
# (cmake/ScfaBringTools.cmake). The build itself stops in the first CMakeLists.txt.

get_property(_scfa_release GLOBAL PROPERTY SCFA_CMAKE_RELEASE)
if(NOT _scfa_release)
  file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/settings/tools.cmake" _scfa_release REGEX "^scfa_tool\\(ALL cmake RELEASE ")
  string(REGEX MATCH "[0-9.]+$" _scfa_release "${_scfa_release}")
  set_property(GLOBAL PROPERTY SCFA_CMAKE_RELEASE "${_scfa_release}")
endif()
# The first number is the oldest CMake that has what cmake/ScfaBringTools.cmake calls.
cmake_policy(VERSION 3.22...${_scfa_release})

# No source here or in a dependency has a C++20 module. A dependency that is written for CMake 3.28 or later, as SDL3 is,
# would have its C++ files read for modules before each is compiled: that takes time, and puts options into a file that the
# check of the settings (cmake/ScfaCheckSettings.cmake) does not let pass. With C++23, CMake also adds the C++ library's own
# module, whose source is not in every Linux package of LLVM: then the configure fails. It stands here because a folder with
# a project of its own, such as tools/plan, reads no other file of the build.
# https://cmake.org/cmake/help/latest/variable/CMAKE_CXX_SCAN_FOR_MODULES.html
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
