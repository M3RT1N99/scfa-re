# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/610
#
# Configures each preset of this system, also those of the tests, the coverage and the profiles, and looks whether the
# engine has its settings there (cmake/ScfaCheckSettings.cmake). It compiles nothing. A new preset is found by its name.
#
#   cmake -DWORK=<folder> [-DANDROID=ON] -P cmake/ScfaCheckPresets.cmake
#
# ANDROID=ON: the presets for Android, which every system can build, instead of this system's.
#
# As many at once as this process may use processors and memory for, in a container by its limits: most of a configure is
# one program that waits for a compiler. Each has a build folder and a log of its own, <preset> and <preset>.log.
# dependencies/ is made ready first, so that none waits for another there.
#
# Each start makes a folder in WORK with a name that nothing has, and deletes that one alone at its end, but for the logs
# when a preset is wrong or a worker ended badly. So two starts do not meet, and neither does one with the workers of
# another that was killed; what that one left is somebody's to delete by hand. It needs no lock: CMake draws the name from
# 32 bits of the system's random source, about 4,000,000,000 names, and only two starts that draw the same one within the
# same moment would meet.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT WORK)
  message(FATAL_ERROR "-DWORK=<folder> is missing: the build folders go there")
endif()
if(ANDROID)
  set(names "^(release-)?android-")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
  set(names "^(clang|(release-)?windows)-")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  set(names "^(release-)?macos-")
else()
  set(names "^(release-)?linux-")
endif()

file(READ "${ROOT}/CMakePresets.json" json)
string(JSON count LENGTH "${json}" configurePresets)
math(EXPR last "${count} - 1")
set(presets "")
foreach(index RANGE ${last})
  string(JSON name GET "${json}" configurePresets ${index} name)
  string(JSON hidden ERROR_VARIABLE none GET "${json}" configurePresets ${index} hidden)
  # Folders and logs have the names, and folders are deleted.
  if(NOT name MATCHES "^[A-Za-z0-9._-]+$" OR name MATCHES "[.][.]")
    message(FATAL_ERROR "CMakePresets.json: \"${name}\" is no name for a preset. Take letters, digits, -, _ and single dots.")
  endif()
  if(name MATCHES "${names}" AND NOT hidden STREQUAL "ON")
    list(APPEND presets "${name}")
  endif()
endforeach()
if(NOT presets)
  message(FATAL_ERROR "CMakePresets.json has no preset whose name matches ${names}")
endif()

list(LENGTH presets count)
if(NOT IS_ABSOLUTE "${WORK}")
  set(WORK "${ROOT}/${WORK}")
endif()

# ---- One of the programs that work side by side: takes a preset that nobody has yet, until there is none ----
if(DEFINED WORKER)
  while(TRUE)
    file(LOCK "${WORK}/next.lock")
    file(READ "${WORK}/next.txt" index)
    math(EXPR next "${index} + 1")
    file(WRITE "${WORK}/next.txt" "${next}")
    file(LOCK "${WORK}/next.lock" RELEASE)
    if(NOT index LESS count)
      return()
    endif()
    list(GET presets ${index} preset)
    set(log "${WORK}/${preset}.log")
    string(TIMESTAMP begin "%s")
    message(NOTICE "${preset}: configures")
    execute_process(COMMAND "${CMAKE_COMMAND}" --preset "${preset}" -B "${WORK}/${preset}"
      WORKING_DIRECTORY "${ROOT}" RESULT_VARIABLE status OUTPUT_FILE "${log}" ERROR_FILE "${log}")
    if(status EQUAL 0)
      message(NOTICE "${preset}: looks at the settings")
      execute_process(COMMAND "${CMAKE_COMMAND}" --build "${WORK}/${preset}" --target engine_check
        WORKING_DIRECTORY "${ROOT}" RESULT_VARIABLE status OUTPUT_FILE "${log}.check" ERROR_FILE "${log}.check")
    endif()
    string(TIMESTAMP end "%s")
    math(EXPR seconds "${end} - ${begin}")
    if(status EQUAL 0)
      message(NOTICE "${preset}: right, ${seconds} s")
      file(WRITE "${WORK}/${preset}.right" "")
    else()
      message(NOTICE "${preset}: WRONG, ${seconds} s")
    endif()
  endwhile()
endif()

# ---- The one that starts them ----
set(but "") # what Windows needs
if(ANDROID OR NOT CMAKE_HOST_WIN32)
  set(but -DSCFA_DEPENDENCIES_OF_ALL=ON -DSCFA_DEPENDENCIES_BUT=dxsdk)
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" ${but} -P "${ROOT}/cmake/ScfaDependencies.cmake" WORKING_DIRECTORY "${ROOT}"
  RESULT_VARIABLE status)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "dependencies/ could not be made ready. The reason stands above.")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
scfa_glob_pattern(all "${WORK}")
file(GLOB left "${all}/start-*")
list(LENGTH left count_left)
if(count_left)
  message(STATUS "${count_left} folders start-* of other starts are in ${WORK}; when none of them runs, they can go")
endif()
set(own "")
while(NOT own OR EXISTS "${own}")
  string(RANDOM LENGTH 8 ALPHABET 0123456789abcdefghijklmnopqrstuvwxyz name)
  set(own "${WORK}/start-${name}")
endwhile()
set(WORK "${own}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/next.txt" 0)

set(SCFA_ROOT "${ROOT}")
if(CMAKE_HOST_LINUX) # CMake gives the whole computer's numbers there, also in a container
  include("${CMAKE_CURRENT_LIST_DIR}/launch/systems/linux.cmake")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/launch/steps.cmake")
scfa_machine(workers memory cores)
cmake_host_system_information(RESULT free QUERY AVAILABLE_PHYSICAL_MEMORY)
if(free LESS memory)
  set(memory ${free})
endif()
# 1 GB for each: the configure, and up to six compilers of a few lines that it asks at once (_scfa_try_run of
# ScfaTrySettings.cmake). These work for a moment, so they take part in the processors and are no worker less.
math(EXPR fit "${memory} / 1024")
foreach(most IN ITEMS ${fit} ${count})
  if(workers GREATER most)
    set(workers ${most})
  endif()
endforeach()
if(workers LESS 1)
  set(workers 1)
endif()
message(STATUS "${count} presets, ${workers} at once")
set(programs "")
foreach(number RANGE 1 ${workers}) # a chain of programs runs at the same time, and none of these prints into the next
  list(APPEND programs COMMAND "${CMAKE_COMMAND}" "-DWORKER=${number}" "-DWORK=${WORK}" "-DANDROID=${ANDROID}"
    -P "${CMAKE_CURRENT_LIST_FILE}")
endforeach()
execute_process(${programs} RESULTS_VARIABLE statuses OUTPUT_QUIET)
list(REMOVE_ITEM statuses 0)

set(wrong "")
set(warnings "")
foreach(preset IN LISTS presets)
  if(EXISTS "${WORK}/${preset}.right") # the log of the others is shown whole
    file(READ "${WORK}/${preset}.log" text)
    string(REPLACE ";" "," text "${text}")
    string(REGEX MATCHALL "CMake (Deprecation )?Warning[^\n]*\n([ ][^\n]*\n|\n)*" found "${text}")
    foreach(warning IN LISTS found)
      string(MD5 one "${warning}")
      list(APPEND warnings ${one})
      set(text_${one} "${warning}")
      list(APPEND presets_${one} ${preset})
    endforeach()
  endif()
  if(NOT EXISTS "${WORK}/${preset}.right")
    list(APPEND wrong "${preset}")
    foreach(log IN ITEMS "${WORK}/${preset}.log" "${WORK}/${preset}.log.check")
      if(EXISTS "${log}")
        file(READ "${log}" text)
        message(NOTICE "\n---- ${preset} ----\n${text}")
      endif()
    endforeach()
  endif()
endforeach()
if(wrong OR statuses)
  foreach(preset IN LISTS presets)
    file(REMOVE_RECURSE "${WORK}/${preset}")
  endforeach()
else()
  file(REMOVE_RECURSE "${WORK}")
endif()
list(REMOVE_DUPLICATES warnings)
foreach(one IN LISTS warnings) # once, though most presets have the same
  list(REMOVE_DUPLICATES presets_${one})
  list(JOIN presets_${one} ", " names)
  message(NOTICE "\n---- ${names} ----\n${text_${one}}")
endforeach()
if(wrong)
  list(JOIN wrong ", " wrong)
  message(FATAL_ERROR "Not as it should be: ${wrong}. The reason stands above, at each. The logs are in ${WORK}.")
elseif(statuses)
  message(FATAL_ERROR "A program that looks at the presets ended badly: ${statuses}. The logs are in ${WORK}.")
endif()
list(JOIN presets ", " presets)
message(STATUS "Right: ${presets}")
