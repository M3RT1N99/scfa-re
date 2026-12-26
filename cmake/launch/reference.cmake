# Writes docs/reference/COMMAND-REFERENCE.md, each command with all its arguments, from the comments that `help` prints:
#
#   cmake -P cmake/launch/reference.cmake
#
# So a person who reads the guide and one who asks the terminal get the same words, and nobody keeps two texts alike.
#
# Engine addition: https://github.com/Draiget/scfa-re/issues/610
#
# GUARDED(behaviour): the page has nothing of its own but its first lines and the systems.
#   Why: a list of options that somebody writes by hand lacks the next one.
#   Guard: CommandRules.TheReferenceIsTheHelp fails when the page and the comments differ, and
#     CommandRules.EachOptionIsInTheHelp when a command takes an option that its comment lacks, or the other way round.
#   To change it: change the comment at the head of the command's file, then run this.
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaPolicy.cmake" NO_POLICY_SCOPE)

get_filename_component(SCFA_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/help.cmake")

set(page "# Each command, with all its arguments

This is what `scfa help <command>` prints, for all commands, and on which systems each runs. [COMMANDS.md](../development/COMMANDS.md) \
says which one to use when.

The page is written by a program. To change it, change the comment at the head of the command's file in \
[`cmake/launch/commands`](../../cmake/launch/commands), then run `cmake -P cmake/launch/reference.cmake`.

## For every command

```text
")
scfa_documentation("${SCFA_ROOT}/cmake/launch/scfa.cmake" text)
string(APPEND page "${text}\n```\n")

# What a system lacks, with the reason: the SCFA_NOT_HERE_<command> of its file.
scfa_glob_pattern(pattern "${SCFA_ROOT}")
file(GLOB systems RELATIVE "${SCFA_ROOT}/cmake/launch/systems" "${pattern}/cmake/launch/systems/*.cmake")
foreach(system IN LISTS systems)
  file(STRINGS "${SCFA_ROOT}/cmake/launch/systems/${system}" title REGEX "^set\\(SCFA_SYSTEM_TITLE ")
  string(REGEX MATCH "\"([^\"]+)\"" _ "${title}")
  set(title_${system} "${CMAKE_MATCH_1}")
  file(STRINGS "${SCFA_ROOT}/cmake/launch/systems/${system}" lacks_${system} REGEX "^set\\(SCFA_(NOT_HERE|IN_WSL)_")
endforeach()

file(GLOB_RECURSE files RELATIVE "${SCFA_ROOT}/cmake/launch/commands" "${pattern}/cmake/launch/commands/*.cmake")
foreach(group IN LISTS SCFA_GROUPS)
  string(APPEND page "\n## ${group}\n")
  foreach(file IN LISTS files)
    scfa_documentation("${SCFA_ROOT}/cmake/launch/commands/${file}" text)
    if(NOT text MATCHES "\nGroup: +${group}\n")
      continue()
    endif()
    string(REGEX REPLACE "\\.cmake$" "" command "${file}")
    string(REPLACE "/" "_" variable "${command}")
    string(REPLACE "/" " " command "${command}")
    set(where "")
    foreach(system IN LISTS systems)
      if(lacks_${system} MATCHES "set\\(SCFA_NOT_HERE_${variable} ")
        list(APPEND where "not on ${title_${system}}")
      elseif(lacks_${system} MATCHES "set\\(SCFA_IN_WSL_${variable} ")
        list(APPEND where "${title_${system}} (in WSL, with the build of Linux)")
      else()
        list(APPEND where "${title_${system}}")
      endif()
    endforeach()
    list(JOIN where ", " where)
    string(APPEND page "\n### ${command}\n\nSystems: ${where}\n\n```text\n${text}\n```\n")
  endforeach()
endforeach()
file(CONFIGURE OUTPUT "${SCFA_ROOT}/docs/reference/COMMAND-REFERENCE.md" CONTENT "@page@" @ONLY NEWLINE_STYLE LF)
message("docs/reference/COMMAND-REFERENCE.md is written.")
