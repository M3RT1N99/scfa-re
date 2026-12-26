# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/1038
#
# Finds out in each build whether a library that the build made is still whole. Ninja knows only the few files of it that
# the build names, so without this a header that is gone stays away in every later build. scfa_lost_files
# (cmake/ScfaBuildOnce.cmake) starts it. It takes a few hundredths of a second, as it reads no file of the library.
#
#   cmake -DFOLDER=<folder> -DPARTS=<folder in it>[,<folder in it>...] -DLIST=ON -P cmake/ScfaLostFiles.cmake
#     after the library was made: writes files.txt into FOLDER, the size and the name of each file in PARTS
#   cmake -DFOLDER=<folder> -P cmake/ScfaLostFiles.cmake
#     in each build: when a file of files.txt is gone or has another size, writes its name to lost.txt, on which the step
#     that makes the library depends, and empties key.txt, by which that step knows that it has nothing to do. A file
#     that came in addition, as the Finder leaves some, is none of the library's.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")

# Sets <out> to the size of <path>, and to "gone" when it is not there. A link that leads to no file has no size.
function(size_of out path)
  set(size gone)
  if(EXISTS "${path}" AND NOT IS_DIRECTORY "${path}")
    file(SIZE "${path}" size)
  elseif(IS_SYMLINK "${path}")
    set(size link)
  endif()
  set(${out} "${size}" PARENT_SCOPE)
endfunction()

if(LIST)
  string(REPLACE "," ";" PARTS "${PARTS}")
  set(lines "")
  foreach(part IN LISTS PARTS)
    scfa_glob_pattern(pattern "${FOLDER}/${part}")
    file(GLOB_RECURSE names RELATIVE "${FOLDER}" "${pattern}/*")
    list(FILTER names EXCLUDE REGEX "(^|/)\\.DS_Store$") # the Finder's, which it deletes too
    foreach(name IN LISTS names)
      size_of(size "${FOLDER}/${name}")
      string(APPEND lines "${size} ${name}\n")
    endforeach()
  endforeach()
  file(WRITE "${FOLDER}/files.txt" "${lines}")
  return()
endif()

set(lost "")
if(EXISTS "${FOLDER}/files.txt")
  file(STRINGS "${FOLDER}/files.txt" lines ENCODING UTF-8)
  foreach(line IN LISTS lines)
    string(REGEX MATCH "^([^ ]+) (.+)$" line "${line}")
    set(name "${CMAKE_MATCH_2}")
    set(before "${CMAKE_MATCH_1}")
    size_of(size "${FOLDER}/${name}")
    if(NOT size STREQUAL before)
      string(APPEND lost "${name}\n")
    endif()
  endforeach()
endif()
if(lost)
  string(REGEX MATCH "^[^\n]+" first "${lost}")
  message(STATUS "${FOLDER}/${first} is gone or was changed, so all files beside it come again")
  if(EXISTS "${FOLDER}/key.txt")
    file(WRITE "${FOLDER}/key.txt" "")
  endif()
endif()
if(lost OR NOT EXISTS "${FOLDER}/lost.txt")
  file(WRITE "${FOLDER}/lost.txt" "${lost}")
endif()
