# Which folders become the shared cache on Linux and macOS, by who may write into them: with real folders and the real
# `find`. Made up are only the name of the user's group and that no folder below WORK is the system's, which each one is
# when root runs this, as in the containers of the workflows. ProgramTests.cpp runs it with umask 002, as many systems have it:
#
#   cmake -DWORK=<a folder of its own> -P cache-rights.cmake
#
# It writes a few empty folders and files, into WORK.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaCache.cmake")

# CMake keeps its own command as _execute_process. A macro, so that the variables of the call are the caller's.
macro(execute_process)
  if("${ARGV1} ${ARGV2}" STREQUAL "id -gn")
    set(${ARGV4} "${GROUP}")
  elseif("${ARGV}" MATCHES ";-prune;-user;0;OUTPUT_VARIABLE;([a-z]+);")
    set(${CMAKE_MATCH_1} "${SYSTEM}\n")
  else()
    _execute_process(${ARGV})
  endif()
endmacro()
_execute_process(COMMAND id -un OUTPUT_VARIABLE ME OUTPUT_STRIP_TRAILING_WHITESPACE)

# Says what becomes of <WORK>/above/cache when it has the rights <cache>, its folder built/ has <built> and the folder
# above it has <above>. "none" is a folder that is not there.
function(try what cache built above)
  file(REMOVE_RECURSE "${WORK}")
  file(MAKE_DIRECTORY "${WORK}/above")
  if(NOT cache STREQUAL "none")
    file(MAKE_DIRECTORY "${WORK}/above/cache/built" "${WORK}/above/cache/locks" "${WORK}/above/cache/used-by")
    _execute_process(COMMAND chmod 755 "${WORK}/above/cache/locks" "${WORK}/above/cache/used-by")
    _execute_process(COMMAND chmod ${cache} "${WORK}/above/cache")
    _execute_process(COMMAND chmod ${built} "${WORK}/above/cache/built")
  endif()
  _execute_process(COMMAND chmod 755 "${WORK}")
  _execute_process(COMMAND chmod ${above} "${WORK}/above")
  scfa_cache_state(state "${WORK}/above/cache")
  message("${what}: ${state}")
  if(state STREQUAL "taken")
    string(REPLACE "${WORK}" "<work>" why "${state_why}")
    message("  ${why}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${WORK}")
file(REAL_PATH "${WORK}" WORK)
get_filename_component(SYSTEM "${WORK}" DIRECTORY)
set(GROUP "staff")
try("closed" 755 755 755)
try("open to staff" 775 755 755)
try("built/ open to staff" 755 775 755)
try("in a folder that is open to staff" 755 755 775)
try("not there yet, in a folder that is open to staff" none none 775)
try("open to all" 777 755 755)
set(GROUP "${ME}")
try("open to the user's own group" 775 775 775)
try("in a folder that is open to all" 755 755 777)

# A new cache and an entry of it are closed, whatever the system gives to new folders.
set(GROUP "staff")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/files/inner")
file(WRITE "${WORK}/files/inner/one" "1")
_execute_process(COMMAND chmod 755 "${WORK}")
set(SCFA_CACHE_DIR "${WORK}/cache")
scfa_cache_lock(built/one-1)
scfa_cache_store(built/one-1 "${WORK}/files" inner)
scfa_cache_unlock(built/one-1)
_execute_process(COMMAND find "${WORK}/files" -perm -0020 -name one OUTPUT_VARIABLE open)
if(NOT open)
  message("this ran without umask 002")
endif()
_execute_process(COMMAND find "${WORK}/cache" -name one OUTPUT_VARIABLE stored)
_execute_process(COMMAND find "${WORK}/cache" "${WORK}/cache/locks" "${WORK}/cache/used-by" -prune -perm -0020
  OUTPUT_VARIABLE folders)
_execute_process(COMMAND find "${WORK}/cache/built" "${WORK}/cache/CACHEDIR.TAG" -perm -0020 OUTPUT_VARIABLE open)
string(REPLACE "${WORK}" "<work>" text "${stored}open: ${folders}${open}")
message("${text}")
file(REMOVE_RECURSE "${WORK}")
