# Runs a link command with ThinLTO's cache in <folder>, and without the cache when that fails. <system> says how
# the option is written: Windows calls lld-link itself, the others let clang call the linker, ld.lld or on macOS Apple's.
#   cmake -DSCFA_LINK_CACHE=<folder> -DSCFA_LINK_SYSTEM=<system> -P ScfaLinkCached.cmake -- <command>...
#
# The linker checks nothing that it takes from the cache, and gives up when it cannot write there: a damaged file, a full
# disk or `clean cache` at the wrong moment would end the build. Whether the cache or the source is to blame, only the
# link without it can tell, so that one prints the errors and has the last word.
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# The linker deletes what it did not need for longest, at a link and at most every 20 minutes. One link of the game
# leaves a few hundred MB, so this is room for some versions of it, and a month is longer than a break in the work.
set(policy cache_size_bytes=4g:prune_after=720h)

# A quoted variable is one argument, whatever is in it. Only the variables' names are read as code.
set(command "")
set(ours OFF)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(index RANGE ${last})
  if(ours)
    string(APPEND command " \"\${CMAKE_ARGV${index}}\"")
  elseif("${CMAKE_ARGV${index}}" STREQUAL "--")
    set(ours ON)
  endif()
endforeach()

if(SCFA_LINK_SYSTEM STREQUAL "Windows")
  set(with "/lldltocache:${SCFA_LINK_CACHE}" "/lldltocachepolicy:${policy}")
elseif(SCFA_LINK_SYSTEM STREQUAL "Darwin") # Apple's linker takes a share of the free space and no size
  set(with -Xlinker -cache_path_lto -Xlinker "${SCFA_LINK_CACHE}" -Xlinker -prune_after_lto -Xlinker 2592000
    -Xlinker -max_relative_cache_size_lto -Xlinker 5)
else() # -Xlinker and not -Wl, which would split a path at its commas
  set(with -Xlinker "--thinlto-cache-dir=${SCFA_LINK_CACHE}" -Xlinker "--thinlto-cache-policy=${policy}")
endif()
cmake_language(EVAL CODE "execute_process(
  COMMAND ${command} \${with}
  RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)")
if(status EQUAL 0)
  if(NOT text STREQUAL "")
    message("${text}")
  endif()
  return()
endif()

cmake_language(EVAL CODE "execute_process(COMMAND ${command} RESULT_VARIABLE status)")
if(NOT status EQUAL 0)
  message(FATAL_ERROR "The link failed: ${status}")
endif()
message("Linked without ${SCFA_LINK_CACHE}, which begins anew. With it the linker said:\n${text}")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
scfa_glob_pattern(pattern "${SCFA_LINK_CACHE}")
file(GLOB parts "${pattern}/llvmcache-*")
file(REMOVE ${parts})
