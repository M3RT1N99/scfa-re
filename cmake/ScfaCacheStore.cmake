# Makes an entry of the shared cache, for scfa_cache_store:
# https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaCache.cmake
#
#   cmake -DFOLDER=<folder> -DNAMES=<names in it> -DMADE=<where to make it> -DENTRY=<its place> -P ScfaCacheStore.cmake

# Engine addition: https://github.com/Draiget/scfa-re/issues/641
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/ScfaDelete.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
foreach(name IN LISTS NAMES)
  get_filename_component(parent "${MADE}/files/${name}" DIRECTORY)
  file(COPY "${FOLDER}/${name}" DESTINATION "${parent}")
endforeach()

# What the copies have to be, not what they are. The digest of these lines in the last one tells whether all are there.
scfa_glob_pattern(pattern "${MADE}/files")
file(GLOB_RECURSE names RELATIVE "${MADE}/files" "${pattern}/*")
set(sums "")
foreach(name IN LISTS names)
  file(SHA256 "${FOLDER}/${name}" sum)
  string(APPEND sums "${sum}  ${name}\n")
endforeach()
string(SHA256 sum "${sums}")
string(APPEND sums "${sum}\n")
file(WRITE "${MADE}/SHA256SUMS" "${sums}")
file(READ "${MADE}/SHA256SUMS" have)
if(NOT have STREQUAL sums) # file(WRITE) does not say so
  message(FATAL_ERROR "the disk is full")
endif()

if(NOT CMAKE_HOST_WIN32) # what a system gives to new folders can let a group write
  execute_process(COMMAND chmod -R go-w "${MADE}" OUTPUT_QUIET ERROR_QUIET)
endif()
get_filename_component(dir "${ENTRY}/../.." ABSOLUTE) # of the cache
scfa_delete(kept "${dir}" "${ENTRY}")
if(NOT kept)
  scfa_move(kept "${MADE}" "${ENTRY}")
endif()
if(kept)
  message(FATAL_ERROR "${kept}")
endif()
