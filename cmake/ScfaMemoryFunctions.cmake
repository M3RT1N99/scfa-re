# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/869
#
# The engine's own operator new and delete, as the libraries of a Mac see them.
#
#   scfa_check_memory_functions(<program>)   each link of <program> that ThinLTO optimizes looks at them, and fails
#
# GUARDED(crash): the look at each program.
#   Why: C++'s library is a file of the system on a Mac, and it calls the engine's operator new and delete too, by the names
#     that the program shows. Apple's linker drops one that no code of the program calls any more, which is so once ThinLTO
#     has put its few lines into each caller. The library then takes memory from the engine and gives it to the system.
#   Evidence: the released headless of 2026-12-23 showed `operator new` without `operator delete`, and a program with the
#     same objects ended at the first string that grew inside the library.
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/EffectRules.cpp keeps it in place;
#     tests/core/LibraryMemoryTests.cpp gives memory from one side to the other in a released build.
#   To change it: a new form of the operators in src/scfa/core/utils/Global.cpp needs SCFA_KEPT_FOR_LIBRARIES there, and
#     nothing here. On the other systems C++'s library is inside the program, where the linker sees each call.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# Sets <out> to the forms of operator new and delete that <file>, an object or a program, shows to others. NM is LLVM's:
# that of Xcode reads no object that a newer LLVM has written for the optimization across files.
function(_scfa_memory_functions out file)
  execute_process(COMMAND "${NM}" -gU "${file}" OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
  string(REGEX MATCHALL " __Z(n[wa]|d[la])[A-Za-z0-9_]*" symbols "${symbols}")
  string(REPLACE " " "" symbols "${symbols}")
  list(SORT symbols)
  set(${out} "${symbols}" PARENT_SCOPE)
endfunction()

function(scfa_check_memory_functions program)
  if(NOT APPLE OR NOT "THINLTO" IN_LIST SCFA_SWITCHES_ON OR NOT CMAKE_GENERATOR STREQUAL "Ninja")
    return() # with another generator ScfaStartOrder.cmake has already stopped a release
  endif()
  set(script "${PROJECT_SOURCE_DIR}/cmake/ScfaMemoryFunctions.cmake")
  add_custom_command(TARGET ${program} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DBUILD=${CMAKE_BINARY_DIR}" "-DTARGET=${program}" "-DPROGRAM=$<TARGET_FILE:${program}>"
            "-DNM=${CMAKE_NM}" -P "${script}"
    VERBATIM)
  set_property(TARGET ${program} APPEND PROPERTY LINK_DEPENDS "${script}")
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  return()
endif()

# ---- The look at one program ----

get_filename_component(own "${PROGRAM}" NAME)
file(STRINGS "${BUILD}/build.ninja" linked REGEX "^build .*: CXX_EXECUTABLE_LINKER__${TARGET}_")
string(REGEX MATCH " ([^ ]*/scfa/core/utils/Global[.]cpp[.]o)( |$)" linked "${linked}")
set(object "${CMAKE_MATCH_1}")
set(defined "")
if(object)
  _scfa_memory_functions(defined "${BUILD}/${object}")
endif()
if(NOT "__Znwm" IN_LIST defined OR NOT "__ZdlPv" IN_LIST defined)
  message(FATAL_ERROR "${own}: cmake/ScfaMemoryFunctions.cmake no longer finds the engine's operator new and delete. It "
    "looked into `${object}`, the object of src/scfa/core/utils/Global.cpp in this link.")
endif()
_scfa_memory_functions(shown "${PROGRAM}")
if(NOT shown STREQUAL defined)
  set(lost "${defined}")
  list(REMOVE_ITEM lost ${shown})
  list(JOIN lost " " lost)
  message(FATAL_ERROR "${own}: the linker dropped operators of the engine: ${lost}. C++'s library would take memory from "
    "the engine and give it to the system. Mark them in src/scfa/core/utils/Global.cpp (SCFA_KEPT_FOR_LIBRARIES).")
endif()
list(LENGTH shown count)
message(STATUS "${own}: C++'s library finds all ${count} operators new and delete of the engine")
