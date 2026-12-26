# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#
# How much of a stored profile (cmake/pgo, or one's own from `scfa profile`) still counts for this code.
#
# A function whose name or branches are others now is compiled as if nobody had measured it, without a word. So one
# source in 64 is compiled as the build does it, the compiler prints the functions that it found in the profile, and
# their number is compared with that of the day of the recording, which <name>.matches beside <name>.profdata has.
#
# To see it for a build folder that is configured, by hand:
#   cmake -DBUILD=build/<folder> [-DPROFILE=<name>.profdata] -P cmake/ScfaPgoShare.cmake
# Without a name it looks at the profile that the folder was configured with.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# With fewer than so many of a hundred functions found, a profile is not used: the build then says so and goes without.
# docs/reference/SWITCHES.md, "A profile applies in every checkout".
set(SCFA_PGO_FUNCTIONS_FOUND 50)

# Sets <out> to TRUE when <file>, from the root of the checkout on, is one of the sources that are looked at. Its name
# decides, so that the choice is the same in every checkout and stays when other files come and go.
function(_scfa_pgo_is_sample out file)
  set(${out} FALSE PARENT_SCOPE)
  if(file MATCHES "^src/.*[.]cpp$")
    string(MD5 digest "${file}")
    if(digest MATCHES "^[048c]0")
      set(${out} TRUE PARENT_SCOPE)
    endif()
  endif()
endfunction()

# Sets <out> to the program and its words that compile the source of <line>, a command of compile_commands.json, with
# <profile> into <object> and print each function after the profile was read.
function(scfa_pgo_look_command out line profile object)
  separate_arguments(words NATIVE_COMMAND "${line}")
  list(FIND words "namespace=scfa-re" launcher) # the compiler cache: everything up to there (ScfaCompilerCache.cmake)
  if(launcher GREATER_EQUAL 0)
    math(EXPR launcher "${launcher} + 1")
    list(SUBLIST words ${launcher} -1 words)
  endif()
  set(kept "")
  set(named FALSE)
  while(words)
    list(POP_FRONT words word)
    if(word STREQUAL "-Xclang")
      list(GET words 0 next)
      if(next MATCHES "^-include(-pch)?$") # the precompiled header: two words, each behind a -Xclang
        list(SUBLIST words 3 -1 words)
        continue()
      endif()
    elseif(word MATCHES "^(-o|-MF|-MT|-MQ)$")
      list(POP_FRONT words)
      continue()
    elseif(word MATCHES "^([-/]c|--|-MM?D|-Winvalid-pch|-fprofile-(generate|use=.*)|[-/]F[dop].*|[-/]Yu.*)$")
      continue()
    elseif(word MATCHES "^-static-func-full-module-prefix=")
      set(named TRUE)
    endif()
    list(APPEND kept "${word}")
  endwhile()
  list(POP_BACK kept source) # the last word of each command
  if(NOT named)
    list(APPEND kept -mllvm -static-func-full-module-prefix=false)
  endif()
  if(CMAKE_HOST_WIN32)
    set(object "/Fo${object}")
  else()
    set(object -o /dev/null)
  endif()
  set(${out} ${kept} -w "-fprofile-use=${profile}" -mllvm -print-after=pgo-instr-use -c ${object} "${source}" PARENT_SCOPE)
endfunction()

# Sets <out> to the profile that <build> was configured with, as it was before the names were fitted to this checkout, and
# to "" when it has none.
function(scfa_pgo_profile_of out build)
  file(STRINGS "${build}/CMakeCache.txt" line REGEX "^SCFA_PGO_PROFILE_STORED:INTERNAL=")
  if(line STREQUAL "") # else a profile that does not fit would pass for none
    message(FATAL_ERROR "${build} does not say which profile it uses: SCFA_PGO_PROFILE_STORED of cmake/ScfaApplySettings.cmake")
  endif()
  string(REGEX REPLACE "^[^=]*=" "" profile "${line}")
  set(${out} "${profile}" PARENT_SCOPE)
endfunction()

# Sets <out> to a line "<functions found> <source>" for each source of the sample, as the build in <build> compiles it.
# <jobs> compilers run at a time.
function(scfa_pgo_matches out build profile jobs)
  file(READ "${build}/CMakeCache.txt" cache)
  string(REGEX MATCH "\nCMAKE_HOME_DIRECTORY:INTERNAL=([^\r\n]*)" found "${cache}")
  set(root "${CMAKE_MATCH_1}")
  set(work "${build}/pgo/look")
  file(REMOVE_RECURSE "${work}")
  file(MAKE_DIRECTORY "${work}")
  # In a list a lone bracket or a semicolon would join or cut the commands.
  file(READ "${build}/compile_commands.json" commands)
  string(ASCII 1 open)
  string(ASCII 2 close)
  string(ASCII 3 semicolon)
  string(REPLACE "[" "${open}" commands "${commands}")
  string(REPLACE "]" "${close}" commands "${commands}")
  string(REPLACE ";" "${semicolon}" commands "${commands}")
  string(REGEX MATCHALL "\"command\": \"[^\n]*\n[^\n]*\"file\": \"[^\n]*" commands "${commands}")
  set(sources "")
  foreach(command IN LISTS commands)
    string(REGEX MATCH "\"command\": \"([^\n]*)\",?\r?\n[^\n]*\"file\": \"([^\"\n]*)\"" command "${command}")
    set(line "${CMAKE_MATCH_1}")
    set(source "${CMAKE_MATCH_2}")
    string(REPLACE "\\\\" "/" source "${source}")
    cmake_path(RELATIVE_PATH source BASE_DIRECTORY "${root}")
    _scfa_pgo_is_sample(sample "${source}")
    if(NOT sample OR source IN_LIST sources)
      continue()
    endif()
    list(LENGTH sources number)
    list(APPEND sources "${source}")
    string(REGEX REPLACE "\\\\(.)" "\\1" line "${line}")
    string(REPLACE "${open}" "[" line "${line}")
    string(REPLACE "${close}" "]" line "${line}")
    string(REPLACE "${semicolon}" ";" line "${line}")
    file(WRITE "${work}/${number}.txt" "${line}")
  endforeach()
  list(LENGTH sources count)
  if(count EQUAL 0)
    message(FATAL_ERROR "${build} compiles none of the sources that show whether a profile fits")
  endif()

  # A chain of programs runs at the same time. None of these reads or writes anything of its neighbours.
  math(EXPR last "${count} - 1")
  set(batch "")
  foreach(number RANGE ${last})
    list(APPEND batch COMMAND "${CMAKE_COMMAND}" "-DLOOK=${work}/${number}" "-DPROFILE=${profile}"
      "-DFOLDER=${build}" -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}")
    math(EXPR place "(${number} + 1) % ${jobs}")
    if(place EQUAL 0 OR number EQUAL last)
      execute_process(${batch} OUTPUT_QUIET ERROR_VARIABLE said RESULTS_VARIABLE statuses)
      list(REMOVE_ITEM statuses 0)
      if(statuses)
        message(FATAL_ERROR "The compiler could not show what it finds in ${profile}:\n${said}")
      endif()
      set(batch "")
    endif()
  endforeach()
  set(lines "")
  foreach(number RANGE ${last})
    file(READ "${work}/${number}.found" found)
    list(GET sources ${number} source)
    if(found STREQUAL "")
      message("Not looked at, as the build has not made all of its headers yet: ${source}")
    else()
      list(APPEND lines "${found} ${source}")
    endif()
  endforeach()
  if(NOT lines)
    message(FATAL_ERROR "The compiler finds the headers of none of the sources that show whether ${profile} fits")
  endif()
  file(REMOVE_RECURSE "${work}")
  set(${out} "${lines}" PARENT_SCOPE)
endfunction()

# Sets <out> to how many of a hundred functions of the recording are still found, by the lines of scfa_pgo_matches from
# <then> and from <now>. A source that is gone does not count, and new functions with an old name add nothing.
function(scfa_pgo_compare out then now)
  set(all 0)
  set(found 0)
  foreach(line IN LISTS now)
    if(line MATCHES "^([0-9]+) (.+)$")
      set("now/${CMAKE_MATCH_2}" "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  foreach(line IN LISTS then)
    string(REGEX MATCH "^([0-9]+) (.+)$" line "${line}")
    set(before "${CMAKE_MATCH_1}")
    set(source "${CMAKE_MATCH_2}")
    if(NOT line OR NOT DEFINED "now/${source}")
      continue()
    endif()
    set(after "${now/${source}}")
    if(after GREATER before)
      set(after "${before}")
    endif()
    math(EXPR all "${all} + ${before}")
    math(EXPR found "${found} + ${after}")
  endforeach()
  set(share 0)
  if(all GREATER 0)
    math(EXPR share "100 * ${found} / ${all}")
  endif()
  set(${out} ${share} PARENT_SCOPE)
endfunction()

# Sets <out> to the number of scfa_pgo_compare for <profile> in the build folder <build>, and to "" when nobody wrote down
# what the recording found.
function(scfa_pgo_share out build profile jobs)
  set(${out} "" PARENT_SCOPE)
  string(REGEX REPLACE "[.]profdata$" ".matches" recorded "${profile}")
  if(EXISTS "${recorded}")
    file(STRINGS "${recorded}" then REGEX "^[0-9]+ src/")
    scfa_pgo_matches(now "${build}" "${profile}" ${jobs})
    scfa_pgo_compare(share "${then}" "${now}")
    set(${out} "${share}" PARENT_SCOPE)
  endif()
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  return()
endif()

if(LOOK) # one source, for scfa_pgo_matches
  file(READ "${LOOK}.txt" line)
  scfa_pgo_look_command(command "${line}" "${PROFILE}" "${LOOK}.obj")
  execute_process(COMMAND ${command} WORKING_DIRECTORY "${FOLDER}" RESULT_VARIABLE status OUTPUT_QUIET
    ERROR_VARIABLE said)
  if(said MATCHES "fatal error: [^\n]* file not found") # a header that only the build makes, after the configure
    file(WRITE "${LOOK}.found" "")
    return()
  endif()
  if(NOT status EQUAL 0)
    string(REGEX MATCHALL "[^\n]*error[^\n]*" errors "${said}")
    message(FATAL_ERROR "${status}: ${errors}")
  endif()
  string(REGEX MATCHALL "!prof ![0-9]+( ![A-Za-z]+ ![0-9]+)* {\r?\n" found "${said}") # only a function's first line ends so
  list(LENGTH found found)
  file(WRITE "${LOOK}.found" "${found}")
elseif(BUILD)
  get_filename_component(BUILD "${BUILD}" ABSOLUTE)
  if(NOT PROFILE)
    scfa_pgo_profile_of(PROFILE "${BUILD}")
    if(NOT PROFILE)
      message("Nothing to compare: ${BUILD} is built without a profile")
      return()
    endif()
  endif()
  get_filename_component(PROFILE "${PROFILE}" ABSOLUTE)
  cmake_host_system_information(RESULT jobs QUERY NUMBER_OF_LOGICAL_CORES)
  scfa_pgo_share(share "${BUILD}" "${PROFILE}" ${jobs})
  if(share STREQUAL "")
    message(FATAL_ERROR "Beside ${PROFILE} is no file .matches of its recording")
  endif()
  message("${share} % of the functions of ${PROFILE} are found. At least ${SCFA_PGO_FUNCTIONS_FOUND} % are needed.")
  if(share LESS SCFA_PGO_FUNCTIONS_FOUND)
    message(FATAL_ERROR "The profile does not fit this code any more")
  endif()
else()
  message(FATAL_ERROR "Give -DBUILD=<build folder> [-DPROFILE=<file>]")
endif()
