# The steps that the commands of scfa-re are made of. SCFA_ROOT is the checkout, SCFA_HOST this machine as
# <os>-<arch>, SCFA_DRY_RUN is ON when nothing may run, and SCFA_SHORT is ON for the short output.

include("${SCFA_ROOT}/cmake/ScfaDelete.cmake")
include("${SCFA_ROOT}/cmake/ScfaLock.cmake")
include("${SCFA_ROOT}/cmake/ScfaLongLists.cmake")
include("${SCFA_ROOT}/cmake/ScfaTools.cmake")
include("${SCFA_ROOT}/cmake/launch/failures.cmake")
include("${SCFA_ROOT}/cmake/launch/parts.cmake")
include("${SCFA_ROOT}/cmake/launch/profiles.cmake")
include("${SCFA_ROOT}/cmake/launch/configured.cmake")

# ---- Arguments ----

# A CMake list loses an empty argument, and ";", "[", "]" and "\" mean something in it. From the command line to where
# an argument is used, a control character stands for each.
string(ASCII 1 SCFA_EMPTY)
string(ASCII 2 SCFA_SEMICOLON)
string(ASCII 3 SCFA_OPEN)
string(ASCII 4 SCFA_CLOSE)
string(ASCII 5 SCFA_BACKSLASH)

# Sets <out> to <argument> as a list can hold it.
function(scfa_pack out argument)
  if(argument STREQUAL "")
    set(argument "${SCFA_EMPTY}")
  endif()
  string(REPLACE ";" "${SCFA_SEMICOLON}" argument "${argument}")
  string(REPLACE "[" "${SCFA_OPEN}" argument "${argument}")
  string(REPLACE "]" "${SCFA_CLOSE}" argument "${argument}")
  string(REPLACE "\\" "${SCFA_BACKSLASH}" argument "${argument}")
  set(${out} "${argument}" PARENT_SCOPE)
endfunction()

# Sets <out> to <text> as it was before scfa_pack.
function(scfa_unpack out text)
  string(REPLACE "${SCFA_EMPTY}" "" text "${text}")
  string(REPLACE "${SCFA_SEMICOLON}" ";" text "${text}")
  string(REPLACE "${SCFA_OPEN}" "[" text "${text}")
  string(REPLACE "${SCFA_CLOSE}" "]" text "${text}")
  string(REPLACE "${SCFA_BACKSLASH}" "\\" text "${text}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# ---- Words and endings ----

# Ends the script with <status>, or with 1 when CMake cannot choose the status or <status> is no number, but the name
# of the signal that ended a program.
function(scfa_exit status)
  if(NOT status MATCHES "^[0-9]+$")
    set(status 1)
  endif()
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    cmake_language(EXIT "${status}")
  elseif(NOT status EQUAL 0)
    message(FATAL_ERROR "exit status ${status}")
  endif()
endfunction()

# Refuses the arguments of <command>: says <text> and where its arguments are explained.
function(scfa_refuse command text)
  scfa_unpack(text "${text}")
  message("${text}\nIts arguments: ${SCFA_COMMAND} help ${command}")
  scfa_exit(2)
endfunction()

# ---- Programs ----

# They print one line for each program that runs: its name or path, and its whole command. A system's file sets others.
set(SCFA_RUNNING_PROGRAMS ps -A -o comm=)
set(SCFA_RUNNING_COMMANDS ps -A -ww -o args=)

# Sets <out> to how `scfa` works in every folder, "" when it does already.
function(scfa_path_hint out)
  set(${out} "" PARENT_SCOPE)
  find_program(in_path NAMES ${SCFA_COMMAND_NAME}.cmd ${SCFA_COMMAND_NAME} PATHS ENV PATH NO_DEFAULT_PATH NO_CACHE)
  if(NOT in_path)
    set(${out} "`${SCFA_COMMAND_ALONE} path` makes `scfa` work in every folder" PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to what <name> is called on this system: a system's file sets SCFA_PROGRAM_<name> where that is another
# name, or a path.
function(scfa_program name out)
  if(DEFINED SCFA_PROGRAM_${name})
    set(name "${SCFA_PROGRAM_${name}}")
  endif()
  set(${out} "${name}" PARENT_SCOPE)
endfunction()

# Sets <out> to the command of the other arguments with the program's name on this system.
function(scfa_command out program)
  scfa_program("${program}" program)
  set(${out} "${program}" ${ARGN} PARENT_SCOPE)
endfunction()

# Sets <out> to the arguments as one line that this machine's shell reads back as the same arguments: a POSIX one, or
# cmd where scfa.cmake sets SCFA_CMD_QUOTES.
function(scfa_command_line out)
  set(line "")
  foreach(index RANGE 1 ${ARGC})
    if(index EQUAL ARGC)
      break()
    endif()
    scfa_unpack(word "${ARGV${index}}")
    if(SCFA_CMD_QUOTES)
      if(NOT word MATCHES "^[A-Za-z0-9_./:=+@\\-]+$")
        string(REPLACE "\"" "\\\"" word "${word}")
        set(word "\"${word}\"")
      endif()
    elseif(NOT word MATCHES "^[A-Za-z0-9_./:=,+@%-]+$")
      string(REPLACE "'" "'\\''" word "${word}")
      set(word "'${word}'")
    endif()
    string(APPEND line " ${word}")
  endforeach()
  string(STRIP "${line}" line)
  set(${out} "${line}" PARENT_SCOPE)
endfunction()

# Ends the script when an argument is a word that execute_process would read as its own: `test -R COMMAND cmake` would
# start a second program.
function(scfa_refuse_cmake_words)
  foreach(argument IN LISTS ARGN)
    if(argument MATCHES "^(COMMAND(_ECHO|_ERROR_IS_FATAL)?|WORKING_DIRECTORY|TIMEOUT|ENCODING|RESULTS?_VARIABLE|\
(ECHO_)?(OUTPUT|ERROR)_VARIABLE|(INPUT|OUTPUT|ERROR)_FILE|(OUTPUT|ERROR)_(QUIET|STRIP_TRAILING_WHITESPACE))$")
      message("CMake cannot hand on the word ${argument}. In a regular expression, write (${argument}).")
      scfa_exit(2)
    endif()
  endforeach()
endfunction()

# Prints a command, runs it in the checkout's root and sets <status_out> to its exit status. All that it writes is
# shown: it is what the person asked for, or a few lines, or has a short form of its own.
function(scfa_try status_out)
  scfa_try_logged(status "" "" ${ARGN})
  set(${status_out} "${status}" PARENT_SCOPE)
endfunction()

set(SCFA_PROGRESS_SECONDS 120)

# Runs the command <...> with its output in the file <file> of the checkout, and says every two minutes how far it is:
# in a workflow nobody can read the file before the step has ended. Sets <out> to the status.
function(scfa_run_with_progress out file name)
  set(log "${SCFA_ROOT}/${file}")
  file(WRITE "${log}.started" "")
  file(WRITE "${log}.status" "")
  # A script of its own runs the command, so that the reader beside it sees by a lock when it has ended, or died.
  set(words "")
  foreach(argument IN LISTS ARGN)
    scfa_unpack(argument "${argument}")
    set(equals "=")
    while(argument MATCHES "\\]${equals}\\]") # so that no argument ends its own bracket
      string(APPEND equals "=")
    endwhile()
    string(APPEND words "\n  [${equals}[${argument}]${equals}]")
  endforeach()
  file(WRITE "${log}.cmake" "file(LOCK \"${log}.running\" TIMEOUT 0 RESULT_VARIABLE held)
if(NOT held EQUAL 0)
  file(WRITE \"${log}.started\" no)
  message(FATAL_ERROR \"A run that was ended still writes ${log}\")
endif()
file(WRITE \"${log}.started\" yes)
execute_process(COMMAND${words}
  WORKING_DIRECTORY \"${SCFA_ROOT}\" RESULT_VARIABLE status OUTPUT_FILE \"${log}\" ERROR_FILE \"${log}\")
file(WRITE \"${log}.status\" \"\${status}\")
")
  execute_process(COMMAND "${CMAKE_COMMAND}" -P "${log}.cmake"
    COMMAND "${CMAKE_COMMAND}" "-DLOG=${log}" "-DNAME=${name}" "-DSECONDS=${SCFA_PROGRESS_SECONDS}"
      -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/progress.cmake"
    RESULTS_VARIABLE results)
  file(READ "${log}.status" status)
  list(GET results 0 ran)
  if(NOT ran EQUAL 0) # the log is another run's, and so would be the status
    set(status 1)
  elseif(status STREQUAL "")
    set(status "ended before its command did")
  endif()
  set(${out} "${status}" PARENT_SCOPE)
endfunction()

# The same as scfa_try for a program that writes much, like a build. This is the one place that decides how much of it is shown.
# In the short form all of it goes to tmp/logs/<log>.log, which the next run writes anew. One line names that file, one
# says how the command ended and how long it took, and what failed (cmake/launch/failures.cmake) comes between the two.
# While the command runs its log is locked, against the same command in another terminal and against `clean`.
# If <text_out> is not "", it is set to the command's standard output, which is shown too.
function(scfa_try_logged status_out log text_out)
  scfa_command(command ${ARGN})
  scfa_command_line(line ${command})
  set(status 0)
  set(text "")
  set(file "")
  set(output "")
  if(log AND SCFA_SHORT AND NOT SCFA_DRY_RUN)
    set(file "tmp/logs/${log}.log")
    scfa_lock("${file}")
    set(output "OUTPUT_FILE \"\${SCFA_ROOT}/\${file}\" ERROR_FILE \"\${SCFA_ROOT}/\${file}\"")
  elseif(text_out)
    set(output "OUTPUT_VARIABLE text ECHO_OUTPUT_VARIABLE")
  endif()
  if(NOT file AND (SCFA_DRY_RUN OR NOT SCFA_SHORT))
    scfa_print("> ${line}")
  endif()
  string(TIMESTAMP start "%s")
  if(NOT SCFA_DRY_RUN)
    list(GET command 0 program)
    if(program STREQUAL "cmake" OR program STREQUAL "ctest")
      # The CMake this script runs in, whatever PATH names.
      get_filename_component(bin "${CMAKE_COMMAND}" DIRECTORY)
      list(REMOVE_AT command 0)
      list(PREPEND command "${bin}/${program}")
    endif()
    scfa_refuse_cmake_words(${command})
    # A quoted variable is one argument, whatever is in it. Only the variables' names are read as code.
    set(arguments "")
    set(count 0)
    foreach(argument IN LISTS command)
      scfa_unpack(argument_${count} "${argument}")
      string(APPEND arguments " \"\${argument_${count}}\"")
      math(EXPR count "${count} + 1")
    endforeach()
    if(file AND DEFINED ENV{GITHUB_ACTIONS})
      scfa_run_with_progress(status "${file}" "${log}" ${command})
    else()
      cmake_language(EVAL CODE "execute_process(COMMAND ${arguments} WORKING_DIRECTORY \"\${SCFA_ROOT}\"
        RESULT_VARIABLE status ${output})")
    endif()
  endif()
  if(file)
    string(TIMESTAMP end "%s")
    math(EXPR seconds "${end} - ${start}")
    set(result "${log}")
    string(REGEX REPLACE "^${SCFA_HOST}-" "" result "${result}")
    if(EXISTS "${SCFA_ROOT}/${file}") # else somebody deleted it
      file(READ "${SCFA_ROOT}/${file}" text)
    endif()
    # A success is "100% tests passed out of 9" or "100% tests passed, 0 tests failed out of 9", by the version of ctest.
    if(text MATCHES "[0-9]+% tests passed(, ([0-9]+) tests? failed)? out of ([0-9]+)")
      if(CMAKE_MATCH_2)
        string(APPEND result ", ${CMAKE_MATCH_2} of ${CMAKE_MATCH_3} tests")
      else()
        string(APPEND result ", ${CMAKE_MATCH_3} tests")
      endif()
    endif()
    string(APPEND result " (${seconds} s)")
    if(status EQUAL 0)
      set_property(GLOBAL APPEND PROPERTY SCFA_DONE "${result}") # scfa.cmake says it once, at the end
    else()
      set(SCFA_FAILURES_BRIEF 10)
      if(DEFINED ENV{GITHUB_ACTIONS})
        set(SCFA_FAILURES_BRIEF 0) # whole, as nobody can open a log that stays on GitHub's machine
      endif()
      set(failures "")
      if(NOT text STREQUAL "")
        scfa_failures(failures "${SCFA_ROOT}/${file}")
        string(REPLACE "\n" "\n  " failures "\n${failures}")
      endif()
      scfa_print("failed: ${result}. Log: ${file}${failures}")
    endif()
    scfa_unlock("${file}")
  endif()
  set(${status_out} "${status}" PARENT_SCOPE)
  if(text_out)
    set(${text_out} "${text}" PARENT_SCOPE)
  endif()
endfunction()

# Prints <text>, which explains and asks for nothing: for a person at a terminal, or before a dry run's steps. A script or
# an agent reads each line at a price: docs/rules/a-program-prints-only-what-one-acts-on.md
function(scfa_note text)
  if(NOT SCFA_SHORT OR SCFA_DRY_RUN)
    scfa_print("${text}")
  endif()
endfunction()

# Sets <out> to the text that names a command that failed with <status>, followed by <hint>, which may be "".
function(scfa_failure out status hint)
  if(SCFA_SHORT) # which step failed stands above, with its log
    string(REGEX REPLACE "^.*(Only [^\n]*again: )" "\\1" hint "${hint}")
    set(${out} "${hint}" PARENT_SCOPE)
    return()
  endif()
  scfa_command(command ${ARGN})
  scfa_command_line(line ${command})
  string(STRIP "Failed (${status}): ${line}\n${hint}" text)
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# Ends the script with the <status> of a command that failed, after that text.
function(scfa_failed status hint)
  scfa_failure(text "${status}" "${hint}" ${ARGN})
  message("${text}")
  scfa_exit("${status}")
endfunction()

# Runs a command that must succeed. <hint>, which may be "", tells what to do when it fails.
function(scfa_run hint)
  scfa_run_logged("${hint}" "" ${ARGN})
endfunction()

# The same for a program that writes much; <log> as for scfa_try_logged.
function(scfa_run_logged hint log)
  if(ARGV2 STREQUAL "python3" AND NOT SCFA_DRY_RUN) # an older one fails somewhere in the script, and does not say why
    scfa_program(python3 python)
    scfa_install_command(python install)
    scfa_python_lacks(lacks "${python}" "${install}")
    if(lacks)
      message("This needs ${lacks}")
      scfa_exit(1)
    endif()
  endif()
  scfa_try_logged(status "${log}" "" ${ARGN})
  if(NOT status EQUAL 0)
    scfa_failed("${status}" "${hint}" ${ARGN})
  endif()
endfunction()

# ---- Deleting ----

# Prints and deletes the paths <...> of the checkout, and sets <kept> like scfa_delete.
function(scfa_remove_or_tell kept)
  set(lines "")
  scfa_command_line(line cmake -E rm -rf ${ARGN})
  scfa_print("> ${line}")
  set(index 1)
  while(index LESS ARGC AND NOT SCFA_DRY_RUN) # not a list, which a `;` in a path would cut
    scfa_delete(line "${SCFA_ROOT}" "${SCFA_ROOT}/${ARGV${index}}")
    string(APPEND lines "\n${line}")
    math(EXPR index "${index} + 1")
  endwhile()
  string(STRIP "${lines}" lines)
  set(${kept} "${lines}" PARENT_SCOPE)
endfunction()

# The same for what must go before this command can go on.
function(scfa_remove)
  scfa_remove_or_tell(kept ${ARGN})
  if(kept)
    message("${kept}")
    scfa_exit(1)
  endif()
endfunction()

# Prints and does it: the file or folder <from> of the checkout gets the name <to>, which nothing has yet.
function(scfa_rename from to)
  scfa_command_line(line cmake -E rename "${from}" "${to}")
  scfa_print("> ${line}")
  if(NOT SCFA_DRY_RUN)
    scfa_move(failed "${SCFA_ROOT}/${from}" "${SCFA_ROOT}/${to}")
    if(failed)
      message("${from} stays: ${failed}")
      scfa_exit(1)
    endif()
  endif()
endfunction()

# Makes the folder <folder> of the checkout, which is in tmp/, one in which these commands may write and delete. One
# with files that they did not make gets another name, because the person who made it may need them.
function(scfa_own_folder folder)
  set(path "${SCFA_ROOT}/${folder}")
  if(SCFA_DRY_RUN)
    return()
  endif()
  scfa_marked(marked "${path}")
  if(marked STREQUAL "here")
    return()
  endif()
  scfa_lock_file(lock "the checkout")
  get_property(before GLOBAL PROPERTY SCFA_LOCKS)
  scfa_lock("the checkout") # another command may be making it at this moment
  scfa_marked(marked "${path}")
  if(NOT marked STREQUAL "here")
    scfa_make_room(failed "${SCFA_ROOT}" "${path}")
    if(NOT failed)
      scfa_mark(failed "${path}")
    endif()
    if(failed)
      message("${folder} cannot be made: ${failed}")
      scfa_exit(1)
    endif()
  endif()
  if(NOT lock IN_LIST before) # else who called this still needs it
    scfa_unlock("the checkout")
  endif()
endfunction()

# ---- Presets ----

# Sets <out> to <field> of the build preset of <profile> on this machine, "" when it does not have the field.
function(scfa_build_preset_field profile field out)
  file(READ "${SCFA_ROOT}/CMakePresets.json" json)
  string(JSON count LENGTH "${json}" buildPresets)
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON name GET "${json}" buildPresets ${index} name)
    if(name STREQUAL "${SCFA_HOST}-${profile}")
      string(JSON value ERROR_VARIABLE missing GET "${json}" buildPresets ${index} ${field})
      if(missing)
        set(value "")
      endif()
      set(${out} "${value}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  message("There is no profile ${profile}: CMakePresets.json has no build preset ${SCFA_HOST}-${profile}.")
  scfa_exit(2)
endfunction()

# Sets <out> to <field> of the configure preset <name>, its own or the first one it inherits.
function(scfa_configure_preset_field name field out)
  file(READ "${SCFA_ROOT}/CMakePresets.json" json)
  string(JSON presets GET "${json}" configurePresets)
  string(JSON count LENGTH "${presets}")
  math(EXPR last "${count} - 1")
  set(names "${name}")
  while(names)
    list(POP_FRONT names name)
    foreach(index RANGE ${last})
      string(JSON candidate GET "${presets}" ${index} name)
      if(candidate STREQUAL name)
        string(JSON value ERROR_VARIABLE missing GET "${presets}" ${index} ${field})
        if(NOT missing)
          string(REPLACE "\${sourceDir}/" "" value "${value}")
          set(${out} "${value}" PARENT_SCOPE)
          return()
        endif()
        string(JSON parents ERROR_VARIABLE missing GET "${presets}" ${index} inherits)
        if(NOT missing) # one name, or an array in the order that counts
          string(REGEX MATCHALL "[A-Za-z0-9_-]+" parents "${parents}")
          list(PREPEND names ${parents})
        endif()
        break()
      endif()
    endforeach()
  endwhile()
  message(FATAL_ERROR "CMakePresets.json gives no ${field} for the profile.")
endfunction()

# Sets <out> to the build folder of <profile>, relative to the root.
function(scfa_build_folder profile out)
  scfa_build_preset_field("${profile}" configurePreset configure)
  scfa_preset_folder("${configure}" folder)
  set(${out} "${folder}" PARENT_SCOPE)
endfunction()

# The same for a configure preset.
function(scfa_preset_folder preset out)
  scfa_configure_preset_field("${preset}" binaryDir folder)
  string(REPLACE "\${presetName}" "${preset}" folder "${folder}")
  set(${out} "${folder}" PARENT_SCOPE)
endfunction()

# Sets <out> to <variable> as configure left it in the build folder <folder>, and <out>_there to whether it is there.
function(scfa_cached folder variable out)
  # Without an encoding a value ends at its first letter outside ASCII.
  set(line "")
  if(EXISTS "${SCFA_ROOT}/${folder}/CMakeCache.txt") # else it was not configured yet
    file(STRINGS "${SCFA_ROOT}/${folder}/CMakeCache.txt" line REGEX "^${variable}:" ENCODING UTF-8)
  endif()
  set(${out}_there OFF PARENT_SCOPE)
  if(line)
    set(${out}_there ON PARENT_SCOPE)
  endif()
  string(REPLACE "\\;" ";" line "${line}") # file(STRINGS) escapes it for a list
  string(REGEX REPLACE "^[^=]*=" "" line "${line}")
  set(${out} "${line}" PARENT_SCOPE)
endfunction()

# Sets <out> to the full name of the build folder <folder>, as Ninja and ctest write it. CMake keeps the letter of a disk
# in lower case there.
function(scfa_full_build_folder folder out)
  scfa_cached("${folder}" CMAKE_CACHEFILE_DIR top)
  if(top MATCHES "^([a-z])(:/.*)$")
    string(TOUPPER "${CMAKE_MATCH_1}" letter)
    set(top "${letter}${CMAKE_MATCH_2}")
  endif()
  set(${out} "${top}" PARENT_SCOPE)
endfunction()

# ---- One command at a time ----

# Sets <out> to the file that is locked for <folder>. It is not in the folder, which `clean` deletes.
function(scfa_lock_file out folder)
  string(REPLACE "/" "-" name "${folder}")
  set(${out} "${SCFA_ROOT}/tmp/locks/${name}" PARENT_SCOPE)
endfunction()

# Waits until no other command works in <folder>, then keeps the others out until scfa_unlock or until this script ends,
# however it ends: two builds in one folder write over each other's files. A folder it has already stays so.
function(scfa_lock folder)
  if(SCFA_DRY_RUN)
    return()
  endif()
  scfa_lock_file(file "${folder}")
  scfa_lock_closed(why "${file}")
  if(why) # to wait would be for good
    message("${folder} is locked by ${why}")
    scfa_exit(1)
  endif()
  scfa_try_lock(other "${file}" "${SCFA_COMMAND_LINE}")
  if(other)
    scfa_print("Waiting for ${other}, which works in ${folder}")
    scfa_wait_for_lock("${file}" "${SCFA_COMMAND_LINE}")
  endif()
  if(folder MATCHES "^tmp/[^/]+")
    scfa_own_folder("${CMAKE_MATCH_0}")
  endif()
endfunction()

# Lets the others into the folders of the arguments again, without arguments into every one.
function(scfa_unlock)
  set(files "")
  foreach(folder IN LISTS ARGN)
    scfa_lock_file(file "${folder}")
    list(APPEND files "${file}")
  endforeach()
  scfa_release_locks(${files})
endfunction()

# Takes the lock of the game's settings: `update` changes them together with the mods, and a game that starts reads both.
function(scfa_lock_settings)
  get_filename_component(folder "${SCFA_GAME_SETTINGS}" DIRECTORY)
  file(MAKE_DIRECTORY "${folder}")
  set(lock "${SCFA_GAME_SETTINGS}.scfa-re-lock")
  scfa_try_lock(other "${lock}" "${SCFA_COMMAND_LINE}")
  if(other)
    message("Waiting for ${other}, which updates the mods")
    scfa_wait_for_lock("${lock}" "${SCFA_COMMAND_LINE}")
  endif()
endfunction()

# ---- How many at once ----

# Sets <threads> to the hardware threads this machine gives us, <memory> to its memory in MiB and <cores> to its cores,
# "" when that is not known. The file of a system where CMake does not see them right, as in a container with limits,
# defines scfa_machine_limits with the same arguments.
function(scfa_machine threads memory cores)
  set(_cores "")
  if(COMMAND scfa_machine_limits)
    scfa_machine_limits(_threads _memory _cores)
  else()
    cmake_host_system_information(RESULT _threads QUERY NUMBER_OF_LOGICAL_CORES)
    cmake_host_system_information(RESULT _memory QUERY TOTAL_PHYSICAL_MEMORY)
    cmake_host_system_information(RESULT _cores QUERY NUMBER_OF_PHYSICAL_CORES)
  endif()
  set(${threads} "${_threads}" PARENT_SCOPE)
  set(${memory} "${_memory}" PARENT_SCOPE)
  set(${cores} "${_cores}" PARENT_SCOPE)
endfunction()

# The memory in MiB for one job of each kind, measured on an Apple M4: a tenth of what a build with ten jobs took at
# most, a tenth of the ten largest tests together, which need the most with ThreadSanitizer, and one recorded game. The
# sum counts, not the largest: a single test takes 5 GB for a moment, and most take 30 MB.
set(SCFA_JOB_KINDS build test replays)
set(SCFA_JOB_MEMORY_build 450)
set(SCFA_JOB_MEMORY_test 820)
set(SCFA_JOB_MEMORY_replays 512)

# Sets <out> to how many jobs of <kind> to run at once, the only place that decides it. One for each hardware thread:
# where a core has two, both together finish more than one alone. Fewer when the memory does not hold them, because a
# machine that swaps finishes later than one with fewer jobs. It is for work that only has to end soon; what measures
# speed runs with nothing beside it.
function(scfa_jobs kind out)
  scfa_machine(jobs memory cores)
  math(EXPR held "${memory} / ${SCFA_JOB_MEMORY_${kind}}")
  if(held LESS jobs)
    set(jobs ${held})
  endif()
  if(jobs LESS 1)
    set(jobs 1)
  endif()
  set(${out} ${jobs} PARENT_SCOPE)
endfunction()

# ---- Building ----

# Sets <out> to what the folder of play keeps about this machine, as -D arguments for scfa_run: the settings that its
# toolchain file reads, such as another compiler, and the folders of the dependencies and of the shared cache. Given
# once to `build release`, they are true for every profile, also what is off or empty: that takes an earlier value back.
function(scfa_machine_settings out)
  scfa_build_folder(play folder)
  scfa_build_preset_field(play configurePreset configure)
  scfa_configure_preset_field("${configure}" toolchainFile toolchain)
  scfa_settings_of(settings "${folder}" "${toolchain}")
  set(${out} "${settings}" PARENT_SCOPE)
endfunction()

# The same for the build folder <folder>, whose toolchain file is <toolchain>.
function(scfa_settings_of out folder toolchain)
  set(settings "")
  if(EXISTS "${SCFA_ROOT}/${folder}/CMakeCache.txt")
    file(READ "${SCFA_ROOT}/${toolchain}" text)
    string(REGEX MATCHALL "SCFA_[A-Za-z0-9_]+" names "${text}")
    list(APPEND names SCFA_DEPENDENCIES_DIR SCFA_CACHE_DIR)
    list(REMOVE_DUPLICATES names)
    foreach(name IN LISTS names)
      scfa_cached("${folder}" "${name}" value)
      if(value_there AND NOT value STREQUAL "${SCFA_ROOT}/dependencies")
        scfa_pack(value "${value}")
        list(APPEND settings "-D${name}=${value}")
      endif()
    endforeach()
  endif()
  set(${out} "${settings}" PARENT_SCOPE)
endfunction()

# Sets <out> to why nothing can be built in this folder, or to "".
function(scfa_space_in_path out)
  set(${out} "" PARENT_SCOPE)
  if(SCFA_ROOT MATCHES "[ \t]" AND NOT CMAKE_HOST_WIN32) # there CMake builds FFmpeg, not its own script
    set(${out} "FFmpeg, which the game builds, does not build in a folder with a space in its path: ${SCFA_ROOT}"
      PARENT_SCOPE)
  endif()
endfunction()

# Adds to the list <out> what stops a configure at an option -D<NAME>=<VALUE> of <...> that no file reads, such as a
# misspelt one, which else changes nothing and only gets a warning. No preset of version 6 can say this, and no CMake
# before 4.4.
#
# CMake names such an option only when its value is new to the folder, and a configure that was refused has kept it: the
# same command given again would pass. So it forgets each before it reads them again. The compiler and its toolchain stay:
# a change of them asks for another folder.
function(scfa_refuse_unread out)
  if(CMAKE_VERSION VERSION_LESS 4.4)
    return()
  endif()
  set(all "${${out}}" -Werror=unused-cli)
  foreach(argument IN LISTS ARGN)
    if(argument MATCHES "^-D([^:=]+)")
      set(name "${CMAKE_MATCH_1}")
      if(NOT name MATCHES "^CMAKE_(C_COMPILER|CXX_COMPILER|TOOLCHAIN_FILE)$")
        list(APPEND all "-U${name}")
      endif()
    endif()
  endforeach()
  set(${out} "${all}" PARENT_SCOPE)
endfunction()

# Sets <out> to the option that gives <folder> the Ninja of PATH when its own is too old by now or gone, else to "". CMake
# keeps the one of the first configure, and may change it without a new start.
function(scfa_other_ninja out folder)
  set(${out} "" PARENT_SCOPE)
  scfa_cached("${folder}" CMAKE_GENERATOR generator)
  scfa_cached("${folder}" CMAKE_MAKE_PROGRAM before)
  if(NOT generator MATCHES "^Ninja" OR NOT before)
    return()
  endif()
  scfa_ninja_too_old(wrong "${before}" "")
  if(wrong)
    find_program(ninja ninja NO_CACHE)
    if(ninja)
      set(${out} "-DCMAKE_MAKE_PROGRAM=${ninja}" PARENT_SCOPE)
    endif()
  endif()
endfunction()

# Sets <out> to --fresh when <folder> was configured with another compiler than the LLVM that scfa has fetched for this
# checkout, else to "". CMake keeps the compiler of a build folder, and that one can be too old by now, or gone.
function(scfa_other_compiler out folder)
  set(${out} "" PARENT_SCOPE)
  file(TO_CMAKE_PATH "$ENV{LLVM_ROOT}" now)
  scfa_glob_pattern(pattern "${SCFA_ROOT}/${folder}")
  file(GLOB files "${pattern}/CMakeFiles/*/CMakeCXXCompiler.cmake")
  foreach(file IN LISTS files)
    file(STRINGS "${file}" before REGEX "^set\\(CMAKE_CXX_COMPILER \"" ENCODING UTF-8)
    string(FIND "${before}" "\"${now}/bin/" at)
    if(at EQUAL -1 AND "${before};${now}" MATCHES "/(tool-llvm-|XcodeDefault|CommandLineTools)")
      set(${out} --fresh PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

# Configures <profile> with the other arguments and sets <out> to the command that builds it. Configure runs every time,
# so a preset that changed reaches a folder made before the change; only a dev or debug folder is left as it is when
# nothing that configure reads changed (cmake/launch/configured.cmake), unless SCFA_CONFIGURE_ANYWAY. The folder stays
# locked.
function(scfa_configure profile out)
  scfa_space_in_path(why)
  if(why) # else FFmpeg fails after many minutes, with other words
    scfa_print("${why}\nMove the checkout to a folder without one.")
    scfa_exit(1)
  endif()
  scfa_build_folder("${profile}" folder)
  scfa_lock("${folder}")
  # The lock ends with the command. When only that was killed, its Ninja goes on, and a second one beside it would write
  # the same files. A dry run writes none, and `test release` asks for one in the folder where ctest runs it.
  if(NOT SCFA_DRY_RUN AND NOT CMAKE_HOST_WIN32 AND EXISTS "${SCFA_ROOT}/${folder}")
    scfa_program_in("${SCFA_ROOT}/${folder}" who BUILDS)
    if(who MATCHES "^(ninja|make|ctest) ")
      scfa_print("${folder} is still in use by ${who}, whose command was ended. Wait for it, or stop it.")
      scfa_exit(1)
    endif()
  endif()
  set(settings "")
  scfa_build_folder(play play)
  scfa_build_preset_field("${profile}" configurePreset configure)
  if(NOT folder STREQUAL play)
    scfa_machine_settings(settings)
  endif()
  scfa_refuse_unread(settings ${ARGN})
  scfa_lock(dependencies) # configure fills it, whatever the profile
  # The game takes this computer's own profile, or the stored one, while it fits the code and the compiler. That is only
  # known after a configure, and then the next one is taken. Somebody who names a profile gets that one.
  set(chosen FALSE)
  if(configure MATCHES "-play$" AND NOT "${ARGN}" MATCHES "-DSCFA_(PGO_)?PROFILE=")
    set(chosen TRUE)
  endif()
  if(configure MATCHES "-play$" AND NOT "${ARGN}" MATCHES "-DSCFA_PROCESSOR=")
    scfa_profile_place(system arch row)
    scfa_processor_to_play(processor "${system}" "${arch}")
    if(SCFA_PLAY_PROCESSOR) # `play release --processor`
      set(processor "${SCFA_PLAY_PROCESSOR}")
    endif()
    list(APPEND settings "-DSCFA_PROCESSOR=${processor}")
  endif()
  scfa_other_compiler(fresh "${folder}")
  scfa_other_ninja(other_ninja "${folder}")
  set(keyed OFF)
  set(configured FALSE)
  if(configure MATCHES "-(dev|debug)$" AND NOT SCFA_DRY_RUN)
    set(keyed ON)
    scfa_checkout_digest(checkout)
    if(NOT SCFA_CONFIGURE_ANYWAY AND NOT fresh AND NOT other_ninja)
      scfa_configure_key(key "${folder}" "${configure}" "${checkout}" ${settings} ${ARGN})
      scfa_is_configured(configured "${folder}" "${key}")
    endif()
    # A configure that fails or is stopped leaves no key. Emptied, as only `clean` deletes.
    if(NOT configured AND EXISTS "${SCFA_ROOT}/${folder}/scfa-configured.txt")
      file(WRITE "${SCFA_ROOT}/${folder}/scfa-configured.txt" "")
    endif()
  endif()
  if(configured)
    # "dev" or "debug": `test` comes here with a profile such as dev-tests, which `build` does not have.
    string(REGEX REPLACE "^.*-" "" how "${configure}")
    if(SCFA_SHORT)
      set_property(GLOBAL APPEND PROPERTY SCFA_DONE "${how}-configure (nothing changed)")
    else()
      scfa_print("CMake left out: nothing that it reads has changed. To run it: ${SCFA_COMMAND} build ${how} --configure")
    endif()
  endif()
  set(fits ${configured})
  while(NOT fits)
    set(fits TRUE)
    set(by_profile "")
    if(chosen)
      scfa_choose_profile(by_profile used "${folder}")
    endif()
    scfa_run_logged("What this machine lacks: ${SCFA_COMMAND_ALONE} health" "${SCFA_HOST}-${profile}-configure"
      cmake ${fresh} --preset "${configure}" ${other_ninja} ${settings} ${by_profile} ${ARGN})
    set(fresh "")
    if(chosen)
      scfa_profile_fits(fits "${folder}" "${used}")
    endif()
  endwhile()
  if(keyed AND NOT configured)
    # With the digest from before: a file edited while CMake ran counts the next time.
    scfa_configure_key(key "${folder}" "${configure}" "${checkout}" ${settings} ${ARGN})
    scfa_note_configured("${folder}" "${key}")
  endif()
  scfa_unlock(dependencies)
  scfa_build_command(build "${SCFA_HOST}-${profile}")
  set(${out} "${build}" PARENT_SCOPE)
endfunction()

# Sets <out> to the command that builds <preset> with as many jobs as this machine has room for.
function(scfa_build_command out preset)
  set(build cmake --build --preset "${preset}")
  # Without a number Ninja starts a few more than the threads, for those that wait for the disk. It gets one when the
  # memory holds fewer, or when CMake sees more threads than we may use, which an older Ninja takes for ours.
  scfa_jobs(build jobs)
  scfa_machine(threads memory cores)
  cmake_host_system_information(RESULT seen QUERY NUMBER_OF_LOGICAL_CORES)
  if(jobs LESS threads OR jobs LESS seen)
    list(APPEND build --parallel ${jobs})
    set(ENV{CMAKE_BUILD_PARALLEL_LEVEL} ${jobs}) # for a build inside this one, such as DXC's
  endif()
  set(${out} "${build}" PARENT_SCOPE)
endfunction()

# Builds only the list <targets> with the settings of <profile>; the other arguments go to configure.
function(scfa_build_target profile targets)
  scfa_configure("${profile}" build ${ARGN})
  scfa_run_logged("" "${SCFA_HOST}-${profile}-build" ${build} --target ${targets})
endfunction()

# Builds <profile>; the other arguments go to configure. Sets <failure> to a text that names what did not build and
# <files> to those files, "" when all did, if the build preset goes on after a failure; else the script ends with one.
function(scfa_try_build profile failure files)
  scfa_configure("${profile}" build ${ARGN})
  if(SCFA_BUILD_TARGETS) # some of what the build preset names
    list(APPEND build --target ${SCFA_BUILD_TARGETS})
  endif()
  set(${failure} "" PARENT_SCOPE)
  set(${files} "" PARENT_SCOPE)
  scfa_build_preset_field("${profile}" nativeToolOptions options)
  if(NOT options MATCHES "\"-k\"")
    scfa_run_logged("" "${SCFA_HOST}-${profile}-build" ${build})
    return()
  endif()

  # The output of a failure ends up far above the last line: name each one again. Ninja starts it with
  # "FAILED: [code=1] <files>", where a file of a custom command has its full name too.
  scfa_try_logged(status "${SCFA_HOST}-${profile}-build" log ${build})
  if(status EQUAL 0)
    return()
  endif()
  scfa_build_folder("${profile}" folder)
  scfa_full_build_folder("${folder}" top)
  string(REPLACE ";" " " log "${log}")
  string(REGEX REPLACE "\nFAILED: \\[[^]\n]*\\] " "\nFAILED: " log "\n${log}")
  string(REGEX MATCHALL "\nFAILED: [^\n]+" lines "${log}")
  set(failed "")
  foreach(line IN LISTS lines)
    string(REGEX REPLACE "^\nFAILED: +| +$" "" line "${line}")
    string(REPLACE "${top}/" "" line "${line}")
    string(REGEX REPLACE " +" ";" line "${line}")
    list(APPEND failed ${line})
  endforeach()
  list(REMOVE_DUPLICATES failed)
  if(NOT failed)
    scfa_failed("${status}" "" ${build}) # not a file: Ninja's last lines say what
  endif()
  set(named "${failed}")
  list(LENGTH failed count)
  if(count GREATER 20)
    list(SUBLIST failed 0 20 named)
    math(EXPR count "${count} - 20")
    list(APPEND named "and ${count} others")
  endif()
  list(JOIN named "\n  " names)
  scfa_words_of_build(words "${profile}")
  scfa_failure(text "${status}" "These did not build:\n  ${names}
Only these again: ${SCFA_COMMAND} ${words}" ${build})
  set(${failure} "${text}" PARENT_SCOPE)
  set(${files} "${failed}" PARENT_SCOPE)
endfunction()

# Builds <profile>, all of it, or ends the script; the other arguments go to configure.
function(scfa_build_profile profile)
  scfa_try_build("${profile}" failure files ${ARGN})
  if(failure)
    message("${failure}")
    scfa_exit(1)
  endif()
endfunction()

# ---- Tests ----

# Sets <out> to "<test>;<its program>;..." by the files that ctest reads in <folder> and in the folders that they name.
function(_scfa_programs_of_tests out folder)
  set(all "")
  if(EXISTS "${folder}/CTestTestfile.cmake")
    file(STRINGS "${folder}/CTestTestfile.cmake" lines REGEX "^(add_test|subdirs)\\(")
    foreach(line IN LISTS lines)
      if(line MATCHES "^add_test\\((\\[=*\\[|\")?([^]\" ]+)(\\]=*\\]|\")? +\"([^\"]+)\"") # [=[name]=], "name" or name
        list(APPEND all "${CMAKE_MATCH_2}" "${CMAKE_MATCH_4}")
      elseif(line MATCHES "^subdirs\\(\"?([^\")]+)")
        cmake_path(ABSOLUTE_PATH CMAKE_MATCH_1 BASE_DIRECTORY "${folder}" OUTPUT_VARIABLE below)
        _scfa_programs_of_tests(more "${below}")
        list(APPEND all ${more})
      endif()
    endforeach()
  endif()
  set(${out} "${all}" PARENT_SCOPE)
endfunction()

# Sets <names> to the tests in the build folder <folder> and <programs> to the program of each, which is no file when it
# is not built.
function(scfa_tests folder names programs)
  get_filename_component(bin "${CMAKE_COMMAND}" DIRECTORY)
  execute_process(COMMAND "${bin}/ctest" --test-dir "${SCFA_ROOT}/${folder}" --show-only=json-v1
    OUTPUT_VARIABLE json ERROR_QUIET)
  string(JSON tests ERROR_VARIABLE missing GET "${json}" tests)
  string(JSON count ERROR_VARIABLE missing LENGTH "${tests}")
  set(_names "")
  set(_programs "")
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(index RANGE ${last})
      string(JSON test GET "${tests}" ${index})
      string(JSON name GET "${test}" name)
      string(JSON program ERROR_VARIABLE missing GET "${test}" command 0)
      if(missing) # it is not built, and ctest leaves its name out
        if(NOT DEFINED unbuilt)
          _scfa_programs_of_tests(unbuilt "${SCFA_ROOT}/${folder}")
        endif()
        set(program "")
        list(FIND unbuilt "${name}" at)
        if(at GREATER_EQUAL 0)
          math(EXPR at "${at} + 1")
          list(GET unbuilt ${at} program)
        endif()
      endif()
      list(APPEND _names "${name}")
      list(APPEND _programs "${program}")
    endforeach()
  endif()
  set(${names} "${_names}" PARENT_SCOPE)
  set(${programs} "${_programs}" PARENT_SCOPE)
endfunction()

# Removes the test programs in the build folder <folder> that need the other arguments, files that did not build. An
# earlier build made them: their tests would pass for code that is no longer there.
function(scfa_remove_outdated_tests folder)
  # Ninja knows what is made of a file; from there on upwards.
  set(outdated ${ARGN})
  set(files ${ARGN})
  while(files)
    scfa_take_part(some files)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${SCFA_ROOT}/${folder}" -- -t query ${some}
      OUTPUT_VARIABLE graph COMMAND_ERROR_IS_FATAL ANY)
    string(REGEX REPLACE "\n  input:[^\n]*(\n    [^\n]*)*" "" graph "\n${graph}")
    string(REGEX MATCHALL "\n    [^\n]+" lines "${graph}")
    foreach(line IN LISTS lines)
      string(STRIP "${line}" file)
      if(NOT file IN_LIST outdated)
        list(APPEND outdated "${file}")
        list(APPEND files "${file}")
      endif()
    endforeach()
  endwhile()

  scfa_full_build_folder("${folder}" top)
  scfa_tests("${folder}" names programs)
  foreach(program IN LISTS programs)
    string(REPLACE "${top}/" "" file "${program}")
    if(file IN_LIST outdated AND EXISTS "${program}")
      scfa_delete(kept "${top}" "${program}")
      if(kept)
        message(FATAL_ERROR "${kept}")
      endif()
    endif()
  endforeach()
endfunction()

# Ends the script when ctest refuses one of the other arguments, which are options for it behind `scfa <command>`. ctest
# itself is asked, in an empty folder, as it reads them only after everything was built. A dry run starts nothing.
function(scfa_check_test_options command)
  if(NOT ARGN OR SCFA_DRY_RUN)
    return()
  endif()
  scfa_refuse_cmake_words(${ARGN})
  # --show-only comes first: behind an option without its value, an older ctest would take it for the value.
  # Not locked: ctest only makes an empty folder of its own there, so that two commands may ask at once.
  set(folder "${SCFA_ROOT}/tmp/ctest-options")
  file(MAKE_DIRECTORY "${folder}")
  get_filename_component(bin "${CMAKE_COMMAND}" DIRECTORY)
  set(arguments "")
  set(count 0)
  foreach(argument IN LISTS ARGN)
    scfa_unpack(argument_${count} "${argument}")
    string(APPEND arguments " \"\${argument_${count}}\"")
    math(EXPR count "${count} + 1")
  endforeach()
  cmake_language(EVAL CODE "execute_process(COMMAND \"\${bin}/ctest\" --show-only ${arguments}
    WORKING_DIRECTORY \"\${folder}\" RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE text)")
  if(NOT status EQUAL 0)
    string(REGEX REPLACE "CMake Error: |Run 'ctest --help' for all supported options\\." "" text "${text}")
    string(STRIP "${text}" text)
    scfa_pack(text "${text}")
    scfa_refuse("${command}" "ctest does not take these options, so nothing was built: ${text}")
  endif()
endfunction()

# Builds <profile>, whose build preset names tests and goes on after a failure. Sets <failure> like scfa_try_build; the
# tests of what did not build have no program then, so that ctest counts them as failed and runs the others. The other
# arguments are the options for ctest that `scfa <command>` got, which are looked at first.
function(scfa_build_tests command profile failure)
  scfa_check_test_options("${command}" ${ARGN})
  if("--rerun-failed" IN_LIST ARGN AND NOT SCFA_DRY_RUN)
    scfa_build_folder("${profile}" folder)
    scfa_failed_last_time(names "${folder}")
    if(NOT names)
      scfa_refuse("${command}" "No test failed last time, so there is nothing to run again.")
    endif()
  endif()
  scfa_try_build("${profile}" _failure files)
  if(_failure)
    scfa_build_folder("${profile}" folder)
    scfa_remove_outdated_tests("${folder}" ${files})
  endif()
  set(${failure} "${_failure}" PARENT_SCOPE)
endfunction()

# Sets <out> to the pattern that finds the tests named in <file>, one in a line, and no other: for a ctest before 3.29,
# which does not read names from a file. Without a name it finds none. ctest takes one -R, so one among the options <...>
# chooses from the names here; <rest> is set to the options without it.
function(scfa_names_pattern out rest file)
  file(STRINGS "${file}" names)
  set(options "")
  set(chooses OFF)
  foreach(option IN LISTS ARGN)
    if(chooses)
      scfa_unpack(pattern "${option}")
      list(FILTER names INCLUDE REGEX "${pattern}")
      set(chooses OFF)
    elseif(option MATCHES "^(-R|--tests-regex)$")
      set(chooses ON)
    else()
      list(APPEND options "${option}")
    endif()
  endforeach()
  set(${rest} "${options}" PARENT_SCOPE)
  list(TRANSFORM names REPLACE "([][+.*()^$?|\\\\])" "\\\\\\1")
  list(JOIN names "|" names)
  set(${out} "^(${names})$" PARENT_SCOPE)
endfunction()

# Sets <out> to the ctest that runs the tests of <profile>, of the parts in SCFA_TEST_PARTS_ASKED alone when it names
# some, with the other arguments behind it.
function(scfa_test_command out profile)
  scfa_jobs(test jobs)
  set(tests ctest --preset "${SCFA_HOST}-${profile}" --parallel ${jobs})
  set(options ${ARGN})
  set(file "")
  if(SCFA_TEST_PARTS_ASKED)
    scfa_tests_of_parts(file "${profile}" ${SCFA_TEST_PARTS_ASKED})
  endif()
  if("--rerun-failed" IN_LIST options AND NOT SCFA_DRY_RUN)
    list(REMOVE_ITEM options --rerun-failed)
    scfa_build_folder("${profile}" folder)
    scfa_only_failed(file "${file}" "${folder}")
  endif()
  if(file AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    list(APPEND tests --tests-from-file "${file}")
  elseif(file)
    scfa_names_pattern(pattern options "${file}" ${options})
    list(APPEND tests -R "${pattern}")
  endif()
  set(${out} ${tests} ${options} PARENT_SCOPE)
endfunction()

# Runs the tests of the built <profile> with ctest and the other arguments. The test preset of the same name holds their
# environment. <command> is the command that does this, <failure> what scfa_build_tests set. Says what failed and sets
# <out> to the status of ctest, or to 1 when the build before it failed.
function(scfa_try_tests out profile command failure)
  scfa_test_command(tests "${profile}" ${ARGN})
  if(NOT SCFA_DRY_RUN) # which has no build folder to look into
    # Starts ctest, and names a test that stands and where. It ends nothing (tools/testwatch/TestWatch.cpp).
    scfa_build_folder("${profile}" folder)
    scfa_full_build_folder("${folder}" full)
    set(watch "${full}/testwatch/scfa_test_watch")
    if(CMAKE_HOST_WIN32)
      string(APPEND watch ".exe")
    endif()
    if(EXISTS "${watch}") # else it did not build, and the tests run without it
      get_filename_component(bin "${CMAKE_COMMAND}" DIRECTORY)
      scfa_pack(watch "${watch}")
      scfa_pack(ctest "${bin}/ctest")
      list(REMOVE_AT tests 0)
      list(PREPEND tests "${watch}" "${ctest}")
    endif()
  endif()
  set(SCFA_FAILURES_OF_BUILD "${failure}")
  set(list "")
  if(NOT SCFA_DRY_RUN AND NOT "-N" IN_LIST ARGN)
    set(list "${full}/Testing/Temporary/LastTestsFailed.log")
    file(TIMESTAMP "${list}" before "%s%f")
  endif()
  scfa_try_logged(status "${SCFA_HOST}-${profile}-test" "" ${tests})
  # ctest writes the list after a failure, and leaves an old one there after a success. Empty, it names none.
  if(list AND status EQUAL 0)
    file(WRITE "${list}" "")
  endif()
  if(failure AND NOT SCFA_SHORT)
    message("${failure}")
  endif()
  if(NOT status EQUAL 0)
    scfa_failure(text "${status}" "" ${tests})
    message("${text}")
  endif()
  set(again "${SCFA_COMMAND} ${command}")
  if(SCFA_TEST_PARTS_ASKED)
    list(JOIN SCFA_TEST_PARTS_ASKED " " parts)
    string(APPEND again " ${parts}")
  endif()
  if(list)
    file(TIMESTAMP "${list}" after "%s%f")
    if(NOT status EQUAL 0 AND NOT after STREQUAL before) # else no test failed, but ctest itself, or the build
      string(APPEND again " --rerun-failed")
    endif()
  endif()
  set(${out}_AGAIN "${again}" PARENT_SCOPE)
  if(failure)
    set(status 1)
  endif()
  set(${out} "${status}" PARENT_SCOPE)
endfunction()

# The same, but the script ends with a failure.
function(scfa_run_tests profile command failure)
  scfa_try_tests(status "${profile}" "${command}" "${failure}" ${ARGN})
  if(NOT status EQUAL 0)
    message("again: ${status_AGAIN}")
    scfa_exit("${status}")
  endif()
endfunction()

# ---- The game ----

# Builds <profile> and starts its game with <launcher>, the system's SCFA_LAUNCHER or a command that ends with it, under
# <debugger>, a debugger or another program that runs the game, if that is not "". The rest are the game's options. The
# game's files are looked for first, so that missing ones do not wait for the build.
# Of an option given twice the game reads the first, so one added here would silently replace the player's: the log's
# place is added only when the player named none. Any other option that a command adds must be marked "safe alone" in
# https://github.com/Draiget/scfa-re/blob/master/docs/reference/SWITCHES.md#options-in-a-network-game
# tests/launch/CommandRules.cpp fails otherwise.
function(scfa_start_game profile launcher debugger)
  scfa_build_folder("${profile}" folder)
  set(game "${folder}/${SCFA_GAME}")
  scfa_run("" ${SCFA_LAUNCHER} --show --program "${game}")
  scfa_build_profile("${profile}")
  if(profile STREQUAL "play")
    scfa_tell_of_profile("${folder}")
  endif()

  # The engine writes a log only where /log says, and empties that file first. Each game gets one of its own, named by
  # the time, and by a number too when another game started in the same second. The file is made before the next command
  # may work in the folder, so that no other game takes its name.
  set(options ${ARGN})
  set(log "")
  string(TOLOWER "${options}" given)
  if(NOT "/log" IN_LIST given)
    string(TIMESTAMP start "%Y-%m-%d_%H-%M-%S")
    set(log "${folder}/logs/${start}.sclog")
    set(number 1)
    while(EXISTS "${SCFA_ROOT}/${log}")
      math(EXPR number "${number} + 1")
      set(log "${folder}/logs/${start}-${number}.sclog")
    endwhile()
    list(PREPEND options /log "${SCFA_ROOT}/${log}")
    if(NOT SCFA_DRY_RUN)
      file(WRITE "${SCFA_ROOT}/${log}" "")
    endif()
  endif()
  # No other command waits for the end of a game. But `clean` must see it from here on, also before the system lists the
  # program: so this start has a lock of its own, taken before the folder's is given back.
  scfa_lock_file(playing "${folder}")
  # A start that was killed leaves its files. Under the folder's lock no other start makes one at this moment.
  if(NOT SCFA_DRY_RUN)
    scfa_glob_pattern(pattern "${playing}")
    file(GLOB ended "${pattern}.game-*")
    list(FILTER ended EXCLUDE REGEX "\\.holder$")
    foreach(file IN LISTS ended)
      scfa_lock_holder(other "${file}")
      if(NOT other)
        scfa_delete_lock("${file}")
      endif()
    endforeach()
  endif()
  string(RANDOM LENGTH 12 number)
  string(APPEND playing ".game-${number}")
  if(NOT SCFA_DRY_RUN)
    scfa_try_lock(other "${playing}" "${SCFA_COMMAND_LINE}")
  endif()
  get_property(others GLOBAL PROPERTY SCFA_LOCKS)
  list(REMOVE_ITEM others "${playing}")
  if(others)
    scfa_release_locks(${others})
  endif()
  if(debugger)
    list(APPEND launcher --under "${debugger}")
  endif()
  set(command ${launcher} --program "${game}" -- ${options})

  # The newest crash report stays beside the program: it is this game's only if it changed. A program inside a Mac app
  # writes to the folder it runs in (ReportFolderOf in src/scfa/core/diagnostics/CrashReport.h).
  get_filename_component(beside "${game}" DIRECTORY)
  set(reports "${beside}/scfa_crash_latest.txt" scfa_crash_latest.txt)
  set(before "")
  foreach(report IN LISTS reports)
    file(TIMESTAMP "${SCFA_ROOT}/${report}" time "%s")
    list(APPEND before "${report} ${time}")
  endforeach()
  if(NOT SCFA_DRY_RUN AND IS_ABSOLUTE "${SCFA_GAME_SETTINGS}") # A mod is not half new when the game reads it. An update that begins later sees the game.
    scfa_lock_settings()
    scfa_release_locks("${SCFA_GAME_SETTINGS}.scfa-re-lock")
  endif()
  scfa_try(status ${command})
  scfa_release_locks("${playing}")
  if(NOT SCFA_DRY_RUN)
    scfa_delete_lock("${playing}")
  endif()
  set(files "")
  if(log AND EXISTS "${SCFA_ROOT}/${log}")
    file(SIZE "${SCFA_ROOT}/${log}" size)
    if(size GREATER 0) # else the game never got as far as its log
      list(APPEND files "The game's log: ${log}")
    endif()
  endif()
  foreach(report IN LISTS reports)
    file(TIMESTAMP "${SCFA_ROOT}/${report}" time "%s")
    if(time AND NOT "${report} ${time}" IN_LIST before)
      list(APPEND files "Its crash report: ${report}")
    endif()
  endforeach()
  list(JOIN files "\n" files)
  if(NOT status EQUAL 0)
    scfa_failed("${status}" "${files}" ${command})
  elseif(files)
    scfa_print("${files}")
  endif()
endfunction()
