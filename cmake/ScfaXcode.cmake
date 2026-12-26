# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/827
#
# Finds an Xcode whose macOS SDK is new enough. A Mac can have several, and the active one is not always the newest.
#
#   scfa_use_xcode(<oldest> [RELEASED])       this CMake and what it starts use an Xcode with the macOS SDK <oldest> or newer:
#                                           the active one, else the newest that there is. Without one nothing changes.
#                                           With RELEASED only that very SDK counts, for a package with a release's version
#   scfa_find_xcode(<out> <others> <version> [RELEASED])   the developer folder of the newest one that has <version> or
#                                           newer, "" without one, and the others with their versions, for people
#   scfa_sdk_version(<out> <sdk>)          the version of the SDK in the folder <sdk>, "" when it does not say
#
# Which one is active stays as it is: that is a setting of the whole computer, and needs an administrator.

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

function(scfa_sdk_version out sdk)
  set(${out} "" PARENT_SCOPE)
  if(EXISTS "${sdk}/SDKSettings.json")
    file(READ "${sdk}/SDKSettings.json" text)
    string(JSON version ERROR_VARIABLE wrong GET "${text}" Version)
    if(version MATCHES "^[0-9.]+$")
      set(${out} "${version}" PARENT_SCOPE)
    endif()
  endif()
endfunction()

# Sets <out> to the version of the SDK in the developer folder <folder>, and with "" to that of the active one.
function(_scfa_sdk_of out folder)
  set(where "")
  if(folder)
    set(where "DEVELOPER_DIR=${folder}")
  endif()
  # Without SDKROOT: one that another tool left in the environment can name another Xcode's SDK.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=SDKROOT ${where} xcrun --show-sdk-path
    OUTPUT_VARIABLE sdk ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
  scfa_sdk_version(version "${sdk}")
  set(${out} "${version}" PARENT_SCOPE)
endfunction()

# Sets <out> to ON when the SDK <has> will do for <version>.
function(_scfa_sdk_fits out has version exact)
  set(${out} OFF PARENT_SCOPE)
  if(has AND (has VERSION_EQUAL version OR (NOT exact AND has VERSION_GREATER version)))
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

function(scfa_find_xcode out others version)
  cmake_parse_arguments(of RELEASED "" "" ${ARGN})
  file(GLOB folders "/Applications/Xcode*.app/Contents/Developer")
  list(SORT folders COMPARE NATURAL ORDER DESCENDING)
  set(seen "")
  foreach(folder IN LISTS folders ITEMS /Library/Developer/CommandLineTools)
    _scfa_sdk_of(has "${folder}")
    _scfa_sdk_fits(fits "${has}" "${version}" "${of_RELEASED}")
    if(fits)
      set(${out} "${folder}" PARENT_SCOPE)
      return()
    elseif(has)
      string(REPLACE "/Contents/Developer" "" name "${folder}")
      list(APPEND seen "${name} has ${has}")
    endif()
  endforeach()
  list(JOIN seen ", " seen)
  set(${out} "" PARENT_SCOPE)
  set(${others} "${seen}" PARENT_SCOPE)
endfunction()

function(scfa_use_xcode oldest)
  cmake_parse_arguments(of RELEASED "" "" ${ARGN})
  _scfa_sdk_of(active "")
  _scfa_sdk_fits(fits "${active}" "${oldest}" "${of_RELEASED}")
  if(fits)
    return()
  endif()
  scfa_find_xcode(folder others "${oldest}" ${ARGN})
  if(folder)
    set(ENV{DEVELOPER_DIR} "${folder}")
    message(NOTICE "NOTE: This build uses ${folder}: the active Xcode has the macOS SDK ${active}, and the build needs ${oldest}.")
  endif()
endfunction()
