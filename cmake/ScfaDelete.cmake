# The one place that deletes and replaces files for scfa-re and for the caches. A path goes only when both hold:
#
# - It is where its path says: no folder between <folder> and it is a link, unless what is behind the link names this
#   checkout as the one that made it there. <folder> itself, as the checkout or the cache, is where a person set it.
#   When the path itself is a link, the link goes, and what it leads to stays.
# - It is provably of these commands, by one of these:
#   - it or a folder around it, up to <folder>, has a mark that names this very folder, so that a copy has none:
#     SCFA_MARK, which scfa_mark writes, or the CMakeCache.txt of a build of this checkout;
#   - <folder> is a shared cache, which its tag tells;
#   - this process made it and said so with scfa_made;
#   - it is a file whose head says that `scfa` made it;
#   - it is empty, so that nothing is lost.
#
# Everything else stays, and the caller gets the sentence that says so.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaCommandName.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaWriteFile.cmake")

# GUARDED(data): each deletion and each replacement of the commands and the caches goes through here.
#   Why: a name proves nothing. `update mods` deleted every folder scfa-re-update-* of a vault, somebody's backup too,
#     and `clean` deleted in another folder when tmp was a link to it.
#   Evidence: https://github.com/Draiget/scfa-re/issues/610
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/CleanRules.cpp finds a deletion elsewhere.
#     ProgramTests.cpp beside it asks for files that have to stay, and on-windows.cmake deletes real ones.
#   To change it: add a proof here, never an exception at a caller.

# The file that marks a folder in which all is made by these commands.
set(SCFA_MARK ".scfa-re-made")
# How the CACHEDIR.TAG of a shared cache begins, as a regular expression. cmake/ScfaCache.cmake writes it. The address
# alone proves nothing: the cache of another program may name this project too. The name of the command stands behind
# it, so a cache from before a new name stays known.
set(SCFA_CACHE_MARK
  "^Signature: 8a477f597d28d172789f06886806bc55\n# What the checkouts of https://github\\.com/Draiget/scfa-re share\\.")

# Whether <path> is a link, for ProgramTests.cpp too.
function(scfa_is_link out path)
  set(${out} OFF PARENT_SCOPE)
  if(IS_SYMLINK "${path}")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to <path> as this system calls it: a build that WSL made in a checkout of Windows has /mnt/c for C:.
function(scfa_path_here out path)
  if(CMAKE_HOST_WIN32 AND "${path}" MATCHES "^/mnt/([a-z])(/.*)?$")
    set(path "${CMAKE_MATCH_1}:${CMAKE_MATCH_2}")
  endif()
  set(${out} "${path}" PARENT_SCOPE)
endfunction()

# Sets <out> to the path of <folder> without links, as two names of one folder have to be the same: also those that
# Windows and the Linux in WSL give to it. Only for a comparison.
function(_scfa_real_path out folder)
  scfa_path_here(folder "${folder}")
  file(REAL_PATH "${folder}" real)
  set(windows "${CMAKE_HOST_WIN32}")
  if(real MATCHES "^/mnt/([a-z])(/.*)$" AND EXISTS /proc/sys/kernel/osrelease)
    set(name "${CMAKE_MATCH_1}:${CMAKE_MATCH_2}")
    file(READ /proc/sys/kernel/osrelease kernel)
    if(kernel MATCHES "[Mm]icrosoft")
      set(windows ON)
      set(real "${name}")
    endif()
  endif()
  if(windows) # which takes "C:" and "c:" for one
    string(TOLOWER "${real}" real)
  endif()
  set(${out} "${real}" PARENT_SCOPE)
endfunction()

# Marks <folder>. Sets <failed> like scfa_write_file.
function(scfa_mark failed folder)
  if(NOT EXISTS "${folder}")
    file(MAKE_DIRECTORY "${folder}")
  endif()
  _scfa_real_path(real "${folder}")
  set(root "")
  if(SCFA_ROOT)
    _scfa_real_path(root "${SCFA_ROOT}")
  endif()
  scfa_write_file(result "${folder}/${SCFA_MARK}"
    "Made by `scfa`, which deletes this folder with all that is in it. Keep your own files elsewhere.
Folder: ${real}\nCheckout: ${root}\n")
  set(${failed} "${result}" PARENT_SCOPE)
endfunction()

# Notes that this process made <path>, or has another proof that it is of these commands.
function(scfa_made path)
  set_property(GLOBAL PROPERTY "SCFA_MADE_${path}" ON)
endfunction()

# Whether <path> is there. ProgramTests.cpp has files of its own.
function(scfa_is_there out path)
  set(${out} OFF PARENT_SCOPE)
  if(EXISTS "${path}" OR IS_SYMLINK "${path}")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to "" when <folder> has no mark, to here when its mark names this very folder, and else to elsewhere.
function(scfa_marked out folder)
  set(${out} "" PARENT_SCOPE)
  if(EXISTS "${folder}/${SCFA_MARK}")
    scfa_read_file(text "${folder}/${SCFA_MARK}")
    _scfa_real_path(real "${folder}")
    string(FIND "${text}" "\nFolder: ${real}\n" at)
    set(${out} here PARENT_SCOPE)
    if(at EQUAL -1)
      set(${out} elsewhere PARENT_SCOPE)
    endif()
  endif()
endfunction()

# Sets <out> to ON when this checkout made <folder>, in this very place: a folder with a mark, or a build.
function(_scfa_is_of_checkout out folder)
  set(${out} OFF PARENT_SCOPE)
  if(NOT SCFA_ROOT)
    return()
  endif()
  scfa_marked(marked "${folder}")
  if(marked STREQUAL "here")
    scfa_read_file(text "${folder}/${SCFA_MARK}")
    _scfa_real_path(root "${SCFA_ROOT}")
    string(FIND "${text}" "\nCheckout: ${root}\n" at)
    if(NOT at EQUAL -1)
      set(${out} ON PARENT_SCOPE)
      return()
    endif()
  endif()
  if(NOT EXISTS "${folder}/CMakeCache.txt")
    return()
  endif()
  file(STRINGS "${folder}/CMakeCache.txt" lines REGEX "^CMAKE_(HOME_DIRECTORY|CACHEFILE_DIR):")
  foreach(name IN ITEMS HOME_DIRECTORY CACHEFILE_DIR)
    set(${name} "")
    if(";${lines};" MATCHES ";CMAKE_${name}:[A-Z]+=([^;]+);")
      scfa_path_here(place "${CMAKE_MATCH_1}")
      if(IS_DIRECTORY "${place}")
        _scfa_real_path(${name} "${place}")
      endif()
    endif()
  endforeach()
  _scfa_real_path(root "${SCFA_ROOT}")
  _scfa_real_path(build "${folder}")
  # A build in the sources would make all of them ours.
  if(HOME_DIRECTORY STREQUAL root AND CACHEFILE_DIR STREQUAL build AND NOT build STREQUAL root)
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to <path> without what would keep two spellings of it from being the same.
function(_scfa_plain_path out path)
  cmake_path(SET path NORMALIZE "${path}")
  string(REGEX REPLACE "([^:/])/$" "\\1" path "${path}")
  set(${out} "${path}" PARENT_SCOPE)
endfunction()

# Sets <why> to why <path> is not below <folder>: "it ..."; to "" when it is.
function(_scfa_why_elsewhere why folder path)
  set(${why} "" PARENT_SCOPE)
  _scfa_plain_path(path "${path}")
  _scfa_plain_path(folder "${folder}")
  cmake_path(GET path PARENT_PATH place)
  cmake_path(IS_PREFIX folder "${place}" inside)
  if(NOT inside OR NOT IS_ABSOLUTE "${folder}")
    set(${why} "it is not in ${folder}" PARENT_SCOPE)
    return()
  endif()
  _scfa_is_of_checkout(ours "${path}")
  while(NOT ours AND NOT place STREQUAL folder)
    _scfa_is_of_checkout(ours "${place}")
    if(ours)
      break()
    elseif(IS_SYMLINK "${place}") # also a junction, which file(REAL_PATH) takes for a folder
      set(${why} "it is behind the link ${place}" PARENT_SCOPE)
      return()
    endif()
    cmake_path(GET place PARENT_PATH place)
  endwhile()
endfunction()

# Sets <why> to why <path>, which is below <folder>, has to stay: "it ..."; to "" when it may go or is not there.
function(scfa_why_it_stays why folder path)
  set(${why} "" PARENT_SCOPE)
  scfa_is_there(there "${path}")
  if(NOT there)
    return()
  endif()
  _scfa_plain_path(path "${path}")
  _scfa_plain_path(folder "${folder}")
  _scfa_why_elsewhere(elsewhere "${folder}" "${path}")
  if(elsewhere)
    set(${why} "${elsewhere}" PARENT_SCOPE)
    return()
  endif()

  set(reason "nothing in it says that `scfa` made it")
  set(around "${path}")
  while(TRUE)
    get_property(ours GLOBAL PROPERTY "SCFA_MADE_${around}")
    if(NOT ours)
      _scfa_is_of_checkout(ours "${around}")
    endif()
    if(NOT ours)
      scfa_marked(marked "${around}")
      if(marked STREQUAL "here")
        set(ours ON)
      elseif(marked)
        set(reason "its mark is of another folder: it is a copy, or was moved")
      elseif(EXISTS "${path}/CMakeCache.txt")
        set(reason "its CMakeCache.txt is of another folder or checkout: it is a copy, or was moved")
      endif()
    endif()
    if(ours)
      return()
    elseif(around STREQUAL folder)
      break()
    endif()
    cmake_path(GET around PARENT_PATH around)
  endwhile()
  if(EXISTS "${folder}/CACHEDIR.TAG")
    scfa_read_file(tag "${folder}/CACHEDIR.TAG")
    if(tag MATCHES "${SCFA_CACHE_MARK}")
      return()
    endif()
  endif()

  if(IS_DIRECTORY "${path}")
    scfa_glob_pattern(pattern "${path}")
    file(GLOB files LIST_DIRECTORIES ON "${pattern}/*")
    if("${files}" STREQUAL "" AND NOT IS_SYMLINK "${path}")
      return()
    endif()
  elseif(EXISTS "${path}")
    file(READ "${path}" head LIMIT 400)
    file(SIZE "${path}" size)
    if(head MATCHES "(Made|Recorded) by `${SCFA_COMMAND_EACH_NAME}[` ]" OR (size EQUAL 0 AND NOT IS_SYMLINK "${path}"))
      return()
    endif()
  endif()
  set(${why} "${reason}" PARENT_SCOPE)
endfunction()

# Deletes the files and folders <paths>... below <folder>. Sets <kept> to a line for each that stays, "<path> stays: it
# ...", and to "" when all are gone.
function(scfa_delete kept folder)
  set(lines "")
  set(index 2)
  while(index LESS ARGC) # not a list, which a `;` or a lone bracket in a path would cut
    set(path "${ARGV${index}}")
    math(EXPR index "${index} + 1")
    scfa_is_there(there "${path}")
    if(NOT there)
      continue()
    endif()
    scfa_why_it_stays(why "${folder}" "${path}")
    if(NOT why)
      if(IS_DIRECTORY "${path}" AND NOT IS_SYMLINK "${path}")
        # The mark goes last: when this process is ended in the middle, the next one still knows whose the rest is.
        scfa_glob_pattern(pattern "${path}")
        file(GLOB files LIST_DIRECTORIES ON "${pattern}/*")
        list(FILTER files EXCLUDE REGEX "/(\\${SCFA_MARK}|CACHEDIR\\.TAG|CMakeCache\\.txt)$")
        foreach(file IN LISTS files)
          string(FIND "${file}" "${path}/" at)
          if(at EQUAL 0) # else it is a piece of a name with `;` in it, which goes with the folder
            file(REMOVE_RECURSE "${file}")
          endif()
        endforeach()
      endif()
      file(REMOVE_RECURSE "${path}")
      scfa_is_there(there "${path}")
      if(there) # Windows deletes no file that a program has open, and CMake does not say so
        set(why "it could not be deleted. Another program may have it open")
      endif()
    endif()
    if(why)
      string(APPEND lines "\n${path} stays: ${why}")
    endif()
  endwhile()
  string(STRIP "${lines}" lines)
  set(${kept} "${lines}" PARENT_SCOPE)
endfunction()

# Gives <from> the name <to>, which nothing has yet. Sets <failed> to 0, or to why both stay. Not with NO_REPLACE of
# file(RENAME), which refuses every folder on macOS: it makes a second name first, and a folder cannot have two.
function(scfa_move failed from to)
  scfa_is_there(there "${to}")
  set(result "${to} is there already")
  if(NOT there)
    file(RENAME "${from}" "${to}" RESULT result)
  endif()
  set(${failed} "${result}" PARENT_SCOPE)
endfunction()

# Gives <from> the name <to>, which is below <folder>. A file there is replaced when it may go; with one more argument,
# the SHA-256 of the file from which <from> was made, or "" for none, only while that one is there. Sets <failed> to 0,
# or to why both stay.
function(scfa_replace failed folder from to)
  scfa_is_there(there "${to}")
  if(ARGC GREATER 4)
    _scfa_why_elsewhere(why "${folder}" "${to}")
    set(now "")
    if(there)
      file(SHA256 "${to}" now)
    endif()
    if(NOT now STREQUAL ARGV4)
      set(why "somebody changed it meanwhile")
    endif()
  else()
    scfa_why_it_stays(why "${folder}" "${to}")
  endif()
  if(why)
    set(${failed} "${to} stays: ${why}" PARENT_SCOPE)
    return()
  endif()
  file(RENAME "${from}" "${to}" RESULT result)
  set(${failed} "${result}" PARENT_SCOPE)
endfunction()

# Makes the name <path> below <folder> free for a new file. What may not go gets another name beside it, and one line
# says so and `clean` shows it. Nothing changes behind a link. Sets <failed> to 0 or to why the name is still taken.
function(scfa_make_room failed folder path)
  set(${failed} 0 PARENT_SCOPE)
  scfa_why_it_stays(why "${folder}" "${path}")
  if(NOT why)
    scfa_delete(kept "${folder}" "${path}")
    if(kept)
      set(${failed} "${kept}" PARENT_SCOPE)
    endif()
    return()
  endif()
  _scfa_why_elsewhere(elsewhere "${folder}" "${path}")
  if(elsewhere)
    set(${failed} "${path} stays: ${elsewhere}" PARENT_SCOPE)
    return()
  endif()
  string(RANDOM LENGTH 8 random)
  scfa_move(result "${path}" "${path}.kept-${random}")
  set(${failed} "${result}" PARENT_SCOPE)
  if(NOT result)
    message(NOTICE "${path} is now ${path}.kept-${random}: ${why}")
  endif()
endfunction()
