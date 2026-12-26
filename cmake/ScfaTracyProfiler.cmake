# Added in our engine implementation (https://github.com/Draiget/scfa-re/issues/1090): puts the Tracy profiler into
# tools/tracy, in the release that the game is built with (LIBRARY tracy of cmake/settings/tools.cmake). Another release
# there is replaced, as the profiler understands a game of its own release only.
#
#   cmake -P cmake/ScfaTracyProfiler.cmake    run_tracy.bat does it before each start; the second time it only looks

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaDownloads.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}" DIRECTORY)
if(NOT SCFA_DEPENDENCIES_DIR)
  set(SCFA_DEPENDENCIES_DIR "${root}/dependencies")
endif()
set(folder "${root}/tools/tracy")
scfa_library_of(profiler tracy-profiler)
scfa_use_download(tracy-profiler "${profiler_FILE}" "${profiler_SHA256}")

# The digest of the archive is written last, so a stopped run counts for nothing.
set(record "${folder}/.scfa-download")
set(have "")
if(EXISTS "${record}")
  file(STRINGS "${record}" have LIMIT_COUNT 1)
endif()
if(have STREQUAL profiler_SHA256 AND EXISTS "${folder}/tracy-profiler.exe")
  return()
endif()
message(STATUS "Getting the Tracy profiler ${profiler_RELEASE}")
scfa_download(archive "${profiler_FILE}" "${profiler_SHA256}" ${profiler_URLS})
if(NOT archive)
  message(FATAL_ERROR "The Tracy profiler could not be downloaded:${archive_failure}")
endif()
file(REMOVE_RECURSE "${folder}")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${folder}" TOUCH)
file(WRITE "${record}" "${profiler_SHA256}\n")
