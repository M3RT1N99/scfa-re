# Starts a build of the game on the files of FAF's client: what tools/release/linux/scfa-launch is on macOS and Linux.
#
#   cmake -P tools/release/windows/scfa-launch.cmake -- [--show] [--program <file>] [--under <command>]
#         [--own-window] [--] [the game's options...]
#
# --show        prints what it found and ends
# --program     the build of the game to start
# --under       starts the game under that command, split at spaces
# --own-window  in a console window of its own, so that Ctrl+C there reaches only what runs in it
#
# FAF's data folder is SCFA_DATA_DIR or %ProgramData%\FAForever. Its init files read the folders of the game and of the
# vault from the fa_path.lua above them, which FAF's client writes anew when it starts a game. So the game here gets
# init files of its own, in %LocalAppData%\scfa-re\init: they fix those two folders and run FAF's for all else. FAF's
# files and the game data change together, also when the game installs an update and starts again: a copy would be old.
# The exit status is the program's.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/ScfaDelete.cmake")

function(fail)
  list(JOIN ARGN "\n  " text)
  message("${text}")
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    cmake_language(EXIT 1)
  endif()
  message(FATAL_ERROR "exit status 1")
endfunction()

# Sets <out> to the string that <name> has in <text>, a Lua file of FAF's client. It ends at the quote it began with.
function(lua_string text name out)
  set(value "")
  set(quoted "\"(([^\"\\\n]|\\\\.)*)\"|'(([^'\\\n]|\\\\.)*)'")
  if(text MATCHES "(^|\n)[ \t]*${name}[ \t]*=[ \t]*(${quoted})")
    string(REGEX REPLACE "\\\\([\"'])" "\\1" value "${CMAKE_MATCH_3}${CMAKE_MATCH_5}")
    string(REGEX REPLACE "^\\\\\\\\\\\\\\\\" "//" value "${value}") # \\server, with both written twice
    string(REGEX REPLACE "\\\\+" "/" value "${value}")
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# ---- Arguments ----

set(show OFF)
set(own_window OFF)
set(program "")
set(under "")
set(options 0) # their number; each is kept in option_<number>, since a list would lose an empty one and split at a ;
set(state before)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(index RANGE ${last})
  set(argument "${CMAKE_ARGV${index}}")
  if(state STREQUAL "before")
    if(argument STREQUAL "--")
      set(state ours)
    endif()
  elseif(state STREQUAL "options")
    set(option_${options} "${argument}")
    math(EXPR options "${options} + 1")
  elseif(state MATCHES "^(program|under)$")
    set(${state} "${argument}")
    set(state ours)
  elseif(argument STREQUAL "--show")
    set(show ON)
  elseif(argument STREQUAL "--own-window")
    set(own_window ON)
  elseif(argument MATCHES "^--(program|under)$")
    set(state "${CMAKE_MATCH_1}")
  elseif(argument STREQUAL "--")
    set(state options)
  else()
    fail("scfa-launch.cmake does not know ${argument}.")
  endif()
endforeach()

# ---- The files ----

if(NOT "$ENV{SCFA_DATA_DIR}" STREQUAL "")
  file(TO_CMAKE_PATH "$ENV{SCFA_DATA_DIR}" data)
else()
  file(TO_CMAKE_PATH "$ENV{ProgramData}/FAForever" data)
endif()
set(once "FAF's client writes it when it starts a game or a replay: do that once (https://faforever.com),"
  "or name another data folder of that client in SCFA_DATA_DIR.")
foreach(file bin/init_faf.lua fa_path.lua)
  if(NOT EXISTS "${data}/${file}")
    fail("FAF's file is missing: ${data}/${file}" ${once})
  endif()
endforeach()
string(REGEX REPLACE "[[*?]" "[\\0]" pattern "${data}")
file(GLOB packages "${pattern}/gamedata/*.nx2")
if(NOT packages)
  fail("FAF's game data is missing: no *.nx2 file in ${data}/gamedata" ${once})
endif()
file(READ "${data}/fa_path.lua" text)
lua_string("${text}" fa_path forged_alliance)
lua_string("${text}" custom_vault_path vault)
if(NOT IS_DIRECTORY "${forged_alliance}/gamedata")
  fail("Forged Alliance is not where FAF's client says: ${forged_alliance}" "Set its folder in FAF's client.")
endif()
if(show)
  if(NOT vault)
    set(vault "(none: the game uses My Games in your documents)")
  endif()
  foreach(line "game:            ${program}" "Forged Alliance: ${forged_alliance}" "FAF data:        ${data}"
      "vault:           ${vault}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${line}")
  endforeach()
  return()
endif()

# ---- The game ----

if(NOT EXISTS "${program}")
  fail("The game is not built: ${program}")
endif()

# The game reads its fa_path.lua as Lua and, line by line, as text: a line for each folder, in double quotes.
set(paths "pcall(dofile, \"${data}/fa_path.lua\") -- the version, for the log\nfa_path = \"${forged_alliance}\"\n")
if(vault)
  string(APPEND paths "custom_vault_path = \"${vault}\"\n")
elseif(NOT text MATCHES "custom_vault_path")
  string(APPEND paths "custom_vault_path = nil\n")
endif()
# One folder for each choice of these, never changed once it is there. The files are read-only for the game too: after an
# update it copies FAF's new init files over the ones that it started from. Every featured mod's is here, since the
# launcher starts the game again on the one that it needs.
file(GLOB names RELATIVE "${data}/bin" "${pattern}/bin/init_*.lua")
set(runs "dofile(\"${data}/bin/<name>\")\n")
string(SHA256 key "${paths}${runs}${names}")
string(SUBSTRING "${key}" 0 32 key)
file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/scfa-re/init" folders)
set(init "${folders}/${key}")
if(NOT EXISTS "${init}")
  string(RANDOM LENGTH 12 number)
  set(new "${folders}/new-${number}")
  scfa_mark(failed "${new}")
  file(WRITE "${new}/fa_path.lua" "${paths}")
  foreach(name IN LISTS names)
    string(REPLACE "<name>" "${name}" run "${runs}")
    file(WRITE "${new}/bin/${name}" "${run}")
  endforeach()
  file(CHMOD_RECURSE "${new}/bin" "${new}/fa_path.lua" FILE_PERMISSIONS OWNER_READ
    DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  scfa_move(failed "${new}" "${init}")
  if(NOT EXISTS "${init}")
    fail("Cannot make ${init}: ${failed}")
  elseif(NOT failed EQUAL 0) # another start made it meanwhile
    scfa_delete(kept "${folders}" "${new}")
  endif()
endif()
# What the init files take from beside the bin folder: the game data, co-op's movies and voices, the maps and mods
# without a vault. As junctions, since Windows lets only some users make symbolic links. cmd reads the variables last, so
# the names in them may hold any character, which PowerShell 5.1 does not allow for the target.
foreach(folder gamedata movies sounds user)
  if(IS_DIRECTORY "${data}/${folder}" AND NOT EXISTS "${init}/${folder}")
    set(link "${init}/${folder}")
    set(target "${data}/${folder}")
    cmake_path(NATIVE_PATH link link)
    cmake_path(NATIVE_PATH target target)
    set(ENV{SCFA_LINK} "\"${link}\"")
    set(ENV{SCFA_TARGET} "\"${target}\"")
    execute_process(COMMAND cmd /d /v:on /c mklink /j !SCFA_LINK! !SCFA_TARGET! OUTPUT_QUIET ERROR_VARIABLE why)
    if(NOT EXISTS "${init}/${folder}") # else another start made it meanwhile
      fail("Cannot link ${init}/${folder} to ${data}/${folder}:" "${why}")
    endif()
  endif()
endforeach()
get_filename_component(program "${program}" ABSOLUTE)
string(REPLACE " " ";" under "${under}")
if(under)
  list(GET under 0 first)
  find_program(found "${first}" NO_CACHE)
  if(NOT found)
    fail("${first} is not installed: `scfa health` says how to get it.")
  endif()
endif()
# A quoted variable is one argument, whatever is in it. Only the variables' names are read as code.
set(command "${under} \"\${program}\" /init \"\${init}/bin/init_faf.lua\"")
set(typed "${program}${init}")
set(number 0)
while(number LESS options)
  string(APPEND command " \"\${option_${number}}\"")
  string(APPEND typed "${option_${number}}")
  math(EXPR number "${number} + 1")
endwhile()
if(own_window)
  # cmd, which `start` belongs to, would read these characters itself.
  if(typed MATCHES "[&|<>^%\"]")
    fail("The debugger's window cannot take an option or a folder with one of & | < > ^ % or a quote.")
  endif()
  # `start` takes the first word in quotes for the title, and only the space brings the quotes.
  string(PREPEND command "cmd /d /c start \"scfa-re debugger\" /wait ")
endif()
cmake_language(EVAL CODE "execute_process(COMMAND ${command} RESULT_VARIABLE status)")
if(NOT status EQUAL 0)
  if(status MATCHES "^-?[0-9]+$" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    cmake_language(EXIT "${status}")
  endif()
  message(FATAL_ERROR "The game ended with: ${status}")
endif()
