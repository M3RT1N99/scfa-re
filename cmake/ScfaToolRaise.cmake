# Added in our engine implementation (https://github.com/Draiget/scfa-re/issues/1090): raises rows of
# cmake/settings/tools.cmake. cmake/ScfaToolUpdates.cmake finds what is newer and writes it into a list with the digests;
# this script enters the list, and nothing else of what a server has answered.
#
#   cmake -DRAISES=<list> [-DKIND=FREE|PROOF] [-DBODY=<file> [-DFORMER=<file>]] -P cmake/ScfaToolRaise.cmake
#     KIND: only the rows with this word, which says how a row may be raised.
#     BODY gets the text of a pull request, or stays empty when nothing is raised. FORMER is the text that it has now:
#     what somebody has written there about new abilities stays.
#
# A line of the list: <row> <word> <value>, as in "LIBRARY zstd SHA256 any 0a1b...". Each value has to have the form of its
# word, so that the list can come from a job with fewer rights.
# https://github.com/Draiget/scfa-re/blob/master/docs/development/TOOLCHAINS.md#changing-a-version

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGitVariables.cmake")

# Sets <out> to <text> with <old> replaced by <new> in the row <name>, such as "LIBRARY zstd".
function(_scfa_row_change out text name old new)
  string(REGEX REPLACE "^LIBRARY " "scfa_library(" head "${name}")
  string(REGEX REPLACE "^IMAGE " "scfa_image(" head "${head}")
  if(head STREQUAL name)
    string(PREPEND head "scfa_tool(")
  endif()
  string(FIND "${text}" "\n${head} RELEASE " begin)
  if(begin EQUAL -1)
    message(FATAL_ERROR "cmake/settings/tools.cmake has no row ${name}")
  endif()
  math(EXPR begin "${begin} + 1")
  string(SUBSTRING "${text}" 0 ${begin} before)
  string(SUBSTRING "${text}" ${begin} -1 row)
  string(LENGTH "${row}" end)
  foreach(next IN ITEMS "\nscfa_" "\n\n" "\n#")
    string(FIND "${row}" "${next}" found)
    if(NOT found EQUAL -1 AND found LESS end)
      set(end ${found})
    endif()
  endforeach()
  string(SUBSTRING "${row}" ${end} -1 after)
  string(SUBSTRING "${row}" 0 ${end} row)
  string(REPLACE "${old}" "${new}" changed "${row}")
  if(changed STREQUAL row)
    message(FATAL_ERROR "The row ${name} has no ${old}")
  endif()
  set(${out} "${before}${changed}${after}" PARENT_SCOPE)
endfunction()

# Sets <out> to whether <value> may stand behind <word> in place of <old>.
function(_scfa_value_fits out word value old)
  set(fits OFF)
  string(LENGTH "${value}" digits)
  if(word STREQUAL "SHA256" AND value MATCHES "^[0-9a-f]+$" AND digits EQUAL 64)
    set(fits ON)
  elseif(word STREQUAL "COMMIT" AND value MATCHES "^[0-9a-f]+$" AND digits EQUAL 40)
    set(fits ON)
  elseif(word STREQUAL "URL" AND value MATCHES "^https://[a-zA-Z0-9._/%<>+-]+$")
    string(REGEX REPLACE "[0-9]+" "#" folder "${value}") # the same address but for the day of a release
    string(REGEX REPLACE "[0-9]+" "#" before "${old}")
    if(folder STREQUAL before)
      set(fits ON)
    endif()
  elseif(word STREQUAL "FOLDER" AND value MATCHES "^[a-z0-9-]+/<release>(_[0-9]+)?/bin$")
    string(REGEX REPLACE "_[0-9]+/bin$" "/bin" folder "${value}") # the same but for the count of Homebrew's packing
    string(REGEX REPLACE "_[0-9]+/bin$" "/bin" before "${old}")
    if(folder STREQUAL before)
      set(fits ON)
    endif()
  elseif(word STREQUAL "RELEASE" AND old MATCHES "^([^:]*[^:0-9])[0-9]*:[^@]+@sha256:") # the same image, by a digest
    set(image "${CMAKE_MATCH_1}")
    if(value MATCHES "^([^:]*[^:0-9])[0-9]*:[a-zA-Z0-9._-]+@sha256:([0-9a-f]+)$" AND CMAKE_MATCH_1 STREQUAL image)
      string(LENGTH "${CMAKE_MATCH_2}" digits)
      if(digits EQUAL 64)
        set(fits ON)
      endif()
    endif()
  elseif(word STREQUAL "RELEASE" AND value MATCHES "^[a-z0-9][a-zA-Z0-9.-]*$" AND NOT value MATCHES "[.][.]")
    set(fits ON)
  endif()
  set(${out} ${fits} PARENT_SCOPE)
endfunction()

# Sets <out> to <text>, the file of versions, with the lines of <list> of this <kind> ("" for all) entered. <raised> gets
# the names of the rows, <copies> pairs of an image and what stands in its place in the files that repeat it, and <links>
# pairs of the folder of a submodule and its commit.
function(scfa_raise_rows out raised copies links text list kind)
  scfa_read_tools("${text}" names tool)
  set(rows "")
  set(pairs "")
  set(commits "")
  foreach(line IN LISTS list)
    if(NOT line MATCHES "^([A-Z]+ [A-Za-z0-9-]+) (RELEASE|SHA256|COMMIT|URL|FOLDER|NOTES) (([a-zA-Z0-9_-]+) )?([^ ]+)$")
      message(FATAL_ERROR "The list of what to raise has a line that is none: ${line}")
    endif()
    set(name "${CMAKE_MATCH_1}")
    set(word "${CMAKE_MATCH_2}")
    set(part "${CMAKE_MATCH_4}")
    set(value "${CMAKE_MATCH_5}")
    string(REPLACE " " "_" place "${name}")
    if(NOT name IN_LIST names OR tool_${place}_HELD)
      message(FATAL_ERROR "The list raises ${name}, which is no row or is held back")
    endif()
    if(kind AND NOT tool_${place}_${kind})
      continue()
    endif()
    if(word STREQUAL "NOTES") # for the text alone
      if(NOT value MATCHES "^[A-Za-z0-9._-]+$" OR part)
        message(FATAL_ERROR "The list gives ${name} a ${word} that cannot be one: ${value}")
      endif()
      continue()
    endif()
    set(old "${tool_${place}_${word}}")
    if(part)
      list(FILTER old INCLUDE REGEX "^${part} ")
      string(REGEX REPLACE "^[^ ]+ " "" old "${old}")
    endif()
    _scfa_value_fits(fits ${word} "${value}" "${old}")
    if(NOT fits OR old STREQUAL "")
      message(FATAL_ERROR "The list gives ${name} a ${word} that cannot be one: ${value}")
    endif()
    if(value STREQUAL old) # a file that the new release has not changed
      continue()
    endif()
    _scfa_row_change(text "${text}" "${name}" "${old}" "${value}")
    list(APPEND rows "${name}")
    if(name MATCHES "^IMAGE ")
      list(APPEND pairs "${old}" "${value}")
    elseif(word STREQUAL "COMMIT")
      list(APPEND commits "${tool_${place}_SUBMODULE}" "${value}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES rows)
  set(${out} "${text}" PARENT_SCOPE)
  set(${raised} "${rows}" PARENT_SCOPE)
  set(${copies} "${pairs}" PARENT_SCOPE)
  set(${links} "${commits}" PARENT_SCOPE)
endfunction()

# Sets <out> to the links to what its maker says of each release of the row <name> between two: <place>_<word> are the
# words of the row, <old> is its release before, and <list> has the lines of the releases.
function(_scfa_raise_notes out name place old list)
  set(links "")
  set(repository "")
  if("${${place}_NEWEST}" MATCHES "^(github|tags|commit):([^:@]+)")
    set(repository "${CMAKE_MATCH_2}")
  elseif("${${place}_URL}" MATCHES "https://github.com/([^/]+/[^/]+)/")
    set(repository "${CMAKE_MATCH_1}")
  endif()
  foreach(line IN LISTS list)
    if(line MATCHES "^${name} NOTES ([A-Za-z0-9._-]+)$")
      string(PREPEND links ", [${CMAKE_MATCH_1}](https://github.com/${repository}/releases/tag/${CMAKE_MATCH_1})")
    endif()
  endforeach()
  string(REGEX REPLACE "^, " "" links "${links}")
  if(${place}_NOTES)
    set(links "[its maker's notes](${${place}_NOTES})")
  elseif(links STREQUAL "" AND "${${place}_NEWEST}" MATCHES "^(pypi|npm):(.+)$")
    set(links "[releases](https://pypi.org/project/${CMAKE_MATCH_2}/#history)")
    if(CMAKE_MATCH_1 STREQUAL "npm")
      set(links "[releases](https://www.npmjs.com/package/${CMAKE_MATCH_2}?activeTab=versions)")
    endif()
  elseif(links STREQUAL "" AND repository AND old MATCHES "^[0-9a-f]+$")
    set(links "[each commit](https://github.com/${repository}/compare/${old}...${${place}_RELEASE})")
  elseif(links STREQUAL "")
    set(links "[releases](https://github.com/${repository}/releases)")
  endif()
  set(${out} "${links}" PARENT_SCOPE)
endfunction()

# Sets <out> to the text of the pull request that raises <rows> from the file <before> to <after>. <list> has the releases
# between, and <former> is the text that the pull request has now, or "".
function(scfa_raise_body out before after rows kind list former)
  scfa_read_tools("${before}" _ old)
  scfa_read_tools("${after}" _ new)
  set(table "")
  set(notes "")
  foreach(name IN LISTS rows)
    string(REPLACE " " "_" place "${name}")
    string(REGEX REPLACE "@sha256:(........).*$" ", \\1" from "${old_${place}_RELEASE}")
    string(REGEX REPLACE "@sha256:(........).*$" ", \\1" to "${new_${place}_RELEASE}")
    string(APPEND table "| `${name}` | ${from} | ${to} | ${new_${place}_FREE}${new_${place}_PROOF} |\n")
    _scfa_raise_notes(links "${name}" "new_${place}" "${old_${place}_RELEASE}" "${list}")
    string(APPEND notes "- `${name}`: ${links}\n")
  endforeach()
  # What is still to do, or what somebody has written in its place.
  set(open "- [ ] **New abilities taken:**\n- [ ] **Not taken, and why:**\n")
  string(REGEX MATCH "\n(- \\[.\\] \\*\\*New abilities taken:.*)\n\\[`tool-updates" _ "${former}")
  if(CMAKE_MATCH_1)
    string(STRIP "${CMAKE_MATCH_1}" open)
    string(APPEND open "\n")
  endif()
  set(games "")
  set(column "Why it is free to go up")
  set(none "x")
  set(touched " ")
  if(kind STREQUAL "PROOF")
    set(none " ")
    set(touched "x")
    set(column "What has to be proven before a merge")
    set(games "**Needs more than green checks before a merge:** these rows reach the simulation, the files of the game or the network between players. The last column says what has to be proven, and [this page](https://github.com/Draiget/scfa-re/blob/master/docs/development/PR_REPLAY_CHECK.md) which games.\n\n")
  endif()
  set(${out} "> **Problem:** newer releases are out for rows of `cmake/settings/tools.cmake`.
> **Fix:** the rows take them, with the digest of each file.
> **Proof:** the checks of this pull request. They start when a maintainer approves the workflows to run.

${games}## What changed

| Row | From | To | ${column} |
|---|---|---|---|
${table}
### New abilities

A raise is done when what is new is taken in: whatever makes the game, the builds or the tests better, even a little, shown by a measurement. The makers' notes from the old release to the new one:

${notes}
${open}
[`tool-updates.yml`](https://github.com/Draiget/scfa-re/blob/master/.github/workflows/tool-updates.yml) made this and brings it up to date each night. It leaves the two points above to whoever fills them.

## Evidence

The digests are those of the files that the job downloaded, or those that PyPI and GitHub name for them. It ran none of the files, and nobody has read the release notes for this text.

## Sim impact

- [${none}] **None.** UI, rendering, audio, movies, tooling, docs or build only; nothing the sim reads or writes.
- [ ] **Replay or network only.** Replay reading/writing, playback controls, lobby, connections; the sim gets the same commands on the same beats.
- [${touched}] **Sim code touched, behaviour should stay identical.** Refactor, crash fix, or a performance change behind a switch.
- [ ] **Sim behaviour changes on purpose.** Gameplay fix, ported FA-Binary-Patches change, new Lua sim function. Say below how it is gated.
- [ ] **Not sure.**

## Testing

No game was played.
" PARENT_SCOPE)
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  return()
endif()
if(NOT EXISTS "${RAISES}" OR NOT "${KIND}" MATCHES "^(|FREE|PROOF)$")
  message(FATAL_ERROR
    "Usage: cmake -DRAISES=<list> [-DKIND=FREE|PROOF] [-DBODY=<file>] -P cmake/ScfaToolRaise.cmake")
endif()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}" DIRECTORY)
set(file "${CMAKE_CURRENT_LIST_DIR}/settings/tools.cmake")
file(READ "${file}" before)
file(STRINGS "${RAISES}" list)
scfa_raise_rows(after raised copies links "${before}" "${list}" "${KIND}")
if(NOT after STREQUAL before)
  file(WRITE "${file}" "${after}")
endif()
while(copies)
  list(POP_FRONT copies old new)
  execute_process(COMMAND git -C "${root}" grep -lF -e "${old}" -- tools OUTPUT_VARIABLE files)
  string(REGEX MATCHALL "[^\n]+" files "${files}")
  foreach(copy IN LISTS files)
    file(READ "${root}/${copy}" text)
    string(REPLACE "${old}" "${new}" text "${text}")
    file(WRITE "${root}/${copy}" "${text}")
  endforeach()
  if(new MATCHES "^golang:([0-9.]+)")
    file(READ "${root}/tools/go.mod" text)
    string(REGEX REPLACE "\ngo [0-9.]+\n" "\ngo ${CMAKE_MATCH_1}\n" text "${text}")
    file(WRITE "${root}/tools/go.mod" "${text}")
  endif()
endwhile()
while(links)
  list(POP_FRONT links folder commit)
  execute_process(COMMAND git -C "${root}" update-index --cacheinfo "160000,${commit},${folder}"
    COMMAND_ERROR_IS_FATAL ANY)
endwhile()
if(BODY)
  set(body "")
  if(raised)
    set(former "")
    if(EXISTS "${FORMER}")
      file(READ "${FORMER}" former)
      string(REPLACE "\r" "" former "${former}")
    endif()
    scfa_raise_body(body "${before}" "${after}" "${raised}" "${KIND}" "${list}" "${former}")
  endif()
  file(WRITE "${BODY}" "${body}")
endif()
message(STATUS "Raised: ${raised}")
