# For VersionRules.cpp: prints the files that differ from upstream's master where the change left it, new ones included,
# one to a line behind `changed `. Prints `all` in place of them when git cannot tell, or when this is master itself.
#
#   cmake -DSCFA_ROOT=<checkout> -P tests/launch/changed.cmake

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${SCFA_ROOT}/cmake/launch/steps.cmake")
include("${SCFA_ROOT}/cmake/launch/change.cmake")

scfa_change_is_known(known)
if(NOT known)
  message("all")
  return()
endif()
scfa_changed_files(files)
if(files STREQUAL "")
  message("all")
endif()
foreach(file IN LISTS files)
  scfa_unpack(file "${file}")
  if(EXISTS "${SCFA_ROOT}/${file}") # one that is gone has nothing to look at
    message("changed ${file}")
  endif()
endforeach()
