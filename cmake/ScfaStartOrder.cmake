# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/610
#
# The order in which a program runs its static initializers. The engine registers its types, Lua functions and
# serializers in them, so it has to be the order of the link, the same on every system.
#
#   scfa_check_start_order(<program>)   each link of <program> that ThinLTO optimizes looks at its order, and fails
#   scfa_start_order(<out> <program> <map> [EARLY])   the files whose initializers <program> runs, in that order. With
#     EARLY those that run before all others (src/scfa/core/reflection/StaticInitPhase.h). A Mac program does not name
#     the files of these, so there <out> is empty.
#
# GUARDED(sim-parity): the look at each program.
#   Why: the linker puts the object of a file that ThinLTO does not optimize, or that it optimizes in one piece with
#     others, before all the rest. Nothing says so: the program links and starts.
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/EffectRules.cpp keeps it in place. At each run it
#     also compares with the link turned round, and fails when it finds no difference.
#   To change it: another linker needs its own way to be asked in scfa_start_order.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# Sets <out> to the files (Name.cpp) whose static initializers <program> runs, in that order. The linker's <map> names
# them. That of Apple's linker does not, so there Apple's own tool reads the program. An object that the linker made of
# several files has the name of the program instead.
function(scfa_start_order out program map)
  set(names "")
  if(CMAKE_HOST_APPLE AND NOT map AND "EARLY" IN_LIST ARGN)
    message(VERBOSE "${program}: the files of the early initializers have no names here")
  elseif(CMAKE_HOST_APPLE AND NOT map)
    # For a library dyld_info also names them. For a program it gives their places alone, and nm has the names there. The
    # places count from the start of the file, which nm puts at 0x100000000 for a program and at 0 for a library.
    execute_process(COMMAND xcrun nm "${program}" OUTPUT_VARIABLE symbols ERROR_VARIABLE said)
    string(REGEX MATCHALL "[0-9a-f]+ t __GLOBAL__sub_I_[^\n]+" symbols "${symbols}")
    foreach(symbol IN LISTS symbols)
      if(symbol MATCHES "([0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]) t __GLOBAL__sub_I_(.+)$")
        string(TOUPPER "${CMAKE_MATCH_1}" place)
        set("named_${place}" "${CMAKE_MATCH_2}")
      endif()
    endforeach()
    execute_process(COMMAND xcrun dyld_info -inits "${program}" OUTPUT_VARIABLE said ERROR_VARIABLE said)
    string(REGEX MATCHALL "0x[0-9A-F]+" places "${said}")
    set(names "")
    foreach(place IN LISTS places)
      string(REGEX REPLACE "^0x" "" place "${place}")
      if(DEFINED "named_${place}")
        list(APPEND names "${named_${place}}")
      endif()
    endforeach()
    list(TRANSFORM names REPLACE "[.]llvm[.][0-9]+$" "")
  else()
    set(section "init_array|CRT[$]XCU")
    if("EARLY" IN_LIST ARGN)
      set(section "init_array[.]0*101|CRT[$]XCL") # Clang writes the 101 as it is, GCC with zeros before it
    endif()
    file(STRINGS "${map}" names REGEX "[.]o(bj)?:\\([.](${section})\\)")
    list(TRANSFORM names REPLACE "[.]o(bj)?:\\([^()]*\\)$" "")
    list(TRANSFORM names REPLACE "^.*[/\\\\ ]" "")
    list(TRANSFORM names REPLACE "^.*[.]lto[.]" "")
  endif()
  set(${out} "${names}" PARENT_SCOPE)
endfunction()

function(scfa_check_start_order program)
  if(NOT "THINLTO" IN_LIST SCFA_SWITCHES_ON)
    return()
  endif()
  if(NOT CMAKE_GENERATOR STREQUAL "Ninja")
    string(CONCAT text "${program}: the order of its static initializers can be read only in a build with Ninja "
      "(cmake -G Ninja), and this one is for ${CMAKE_GENERATOR}.")
    if(SCFA_MODE_USED STREQUAL "RELEASE")
      message(FATAL_ERROR "${text} People would get this game unchecked.")
    else()
      message(NOTICE "NOTE: ${text}")
    endif()
    return()
  endif()
  set(map "")
  if(NOT APPLE)
    set(map "${CMAKE_BINARY_DIR}/start-order/${program}.map")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/start-order")
    if(MSVC)
      target_link_options(${program} PRIVATE "/lldmap:${map}")
    else()
      target_link_options(${program} PRIVATE "-Wl,-Map=${map}")
    endif()
  endif()
  add_custom_command(TARGET ${program} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DBUILD=${CMAKE_BINARY_DIR}" "-DTARGET=${program}" "-DPROGRAM=$<TARGET_FILE:${program}>"
            "-DMAP=${map}" -P "${PROJECT_SOURCE_DIR}/cmake/ScfaStartOrder.cmake"
    VERBATIM)
  # After an edit here a program that is linked already is looked at again.
  set_property(TARGET ${program} APPEND PROPERTY LINK_DEPENDS "${PROJECT_SOURCE_DIR}/cmake/ScfaStartOrder.cmake")
endfunction()

# Sets <out> to the first two neighbours of the list <started> that stand the other way round in <ARGN>, ""
# without any, and <count> to how many of <started> were compared.
function(_scfa_order_compare out count started)
  set(place 0)
  foreach(name IN LISTS ARGN)
    math(EXPR place "${place} + 1")
    if(DEFINED "at_${name}")
      set("at_${name}" 0) # two files of one name: nobody can say which one it is
    else()
      set("at_${name}" ${place})
    endif()
  endforeach()
  set(compared 0)
  set(before 0)
  set(last "")
  set(wrong "")
  foreach(name IN ITEMS ${started})
    if(NOT DEFINED "at_${name}" OR "${at_${name}}" EQUAL 0)
      continue()
    endif()
    math(EXPR compared "${compared} + 1")
    if("${at_${name}}" LESS before AND wrong STREQUAL "")
      set(wrong "${last} before ${name}")
    endif()
    set(before "${at_${name}}")
    set(last "${name}")
  endforeach()
  set(${out} "${wrong}" PARENT_SCOPE)
  set(${count} ${compared} PARENT_SCOPE)
endfunction()

# Fails when <program>, linked from the files <...> in that order, runs their static initializers in another one, or when
# the <map> of the linker does not show it.
function(scfa_look_at_order program map)
  set(linked "${ARGN}")
  set(turned_round "${linked}")
  list(REVERSE turned_round)
  get_filename_component(own "${program}" NAME)
  set(counts "")
  foreach(phase IN ITEMS early ordinary)
    if(phase STREQUAL "early" AND CMAKE_HOST_APPLE AND NOT map)
      continue()
    endif()
    string(TOUPPER "${phase}" word)
    scfa_start_order(started "${program}" "${map}" ${word})
    _scfa_order_compare(wrong count "${started}" ${linked})
    _scfa_order_compare(turned count_turned "${started}" ${turned_round})
    list(LENGTH started all)
    math(EXPR half "${all} / 2")
    if("${own}.lto" IN_LIST started)
      message(FATAL_ERROR "${own}: the linker made one object of several files, and runs their static initializers before "
        "all others. Compare the row split-units of cmake/settings.")
    elseif(wrong)
      message(FATAL_ERROR "${own}: static initializers do not run in the order of the link: ${wrong}. Was the first of the "
        "two compiled with other options than the engine's (cmake/settings/fast.cmake, thinlto)?")
    elseif(count LESS_EQUAL half OR turned STREQUAL "")
      message(FATAL_ERROR "${own}: cmake/ScfaStartOrder.cmake no longer sees the order of the ${phase} static "
        "initializers: it knows ${count} of ${all}, and with the link turned round it finds this difference: `${turned}`.")
    endif()
    list(APPEND counts "${count} ${phase}")
  endforeach()
  list(JOIN counts " and " counts)
  message(STATUS "${own}: the static initializers of ${counts} files run in the order of the link")
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  return()
endif()

# ---- The look at one program ----

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
file(STRINGS "${BUILD}/build.ninja" linked REGEX "^build .*: CXX_(EXECUTABLE|SHARED_LIBRARY)_LINKER__${TARGET}_")
string(REGEX REPLACE " [|] .*$" "" linked "${linked}")
string(REPLACE " " ";" linked "${linked}")
list(FILTER linked INCLUDE REGEX "[.]o(bj)?$")
list(TRANSFORM linked REPLACE "^.*[/\\\\]" "")
list(TRANSFORM linked REPLACE "[.]o(bj)?$" "")
scfa_look_at_order("${PROGRAM}" "${MAP}" ${linked})
