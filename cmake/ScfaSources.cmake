# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/1114
#
# Where the sources of a library are that nobody changes and no patch: unpacked once in the cache that all checkouts of a
# user share (cmake/ScfaCache.cmake), as built/source-<name>-<release>-<digest>. Each release has a folder of its own, so
# checkouts with different ones do not disturb each other. cmake/ScfaDependencies.cmake brings them there.

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaCache.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")

# Sets <out> to the folder with the sources of the row LIBRARY <name>, there or not. A third argument gets the name of the
# entry in the cache, which is "" when nothing is shared: then the folder is below build/ of this checkout.
function(scfa_source_folder out name)
  scfa_library_of(library ${name})
  scfa_tool_of(release LIBRARY ${name} RELEASE)
  string(SUBSTRING "${library_SHA256}" 0 16 digest)
  set(entry "built/source-${name}-${release}-${digest}")
  scfa_cache_path(place "${entry}")
  if(NOT place)
    set(entry "")
    get_filename_component(place
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../build/sources/${name}-${release}-${digest}" ABSOLUTE)
  endif()
  set(${out} "${place}/${name}" PARENT_SCOPE)
  if(ARGC GREATER 2)
    set(${ARGV2} "${entry}" PARENT_SCOPE)
  endif()
endfunction()
