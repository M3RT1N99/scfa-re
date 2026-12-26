# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#
# Runs `scfa clean` on a small shared cache of its own with one entry of each part, as a person, a script and an agent
# do: nobody empties what all checkouts share without repeating the size that the list showed.
#   cmake -DWORK=<an empty folder or one of an earlier run> -P tests/launch/clean-cache.cmake
# docs/development/COMMANDS.md, "Free space".

# Engine addition: https://github.com/Draiget/scfa-re/issues/1075
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
if("${WORK}" STREQUAL "" OR (EXISTS "${WORK}" AND NOT EXISTS "${WORK}/made-by-clean-cache.cmake"))
  message(FATAL_ERROR "-DWORK needs an empty place: \"${WORK}\"")
endif()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
file(REMOVE_RECURSE "${WORK}")
file(WRITE "${WORK}/made-by-clean-cache.cmake" "")
set(ENV{SCFA_CACHE_DIR} "${WORK}/cache")
set(ENV{CCACHE_DIR} "${WORK}/ccache") # never the compiled code of whoever runs this
unset(ENV{SCFA_DOUBLE_CLICK})
set(ENV{SCFA_INSIDE} ON) # no advice behind the output
include("${ROOT}/cmake/ScfaCache.cmake")

set(digest 0123456789abcdef0123456789abcdef)
set(downloads "downloads/${digest}")
set(linker "built/thinlto-${digest}")
set(libraries "built/SDL3-${digest}")
set(points "built/replay-point-${digest}-120")
set(profiles "built/${digest}-profile-test")
set(parts downloads linker libraries points profiles)
set(failed OFF)
set(refused 2)
if(CMAKE_VERSION VERSION_LESS 3.29)
  set(refused 1) # scfa_exit of cmake/launch/steps.cmake
endif()

# Fills the cache: each part has one entry of 3 MB, written once for all of them.
function(fill)
  file(REMOVE_RECURSE "${WORK}/cache")
  if(NOT EXISTS "${WORK}/entry/file")
    string(REPEAT "x" 3000000 text)
    file(WRITE "${WORK}/entry/file" "${text}")
  endif()
  foreach(part IN LISTS parts)
    scfa_cache_lock("${${part}}")
    scfa_cache_store("${${part}}" "${WORK}/entry" file)
    scfa_cache_unlock("${${part}}")
  endforeach()
endfunction()

# Runs `scfa <words>...` and checks its status, a part of its text and which parts are left in the cache.
function(expect what status text left)
  # By -D too: a build of this checkout may name another cache, which counts for the command before the environment.
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DSCFA_CACHE_DIR=${WORK}/cache" -P "${ROOT}/cmake/launch/scfa.cmake" --
      ${ARGN} WORKING_DIRECTORY "${ROOT}"
    RESULT_VARIABLE got OUTPUT_VARIABLE out ERROR_VARIABLE out INPUT_FILE "${WORK}/made-by-clean-cache.cmake")
  set(there "")
  foreach(part IN LISTS parts)
    if(EXISTS "${WORK}/cache/${${part}}")
      list(APPEND there ${part})
    endif()
  endforeach()
  if(got STREQUAL status AND out MATCHES "${text}" AND there STREQUAL left)
    message("ok: ${what}")
  else()
    message("FAILED: ${what}\n  status ${got}, not ${status}; left: ${there}, not: ${left}\n${out}")
    set(failed ON PARENT_SCOPE)
  endif()
endfunction()

fill()
# How much a file takes on the disk is the file system's to say, so the sizes come from the line that the command names.
function(size_of out)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DSCFA_CACHE_DIR=${WORK}/cache" -P "${ROOT}/cmake/launch/scfa.cmake" --
      clean cache ${ARGN} WORKING_DIRECTORY "${ROOT}" OUTPUT_VARIABLE text ERROR_VARIABLE text
    INPUT_FILE "${WORK}/made-by-clean-cache.cmake")
  set(size "none shown")
  if(text MATCHES "--delete ([0-9.]+[KMGT]?B)")
    set(size "${CMAKE_MATCH_1}")
  endif()
  set(${out} "${size}" PARENT_SCOPE)
endfunction()

expect("it only shows, and names the line that deletes" ${refused} "clean cache --delete [0-9.]+[MG]B" "${parts}"
  clean cache)
expect("a dry run names no such line" 0 "frees up to [^\n]+\n[^\n]+ again what is gone\\.\n$" "${parts}"
  --dry-run clean cache)
expect("another size deletes nothing and says the new one" ${refused} "It is [0-9.]+[MG]B now, not 99GB" "${parts}"
  clean cache --delete 99GB)
set(ENV{SCFA_DOUBLE_CLICK} ON)
expect("a wrong size counts behind a double click too" ${refused} "not 99GB" "${parts}" clean cache --delete 99GB)
unset(ENV{SCFA_DOUBLE_CLICK})
expect("--delete alone is no size" ${refused} "--delete needs" "${parts}" clean cache --delete)
expect("an empty size is none" ${refused} "--delete needs" "${parts}" clean cache "--delete=")
expect("a wrong part names the right ones" ${refused} "objects, linker, libraries" "${parts}" clean cache all)
size_of(size linker)
expect("one part leaves the others" 0 "Deletes:" "downloads;libraries;points;profiles"
  clean cache linker --delete ${size})
size_of(size)
expect("the rest goes, but for the profile" 0 "Deletes:" "profiles" clean cache --delete ${size})
expect("the profile only by its name" ${refused} "comes back only when .*clean cache profiles --delete" "profiles"
  clean cache profiles)
size_of(size profiles)
expect("and then it goes" 0 "Deletes:" "" clean cache profiles --delete ${size})
expect("an empty cache is no fault" 0 "nothing to delete" "" clean cache)

if(failed)
  message(FATAL_ERROR "What all checkouts share can go by accident, or cannot go on purpose.")
endif()
