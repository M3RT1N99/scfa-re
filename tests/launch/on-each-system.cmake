# The command as a person types it, on a real macOS, Linux and Windows: `./scfa path` once, and from then on plain
# `scfa` in each shell. .github/workflows/command.yml runs it on the three:
#
#   cmake -P tests/launch/on-each-system.cmake
#
# It is for a computer of its own, not for a developer's. On macOS and Linux it takes a home folder of its own below
# <build>/, on Windows the user's PATH is in the registry: it changes it and puts it back. It starts no build and no game.
# It says for each line below whether it holds, and fails after the last one when any does not.
#
# GUARDED(behaviour): each line of it, and that it runs on the three systems.
#   Why: the rules in this folder read the files on one system. That a shell finds the command, that `path` changes what
#     the next terminal reads and that nothing is left after `--remove` shows only where somebody types it.
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/CommandRules.cpp asks for the workflow and its systems.
#   To change it: a new shell or system gets lines of its own; none goes.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)

get_filename_component(SOURCE "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT "$ENV{GITHUB_ACTIONS}" STREQUAL "true")
  message(FATAL_ERROR "This changes the user's PATH, so it runs on GitHub's computers only.")
endif()
set(WORK "${SOURCE}/build/on-each-system")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/outside")
set(WRONG 0)

# Says whether <what> holds: <text> has to match <pattern>.
function(expect what text pattern)
  if("${text}" MATCHES "${pattern}")
    message("ok: ${what}")
  else()
    message("WRONG: ${what}\n  expected: ${pattern}\n  got: ${text}")
    math(EXPR number "${WRONG} + 1")
    set(WRONG "${number}" PARENT_SCOPE)
  endif()
endfunction()

# Another checkout, of which `scfa` runs only the files that it looks for: it says its name and its arguments.
set(second "${WORK}/a second one")
file(WRITE "${second}/cmake/launch/scfa.cmake" "")
file(MAKE_DIRECTORY "${second}/src/deep")
file(WRITE "${second}/scfa" "#!/bin/sh\necho \"the second one: $*\"\n")
file(CONFIGURE OUTPUT "${second}/scfa.cmd" CONTENT "@echo the second one: %*\n" NEWLINE_STYLE CRLF)

# ---- The shells of this system, as a new terminal starts them ----

if(CMAKE_HOST_WIN32)
  function(registry out name)
    execute_process(COMMAND powershell -NoProfile -NonInteractive -Command "[Console]::OutputEncoding = [Text.Encoding]::UTF8
[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment').GetValue('${name}', '', 'DoNotExpandEnvironmentNames')"
      OUTPUT_VARIABLE text OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    set(${out} "${text}" PARENT_SCOPE)
  endfunction()
  set(shells cmd powershell pwsh bash)
  set(first cmd /d /c "scfa path")
  find_program(git_bash bash PATHS "C:/Program Files/Git/bin" NO_DEFAULT_PATH REQUIRED)
  # What a new terminal has: the PATH of the computer and that of the user.
  function(type out shell folder)
    registry(path Path)
    registry(checkout SCFA_CHECKOUT)
    if(shell STREQUAL "cmd")
      set(command cmd /d /c "${ARGN}")
    elseif(shell STREQUAL "bash")
      set(command "${git_bash}" -c "${ARGN}")
    else()
      set(command ${shell} -NoProfile -NonInteractive -Command "${ARGN}\nexit $LASTEXITCODE")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env "PATH=$ENV{PATH};${path}" "SCFA_CHECKOUT=${checkout}" ${command}
      WORKING_DIRECTORY "${folder}" RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
    set(${out} "${status} ${text}" PARENT_SCOPE)
  endfunction()
  registry(before Path)
  set(folder "$ENV{LOCALAPPDATA}/scfa-re/bin")
else()
  set(home "${WORK}/a home")
  file(MAKE_DIRECTORY "${home}")
  set(ENV{HOME} "${home}")
  unset(ENV{ZDOTDIR})
  unset(ENV{XDG_CONFIG_HOME})
  set(shells bash zsh fish) # sh gets the PATH of the one that starts it
  set(first ./scfa path)
  # A terminal of a Mac starts login shells, one of Linux does not.
  function(type out shell folder)
    set(login "")
    if(CMAKE_HOST_APPLE)
      set(login -l)
    endif()
    execute_process(COMMAND "${shell}" ${login} -i -c "${ARGN}" WORKING_DIRECTORY "${folder}"
      RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
    set(${out} "${status} ${text}" PARENT_SCOPE)
  endfunction()
  set(folder "${home}/.local/bin")
endif()

# ---- path ----

foreach(shell IN LISTS shells)
  find_program(there_${shell} "${shell}")
  if(NOT there_${shell})
    expect("${shell} is on this computer" "" "yes")
    continue()
  endif()
  if(NOT CMAKE_HOST_WIN32)
    file(REMOVE_RECURSE "${home}")
    file(MAKE_DIRECTORY "${home}")
    set(ENV{SHELL} "${there_${shell}}")
  endif()
  type(text "${shell}" "${SOURCE}" "scfa help")
  if(NOT shell STREQUAL "cmd") # it alone looks into the current folder
    expect("${shell}: before `path` nothing is found" "${text}" "^[1-9]|is not recognized") # PowerShell sets no status then
  endif()

  execute_process(COMMAND ${first} WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE status OUTPUT_VARIABLE text
    ERROR_VARIABLE text)
  expect("${shell}: `path` says that a new terminal is needed" "${status} ${text}" "^0 .*[Oo]pen a new terminal")
  type(text "${shell}" "${SOURCE}" "scfa help")
  expect("${shell}: `scfa help` works in the root" "${text}" "^0 .*play")
  type(text "${shell}" "${SOURCE}/src/moho" "scfa help")
  expect("${shell}: and in a folder below it" "${text}" "^0 .*play")
  type(text "${shell}" "${WORK}/outside" "scfa help") # below the build folder, so still inside of the checkout
  expect("${shell}: and in the build folder" "${text}" "^0 .*play")
  if(CMAKE_HOST_WIN32)
    set(elsewhere "$ENV{SystemRoot}")
  else()
    set(elsewhere /)
  endif()
  type(text "${shell}" "${elsewhere}" "scfa help")
  expect("${shell}: outside it works on the checkout of `path`, and says so" "${text}" "^0 .*working in.*play")
  type(text "${shell}" "${second}/src/deep" "scfa play release game")
  expect("${shell}: in another checkout it works on that one" "${text}" "^0 .*the second one: play release game")
  type(text "${shell}" "${SOURCE}" "scfa no-such-command")
  expect("${shell}: a wrong name ends with 2" "${text}" "^2 .*no-such-command")

  type(text "${shell}" "${SOURCE}" "scfa path --remove")
  expect("${shell}: `path --remove` works" "${text}" "^0 ")
  file(GLOB left "${folder}/scfa*")
  expect("${shell}: and leaves no program" "<${left}>" "^<>$")
  if(CMAKE_HOST_WIN32)
    registry(now Path)
    registry(checkout SCFA_CHECKOUT)
    string(REGEX REPLACE ";+$" "" now "${now}")
    string(REGEX REPLACE ";+$" "" was "${before}")
    if(now STREQUAL was AND checkout STREQUAL "")
      set(now "as it was")
    endif()
    expect("${shell}: the user's PATH is as it was" "${now} (${before}) ${checkout}" "^as it was")
  else()
    file(GLOB_RECURSE files LIST_DIRECTORIES OFF "${home}/*" "${home}/.*")
    # The cache of all checkouts, where a command puts the tools that this computer lacks, is no start file.
    list(FILTER files EXCLUDE REGEX "/(\\.cache|Library/Caches)/")
    set(lines "")
    foreach(file IN LISTS files)
      file(STRINGS "${file}" line REGEX "scfa")
      string(APPEND lines "${line}")
    endforeach()
    expect("${shell}: and no line in a start file" "<${lines}>" "^<>$")
  endif()
endforeach()

if(CMAKE_HOST_WIN32) # what else is in PATH stays, but for the folder that an earlier `path` put there
  file(WRITE "${WORK}/tools/scfa.cmd" "@echo mine\r\n")
  file(MAKE_DIRECTORY "${second}/launch")
  file(TO_NATIVE_PATH "${WORK}/tools" tools)
  file(TO_NATIVE_PATH "${second}/launch" earlier)
  set(set_path "[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment', $true).SetValue('Path', \
$env:SCFA_TRIAL, 'ExpandString')")
  set(ENV{SCFA_TRIAL} "${tools};${earlier};${before}")
  execute_process(COMMAND powershell -NoProfile -NonInteractive -Command "${set_path}" COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND ${first} WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)
  registry(now Path)
  string(FIND "${now}" "${tools};" stays)
  string(FIND "${now}" "${earlier}" gone)
  expect("`path` leaves a folder with other commands in PATH" "${stays} ${now}" "^[0-9]")
  expect("and takes the folder launch of a checkout out" "${gone} ${now}" "^-1 ")
  execute_process(COMMAND cmd /d /c "scfa path --remove" WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)
  set(ENV{SCFA_TRIAL} "${before}")
  execute_process(COMMAND powershell -NoProfile -NonInteractive -Command "${set_path}" COMMAND_ERROR_IS_FATAL ANY)
endif()

# The program that `path` made when the command was called scfa-re goes, and somebody else's of that name stays.
foreach(head IN ITEMS "Made by `scfa-re path`" "mine")
  file(WRITE "${folder}/scfa-re" "#!/bin/sh\n# ${head}; it finds the checkout\n")
  execute_process(COMMAND ${first} WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)
  set(there gone)
  if(EXISTS "${folder}/scfa-re")
    set(there there)
  endif()
  if(head STREQUAL "mine")
    expect("a program scfa-re that `path` did not make stays" "${there}" "^there$")
  else()
    expect("the program scfa-re of an earlier `path` goes" "${there}" "^gone$")
  endif()
  file(REMOVE "${folder}/scfa-re")
  execute_process(COMMAND ${first} --remove WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)
endforeach()

# Somebody's own program of that name stays, and `path` changes nothing.
file(WRITE "${folder}/scfa" "mine\n")
execute_process(COMMAND ${first} WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE status OUTPUT_VARIABLE text
  ERROR_VARIABLE text)
file(READ "${folder}/scfa" now)
expect("`path` replaces no program that it did not make" "${status} ${text} ${now}" "^1 .*Nothing was changed.*mine")
file(REMOVE "${folder}/scfa")

# The program of an earlier version looked for files that are gone now: `path` in the same checkout writes it anew.
execute_process(COMMAND ${first} WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)
file(READ "${folder}/scfa" right)
string(REPLACE "cmake/launch/" "gone/" old "${right}")
file(WRITE "${folder}/scfa" "${old}")
execute_process(COMMAND ${first} WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)
file(READ "${folder}/scfa" now)
set(same no)
if(now STREQUAL right AND NOT old STREQUAL right)
  set(same yes)
endif()
expect("`path` writes its program anew when an earlier version made it" "${same}" "^yes$")
execute_process(COMMAND ${first} --remove WORKING_DIRECTORY "${SOURCE}" OUTPUT_QUIET)

# ---- Every command ----

# What a computer of GitHub lacks, by the words with which the command has to say it. Every other command has to run.
set(REFUSES_health "has no --dry-run: it changes nothing")
set(REFUSES_update "folders of the game were not all found")
file(GLOB_RECURSE files RELATIVE "${SOURCE}/cmake/launch/commands" "${SOURCE}/cmake/launch/commands/*.cmake")
foreach(file IN LISTS files)
  string(REGEX REPLACE "\\.cmake$" "" command "${file}")
  string(REPLACE "/" ";" words "${command}")
  string(REPLACE "/" " " command "${command}")
  if(CMAKE_HOST_WIN32)
    set(helped cmd /d /c "scfa help ${command}")
  else()
    set(helped ./scfa help ${words})
  endif()
  execute_process(COMMAND ${helped} WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE status OUTPUT_VARIABLE text
    ERROR_VARIABLE text)
  string(REPLACE " " " .*" shown "${command}") # the way stands between the verb and its part: `test dev replays`
  expect("`help ${command}` explains it" "${status} ${text}" "^0 .*${shown}.*Example:")
  # A command that needs to know how runs with each way, and without one says so. The way stands behind the verb:
  # `test dev replays`.
  file(STRINGS "${SOURCE}/cmake/launch/commands/${file}" first LIMIT_COUNT 1)
  list(POP_FRONT words verb)
  set(ways "")
  if(first MATCHES "^# ${verb} ([a-z]+(\\|[a-z]+)+) ")
    string(REPLACE "|" ";" ways "${CMAKE_MATCH_1}")
  elseif(first MATCHES "^# ${verb} <how> ")
    set(ways dev)
  endif()
  string(REPLACE " " "_" name "${command}")
  foreach(way IN LISTS ways ITEMS none)
    set(refusal "")
    if(NOT way STREQUAL "none")
      set(typed ${verb} ${way} ${words})
    else()
      set(typed ${verb} ${words})
      if(ways)
        set(refusal "(needs to know how|How comes before what)")
      endif()
    endif()
    string(REPLACE ";" " " said "${typed}")
    if(CMAKE_HOST_WIN32)
      set(started cmd /d /c "scfa ${said} --dry-run")
    else()
      set(started ./scfa ${typed} --dry-run)
    endif()
    execute_process(COMMAND ${started} WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE status OUTPUT_VARIABLE text
      ERROR_VARIABLE text)
    if(refusal STREQUAL "" AND NOT status EQUAL 0 AND DEFINED REFUSES_${name})
      set(refusal "${REFUSES_${name}}")
    endif()
    if(refusal)
      expect("`${said} --dry-run` says what it lacks" "${status} ${text}" "^[12] .*${refusal}")
    else()
      expect("`${said} --dry-run` runs" "${status} ${text}" "^0 ")
    endif()
    string(FIND "${text}" "CMake Error" fault)
    expect("and no script of it fails" "${fault} ${text}" "^-1 ")
  endforeach()
endforeach()

# ---- A stretch of a recorded game ----

# Each as <words>=<what the first line says>.
foreach(form
    "--from 1325=beat 1325 to the end of the game"
    "--to 1325=beats 0 to 1325 "
    "--from 2:12 --for 20=beats 1320 to 1340 "
    "--to 2m14s --for 2s=beats 1320 to 1340 "
    "--around 133s --for 20=beats 1320 to 1340 ")
  string(REGEX MATCH "^([^=]*)=(.*)$" _ "${form}")
  set(options "${CMAKE_MATCH_1}")
  set(meaning "${CMAKE_MATCH_2}")
  if(CMAKE_HOST_WIN32)
    set(started cmd /d /c "scfa test release replays --dry-run 28013263 ${options}")
  else()
    string(REPLACE " " ";" words "${options}")
    set(started ./scfa test release replays --dry-run 28013263 ${words})
  endif()
  execute_process(COMMAND ${started} WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE status OUTPUT_VARIABLE text
    ERROR_VARIABLE text)
  expect("`test replays ${options}` means the right beats" "${status} ${text}" "Looking at ${meaning}")
endforeach()

# ---- What the Linux toolchain reads in a checkout of Git for Windows ----

if(NOT CMAKE_HOST_WIN32)
  file(READ "${SOURCE}/cmake/settings/tools.cmake" pins)
  string(REPLACE "\n" "\r\n" pins "${pins}")
  file(WRITE "${WORK}/tools.cmake" "${pins}")
  foreach(pins IN ITEMS "${SOURCE}/cmake/settings/tools.cmake" "${WORK}/tools.cmake")
    execute_process(COMMAND bash -c "tools=$1
      eval \"$(sed -n '/^tool() {/,/^}/p' tools/linux/toolchain.sh)\"
      tool LINUX llvm SIGNED; tool ALL cmake RELEASE" - "${pins}" WORKING_DIRECTORY "${SOURCE}"
      OUTPUT_VARIABLE read ERROR_VARIABLE read)
    expect("toolchain.sh reads the versions and the key, with each kind of line end" "${read}"
      "^[0-9A-F]+\n[0-9]+[.][0-9.]+\n$")
  endforeach()
endif()

# ---- What `test races` leaves in WSL ----

# The Linux here is as good as the one in WSL. Each of the two sleeps until it is ended or the computer is gone.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  set(ends "${SOURCE}/cmake/launch/systems/wsl-programs.sh")
  string(RANDOM LENGTH 12 mark)
  execute_process(COMMAND sh -c "SCFA_WSL_RUN=${mark}a-1 sleep 100000 > /dev/null 2>&1 &
    SCFA_WSL_RUN=${mark}b-1 sleep 100001 > /dev/null 2>&1 &")
  execute_process(COMMAND sh "${ends}" ${mark}a- RESULT_VARIABLE status OUTPUT_VARIABLE ended ERROR_VARIABLE left)
  execute_process(COMMAND sh "${ends}" ${mark}a- OUTPUT_VARIABLE again)
  execute_process(COMMAND sh "${ends}" ${mark}b- OUTPUT_VARIABLE others)
  expect("what has our mark is ended, and the program of another stays" "${status}|${ended}|${left}|${again}|${others}"
    "^0[|][0-9]+ sleep\n[|][|][|][0-9]+ sleep\n$")
endif()

if(WRONG GREATER 0)
  message(FATAL_ERROR "${WRONG} of these do not hold, see above.")
endif()
