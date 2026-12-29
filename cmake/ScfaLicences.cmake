# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/1117
#
# The licences that go out with the game: its own, and that of each library inside it, as most of them ask for. The rows
# of cmake/settings/tools.cmake name the files (TEXT). Configure puts them into licenses/ of the build folder, from where
# each package takes them, and `scfa package` looks for each of them in what it made.

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaSources.cmake")

# Sets <out> to the licence files in a package for <system> (windows, linux-x64, linux-arm64, macos, android), each as
# "<its name there>|<the library, or nothing for the project's own>|<its place: below the checkout, or below dependencies/>".
function(scfa_licences_of out system)
  string(REGEX REPLACE "-.*$" "" every_processor "${system}") # a row of `linux` is for both
  set(files "scfa-re-LICENSE.txt||LICENSE" "scfa-re-LEGAL.md||LEGAL.md" "Lua-LICENSE.txt||src/lua/luaplus/LICENSE"
    "ported-code.txt||docs/reference/ported-code.txt")
  _scfa_load_tools()
  get_property(names GLOBAL PROPERTY SCFA_TOOL_NAMES)
  foreach(name IN LISTS names)
    if(NOT name MATCHES "^LIBRARY (.+)$")
      continue()
    endif()
    set(library "${CMAKE_MATCH_1}")
    get_property(texts GLOBAL PROPERTY "SCFA_TOOL_LIBRARY_${library}_TEXT")
    foreach(text IN LISTS texts)
      if(NOT text MATCHES "^([a-z0-9,-]+) ([^ ]+)$")
        message(FATAL_ERROR "cmake/settings/tools.cmake, LIBRARY ${library}: `TEXT ${text}` is not TEXT <systems> <file>")
      endif()
      set(place "${CMAKE_MATCH_2}")
      string(REPLACE "," ";" systems "${CMAKE_MATCH_1}")
      if(NOT systems STREQUAL "all" AND NOT system IN_LIST systems AND NOT every_processor IN_LIST systems)
        continue()
      endif()
      string(REPLACE "/" "-" shown "${place}")
      if(NOT shown MATCHES "[.]([Tt][Xx][Tt]|md)$") # a player's computer opens these
        string(APPEND shown ".txt")
      endif()
      list(APPEND files "${shown}|${library}|${place}")
    endforeach()
  endforeach()
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# Sets <out> to where <library> comes from, whose place is dependencies/<folder>.
function(_scfa_licence_source out library folder)
  get_property(submodule GLOBAL PROPERTY "SCFA_TOOL_LIBRARY_${library}_SUBMODULE")
  if(NOT submodule)
    scfa_library_of(it "${folder}")
    list(GET it_URLS 0 address)
  else()
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.gitmodules" modules)
    string(REGEX MATCH "path = ${submodule}[ \t]*\r?\n[ \t]*url = ([^ \r\n]+)" _ "${modules}")
    set(address "${CMAKE_MATCH_1}")
  endif()
  set(${out} "${address}" PARENT_SCOPE)
endfunction()

# Fills licenses/ of the build folder for <system>. A library without its file stops the configure: a raised one may have
# moved it, and the packages would go out without it.
function(scfa_write_licences system)
  get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  set(folder "${CMAKE_BINARY_DIR}/licenses")
  scfa_source_folder(ffmpeg ffmpeg) # not in dependencies/
  scfa_licences_of(files "${system}")
  file(MAKE_DIRECTORY "${folder}")
  set(held README.txt)
  set(told "")
  set(list "")
  foreach(file IN LISTS files)
    string(REPLACE "|" ";" file "${file}")
    list(GET file 0 shown)
    list(GET file 1 library)
    list(GET file 2 place)
    if(library STREQUAL "")
      set(from "${root}/${place}")
    elseif(library STREQUAL "ffmpeg")
      string(REGEX REPLACE "^ffmpeg/" "${ffmpeg}/" from "${place}")
    else()
      set(from "${SCFA_DEPENDENCIES_DIR}/${place}")
      string(TOUPPER "SCFA_${library}_DIR" own) # a folder of somebody's own, as cmake/ScfaLibraryFolder.cmake keeps it
      if(${own} AND NOT EXISTS "${from}")
        message(STATUS "Licences: ${library} is in ${${own}}, so ${shown} is left out")
        continue()
      endif()
    endif()
    if(NOT EXISTS "${from}")
      message(FATAL_ERROR "Licences: ${library} has no ${from}, which goes out with the game. When its new release has \
another file, name that one behind TEXT in its row of cmake/settings/tools.cmake.")
    endif()
    file(COPY_FILE "${from}" "${folder}/${shown}" ONLY_IF_DIFFERENT)
    list(APPEND held "${shown}")
    if(NOT library STREQUAL "" AND NOT library IN_LIST told)
      list(APPEND told "${library}")
      scfa_tool_of(release LIBRARY "${library}" RELEASE)
      scfa_tool_of(licence LIBRARY "${library}" LICENSE)
      string(REGEX REPLACE "/.*$" "" part "${place}")
      _scfa_licence_source(source "${library}" "${part}")
      string(APPEND list "\n${library} ${release}\n  Licence: ${licence}\n  Source:  ${source}\n")
    endif()
    if(NOT library STREQUAL "")
      string(APPEND list "  Text:    ${shown}\n")
    endif()
  endforeach()
  file(CONFIGURE OUTPUT "${folder}/README.txt" @ONLY CONTENT "The licences of scfa-re and of what it is made with

scfa-re is free software under the GNU Affero General Public License, version 3 or later: scfa-re-LICENSE.txt, with the
additional terms in scfa-re-LEGAL.md. Its source, and how each library below is built into it:
https://github.com/Draiget/scfa-re

Lua-LICENSE.txt is for the Lua in it, ported-code.txt for other code that was ported into its source.

The libraries in this package:
@list@")
  # A file of an earlier configure whose library is gone would name what the game no longer holds.
  scfa_glob_pattern(pattern "${folder}")
  file(GLOB old RELATIVE "${folder}" "${pattern}/*")
  list(REMOVE_ITEM old ${held})
  foreach(file IN LISTS old)
    file(REMOVE "${folder}/${file}")
  endforeach()
endfunction()
