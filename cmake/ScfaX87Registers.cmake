# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Added in our engine implementation.
#
#   scfa_check_x87_registers(<program>)   each link of the 32-bit <program> fails when an SSE register is read after an
#                                         x87 calculation without being written in between
#
# GUARDED(sim-parity): the look at each 32-bit program. tools/x87-registers/X87Registers.h says why, and what it does
# not see; tests/launch/X87RegistersTests.cpp shows that the reader finds the fault.
#   It reads the finished program because only the linker decides (ThinLTO) which x87 block stands inside which caller.
#   Cost: under two seconds for each link of a program with 9 MB of code.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

if(NOT CMAKE_SCRIPT_MODE_FILE)
  function(scfa_check_x87_registers program)
    if(NOT TARGET scfa_x87_registers)
      add_executable(scfa_x87_registers "${PROJECT_SOURCE_DIR}/tools/x87-registers/X87Registers.cpp")
      target_compile_features(scfa_x87_registers PRIVATE cxx_std_23)
      scfa_ours(scfa_x87_registers)
      set_target_properties(scfa_x87_registers PROPERTIES EXCLUDE_FROM_ALL ON FOLDER "Tools")
    endif()
    add_dependencies(${program} scfa_x87_registers)
    set(script "${PROJECT_SOURCE_DIR}/cmake/ScfaX87Registers.cmake")
    set_property(TARGET ${program} APPEND PROPERTY LINK_DEPENDS "${script}" "$<TARGET_FILE:scfa_x87_registers>")
    add_custom_command(TARGET ${program} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" "-DLLVM=${SCFA_LLVM_ROOT}/bin" "-DREADER=$<TARGET_FILE:scfa_x87_registers>"
              "-DEXE=$<TARGET_FILE:${program}>"
              -P "${script}"
      COMMENT "Checking ${program}: no SSE register lives on over an x87 calculation"
      VERBATIM)
  endfunction()
  return()
endif()

execute_process(
  COMMAND "${LLVM}/llvm-objdump.exe" -d --no-show-raw-insn --x86-asm-syntax=intel -j .text "${EXE}"
  COMMAND "${READER}"
  OUTPUT_VARIABLE finds
  ERROR_VARIABLE said
  RESULTS_VARIABLE results)
if(results STREQUAL "0;0")
  return()
endif()
if(NOT results STREQUAL "0;1")
  message(FATAL_ERROR "${EXE} could not be checked for SSE registers that live on over an x87 calculation "
    "(llvm-objdump and the reader ended with ${results}): ${said}")
endif()

string(REGEX REPLACE "[ \t]+" " " finds "${finds}")
string(REGEX MATCHALL "[^\n]+\n[^\n]+" finds "${finds}")
list(LENGTH finds count)
list(SUBLIST finds 0 20 finds) # more of them say nothing new
set(places "")
foreach(find IN LISTS finds)
  string(REGEX MATCH "^ *([0-9a-f]+): ([^\n]*)\n *([0-9a-f]+): (.*)$" find "${find}")
  set(where "x87 ${CMAKE_MATCH_2} at 0x${CMAKE_MATCH_1}, then ${CMAKE_MATCH_4} at 0x${CMAKE_MATCH_3}")
  # The function with the block, and the ones that it was inlined into, from the .pdb beside the program.
  execute_process(COMMAND "${LLVM}/llvm-symbolizer.exe" "--obj=${EXE}" -p "0x${CMAKE_MATCH_1}"
    OUTPUT_VARIABLE function ERROR_VARIABLE function_error OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT function)
    set(function "a function without a name (${function_error})")
  endif()
  if(function MATCHES "[?][?]") # without the lines of the sources it is the nearest name, often a wrong one
    set(function "near ${function}")
  endif()
  string(REPLACE "\n" "\n   " function "${function}")
  string(APPEND places "\n  ${function}\n      ${where}")
endforeach()
message(FATAL_ERROR
  "${EXE}: a value stays in an SSE register over an x87 calculation, places: ${count}. The first ones:\n${places}\n\n"
  "  Why this stops the build: on a Mac with Apple silicon the 32-bit game can then compute with a wrong register,\n"
  "  and its player leaves the others' game. No test on another computer shows it.\n"
  "  What to do: write the x87 block of the first function named at each place with SCFA_X87\n"
  "  (src/legacy/math/X87Block.h), which tells the compiler to keep nothing there.\n"
  "  More: https://github.com/Draiget/scfa-re/blob/master/docs/development/RETAIL_REPLAY_PARITY.md")
