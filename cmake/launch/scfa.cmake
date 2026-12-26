# scfa <command> [--dry-run] [arguments]
#
# One command each to check this machine, build, test, debug and start the
# engine, from any folder. Without a shell:
#   cmake -P cmake/launch/scfa.cmake -- <command> [--dry-run] [arguments]
#
#   help <command>   everything about one command: its arguments, where its
#                    results and logs are, its exit status. <command> --help and
#                    <command> -h are the same
#   --dry-run        prints the programs it would run and runs none
#   --quiet          the command in full when it starts, one line when it has
#                    ended well, and else one for each failure, with its log. So
#                    it is by itself when the output goes to no terminal, but to
#                    a script or an agent
#   --verbose        shows everything there as well
#   with <number>... works on the newest master with these open pull requests
#                    on top, in a folder of its own beside this checkout, which
#                    stays as it is. For build, test, play, debug, perf,
#                    package, check and profile
#   --trust=<name>   goes with it, once for each author whose code has not run
#                    from this checkout yet
#
# These, and each other flag that a command's help names, may stand anywhere in
# the line. Every other option goes to the program that the command starts: to
# the game, or to ctest for `test`. One that is spelled like a flag of scfa
# goes there from behind a lone --.
#
# In a terminal, and with --dry-run, a command prints the programs it runs,
# ready to copy. A combination that does not exist is refused before anything
# starts, with a line that runs. No command asks a question, except that `clean` waits for Return after a double click before it deletes.
# None sets a time limit, though some of the engine's tests have one of their
# own. A second command in the same build folder waits for the first. When a step
# fails, the last lines name it and the exit status is that step's. Paths in the
# arguments are read from the checkout's folder, whatever the current one is.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610
#
# The comment above is what `help` prints; this file reads the command line and starts the command.
#
# A command is:
# - cmake/launch/commands/<command>.cmake: a comment that documents it, which `help <command>` prints, and the function
#   scfa_<command>, made of the steps in cmake/launch/steps.cmake. Nothing in it names a system.
# - its row in README.md, and its file to double-click in each launch/<system>/ unless it is of use only in a terminal
# A part of a command that needs a documentation of its own, like `test races`, is a command with two words: the file
# cmake/launch/commands/test/races.cmake, the function scfa_test_races, test-races.command.
# What `build`, `test`, `play`, `debug`, `perf` and `package` can do, and on which system, is the table in
# cmake/settings/parts.cmake. `check` finds what the workflows run by the files in cmake/launch/checks.
#
# A system is:
# - cmake/launch/systems/<os>.cmake: what the commands need to know about it
# - its build presets in CMakePresets.json, <os>-<arch>-<profile>, which hold every build setting
# - launch/<os>/, with a file to double-click for each command
#
# GUARDED(behaviour): these parts, for each command and each system.
#   Why: a command that one system lacks without a word, or that no guide names, is found by whoever needs it.
#   Guard: tests/launch/CommandRules.cpp fails when a part is missing. Nothing else lists the commands or the systems.
#   To change it: docs/rules/one-command-does-each-task.md

include("${CMAKE_CURRENT_LIST_DIR}/../ScfaPolicy.cmake" NO_POLICY_SCOPE)

get_filename_component(SCFA_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

# An older CMake only fetches the right one, which then runs the command. "given": a test brings its own tools.
if(CMAKE_VERSION VERSION_LESS _scfa_release AND NOT "$ENV{SCFA_TOOLS_READY}" STREQUAL "given")
  include("${CMAKE_CURRENT_LIST_DIR}/../ScfaBringTools.cmake")
  scfa_bring_tools(folders wrong OFF "ALL cmake")
  if(wrong OR "$ENV{SCFA_CMAKE_OF}" STREQUAL "${folders}")
    message(FATAL_ERROR "${wrong}\nNothing was started. With a network, once more; or install that CMake yourself.")
  endif()
  set(ENV{SCFA_CMAKE_OF} "${folders}")
  scfa_tools_first(${folders})
  set(typed "")
  math(EXPR last "${CMAKE_ARGC} - 1")
  foreach(index RANGE 1 ${last})
    string(REPLACE ";" "\\;" argument "${CMAKE_ARGV${index}}")
    list(APPEND typed "${argument}")
  endforeach()
  execute_process(COMMAND "${folders}/cmake" ${typed} RESULT_VARIABLE status)
  if(NOT status MATCHES "^[0-9]+$")
    set(status 1)
  endif()
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29) # as scfa_exit does; an older one ends with 0 or 1 only
    cmake_language(EXIT "${status}")
  elseif(NOT status EQUAL 0)
    message(FATAL_ERROR "exit status ${status}")
  endif()
  return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../ScfaGlob.cmake")
include("${SCFA_ROOT}/cmake/ScfaGitVariables.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/steps.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/line.cmake")

# What a person types to start a command, for the hints: scfa, which was started so, tells it.
set(SCFA_COMMAND ${SCFA_COMMAND_NAME})
if(NOT "$ENV{SCFA_COMMAND}" STREQUAL "")
  cmake_path(SET SCFA_COMMAND NORMALIZE "$ENV{SCFA_COMMAND}")
  if("$ENV{SCFA_COMMAND}" MATCHES "^\\.[/\\]") # without it no shell but cmd finds the file
    string(PREPEND SCFA_COMMAND "./")
  endif()
  if(CMAKE_HOST_WIN32) # as cmd takes it
    file(TO_NATIVE_PATH "${SCFA_COMMAND}" SCFA_COMMAND)
    set(SCFA_CMD_QUOTES ON)
  endif()
  scfa_command_line(SCFA_COMMAND "${SCFA_COMMAND}")
endif()
set(SCFA_COMMAND_ALONE "${SCFA_COMMAND}") # for a command that takes no pull requests
if(NOT "$ENV{SCFA_WITH}" STREQUAL "") # started by cmake/launch/with.cmake: the same words lead here again
  string(APPEND SCFA_COMMAND " with $ENV{SCFA_WITH}")
endif()

# ---- Help ----

include("${CMAKE_CURRENT_LIST_DIR}/help.cmake")

# Sets <out> to one line for each command: the first of its documentation, "<command> <arguments>: <what it does>".
function(scfa_command_list out)
  scfa_glob_pattern(pattern "${SCFA_ROOT}")
  file(GLOB_RECURSE files "${pattern}/cmake/launch/commands/*.cmake")
  set(lines "")
  foreach(file IN LISTS files)
    scfa_documentation("${file}" text)
    string(REGEX MATCH "^[^\n]+" line "${text}")
    list(APPEND lines "${line}")
    string(REGEX MATCH "\nGroup: +([^\n]+)" _ "${text}")
    set("group_${line}" "${CMAKE_MATCH_1}")
  endforeach()
  set(column 0)
  foreach(line IN LISTS lines)
    string(FIND "${line}" ": " colon)
    if(colon GREATER column)
      set(column ${colon})
    endif()
  endforeach()
  set(text "")
  foreach(group IN LISTS SCFA_GROUPS)
    string(APPEND text "\n${group}:")
    foreach(line IN LISTS lines)
      if(NOT group_${line} STREQUAL group)
        continue()
      endif()
      string(FIND "${line}" ": " colon)
      math(EXPR gap "${column} - ${colon} + 2")
      string(REPEAT " " ${gap} gap)
      string(REGEX REPLACE "^([^:]*): " "\\1${gap}" line "${line}")
      string(APPEND text "\n  ${line}")
    endforeach()
  endforeach()
  string(STRIP "${text}" text)
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# Prints the documentation of <command>, or with "" this file's and the commands.
function(scfa_help command)
  if(command STREQUAL "")
    scfa_words_text(text)
    scfa_print("${text}")
  elseif(command STREQUAL "--json")
    scfa_words_json(text)
    scfa_print("${text}")
  else()
    scfa_command_file("${command}" file)
    scfa_documentation("${file}" text)
    scfa_print("${text}")
  endif()
endfunction()

# Sets <out> to the file of <command>; ends the script when there is none.
function(scfa_command_file command out)
  string(REPLACE " " "/" file "${command}")
  set(file "${SCFA_ROOT}/cmake/launch/commands/${file}.cmake")
  if(NOT command MATCHES "^[a-z0-9]+( [a-z0-9]+)?$" OR NOT EXISTS "${file}")
    scfa_unpack(command "${command}")
    if(command IN_LIST SCFA_HOWS) # a way to build where the verb belongs
      message("How comes behind what to do.\nWrite: ${SCFA_COMMAND} test ${command}")
      scfa_exit(2)
    endif()
    scfa_glob_pattern(pattern "${SCFA_ROOT}")
    file(GLOB known "${pattern}/cmake/launch/commands/*.cmake")
    list(TRANSFORM known REPLACE "^.*/([^/]+)\\.cmake$" "\\1")
    scfa_nearest_word(near "${command}" ${known})
    if(near STREQUAL "")
      set(near help)
    endif()
    list(JOIN known " " known)
    set(line "${near}")
    if(near IN_LIST SCFA_DOES)
      scfa_cell_system(system "${SCFA_HOST}")
      scfa_line_that_runs(line "${near}" "" "${system}" ${SCFA_DEFAULT_${near}})
    endif()
    message("There is no command \"${command}\", but ${known}.\nWrite: ${SCFA_COMMAND} ${line}")
    scfa_exit(2)
  endif()
  set(${out} "${file}" PARENT_SCOPE)
endfunction()

# ---- Arguments ----

set(SCFA_DRY_RUN OFF)
# From scfa, which knows whether a person reads this in a terminal, or from the command that started this one.
set(output "$ENV{SCFA_OUTPUT}")
set(line "")
set(after OFF)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(index RANGE ${last})
  if(after)
    scfa_pack(argument "${CMAKE_ARGV${index}}")
    list(APPEND line "${argument}")
  elseif("${CMAKE_ARGV${index}}" STREQUAL "--")
    set(after ON)
  endif()
endforeach()
scfa_read_line(command arguments SCFA_HANDED_ON output ${line})
if(command STREQUAL "clean" AND NOT "${arguments}" STREQUAL "") # `clean all` and its like have files of their own
  list(GET arguments 0 argument)
  if(argument MATCHES "^[a-z0-9]+$" AND EXISTS "${SCFA_ROOT}/cmake/launch/commands/clean/${argument}.cmake")
    string(APPEND command " ${argument}")
    list(POP_FRONT arguments)
  endif()
endif()

get_property(with GLOBAL PROPERTY SCFA_WITH)

string(COMPARE EQUAL "${output}" quiet SCFA_SHORT)
set(ENV{SCFA_OUTPUT} "${output}") # for the commands that this one starts

# ---- This machine ----

# -DSCFA_HOST=<os>-<arch> shows another machine's commands; it runs nothing.
if(DEFINED SCFA_HOST)
  set(SCFA_DRY_RUN ON)
  set(SCFA_HOST_ASKED "-DSCFA_HOST=${SCFA_HOST}")
else()
  cmake_host_system_information(RESULT arch QUERY OS_PLATFORM)
  string(TOLOWER "${CMAKE_HOST_SYSTEM_NAME}-${arch}" SCFA_HOST)
  string(REPLACE "darwin-" "macos-" SCFA_HOST "${SCFA_HOST}")
  string(REGEX REPLACE "-(x86_64|amd64)$" "-x64" SCFA_HOST "${SCFA_HOST}")
  string(REGEX REPLACE "-aarch64$" "-arm64" SCFA_HOST "${SCFA_HOST}")
endif()
if(command STREQUAL "" OR command MATCHES "^(help|-h|--help)$")
  string(REPLACE ";" "/" file "${arguments}")
  if(NOT EXISTS "${SCFA_ROOT}/cmake/launch/commands/${file}.cmake" AND NOT "${arguments}" STREQUAL "")
    list(GET arguments 0 arguments) # `help test dev` is about `test`
  endif()
  string(REPLACE ";" " " arguments "${arguments}")
  scfa_help("${arguments}")
  return()
endif()
scfa_command_file("${command}" command_file)
string(REPLACE " " ";" words "${command}")
scfa_command_line(SCFA_COMMAND_LINE ${words} ${arguments} ${SCFA_HANDED_ON})
set(SCFA_COMMAND_LINE "${SCFA_COMMAND} ${SCFA_COMMAND_LINE}") # as this command was typed
string(REGEX REPLACE "-.*" "" os "${SCFA_HOST}")
if(NOT EXISTS "${SCFA_ROOT}/cmake/launch/systems/${os}.cmake")
  message("${SCFA_COMMAND} does not cover ${SCFA_HOST} yet. README.md, \"Build\", has the commands for it.")
  scfa_exit(1)
endif()

include("${SCFA_ROOT}/cmake/launch/systems/${os}.cmake")
if(NOT with STREQUAL "") # another folder's `scfa` runs the command, never this one
  include("${SCFA_ROOT}/cmake/launch/with.cmake")
  scfa_start_with(${with})
  return()
endif()
include("${command_file}")
string(REPLACE " " "_" name "${command}")
if(DEFINED SCFA_NOT_HERE_${name}) # by the system's file, with the reason
  message("${SCFA_COMMAND} ${command} does not run on this system: ${SCFA_NOT_HERE_${name}}.")
  scfa_exit(1)
endif()
# Nor does one that only reads the project's files and answers, as a workflow asks it: LLVM alone is 2 GB there.
if(NOT command MATCHES "^(clean|path|update)" AND NOT "${command} ${arguments}" MATCHES "^(check --kinds|package --list)$")
  include("${CMAKE_CURRENT_LIST_DIR}/fetch.cmake")
  scfa_fetch_tools("${command}")
endif()
if(COMMAND scfa_system_programs) # looks for what the system's commands cannot do without
  scfa_system_programs()
endif()

# Who has no `path` yet reads behind the work how to do without ./, in a terminal only and once. No question: it would
# stand in the way of the first command, and its answer would have to be kept somewhere.
set(ask_nothing OFF)
if(SCFA_SHORT OR DEFINED ENV{SCFA_INSIDE} OR DEFINED ENV{SCFA_DOUBLE_CLICK} OR command MATCHES "^(health|path|update)$")
  set(ask_nothing ON) # these three say it themselves
endif()
set(ENV{SCFA_INSIDE} 1) # a command that this one starts is no command of the person's
cmake_language(CALL "scfa_${name}" ${arguments})
get_property(done GLOBAL PROPERTY SCFA_DONE)
if(SCFA_SHORT AND done AND NOT DEFINED ENV{SCFA_PART_OF})
  list(JOIN done ", " done)
  message("ok: ${done}")
endif()
if(NOT ask_nothing)
  scfa_path_hint(hint)
  if(hint)
    message("\nNext time without a path: ${hint}.")
  endif()
endif()
