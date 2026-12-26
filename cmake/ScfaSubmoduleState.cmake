# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/641
#
# Writes to OUT a digest of the submodule SOURCE, of its commit and of what differs from it, when that is not what OUT
# says already. scfa_submodule_state (cmake/ScfaBuildOnce.cmake) runs it in each build, since no file tells it: an edit
# leaves the commit as it is, and HEAD can name a branch that moves on. It takes a few hundredths of a second.
#
#   cmake -DSCFA_GIT=<git> -DSOURCE=<submodule> -DOUT=<file> -P cmake/ScfaSubmoduleState.cmake

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGitVariables.cmake")

foreach(what IN ITEMS "rev-parse;HEAD" "diff;HEAD" "ls-files;--others;--exclude-standard")
  execute_process(COMMAND "${SCFA_GIT}" -C "${SOURCE}" ${what} OUTPUT_VARIABLE text COMMAND_ERROR_IS_FATAL ANY)
  string(APPEND state "${text}")
endforeach()
string(REPLACE "\n" ";" files "${text}") # the ones that git does not know: their names stand in <state> already
foreach(file IN LISTS files)
  if(EXISTS "${SOURCE}/${file}" AND NOT IS_DIRECTORY "${SOURCE}/${file}")
    file(SHA256 "${SOURCE}/${file}" digest)
    string(APPEND state "${digest}")
  endif()
endforeach()
string(SHA256 state "${state}")
set(before "")
if(EXISTS "${OUT}")
  file(READ "${OUT}" before)
endif()
if(NOT before STREQUAL state)
  file(WRITE "${OUT}" "${state}")
endif()
