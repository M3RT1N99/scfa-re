# The x87 math of the POSIX builds: which implementation the simulation takes, and what checks the software one.
# Included by cmake/ScfaPosix.cmake after scfa_sim exists.
#
# It has its own file so that .github/workflows/x87-reference.yml can start on a change here and not on every change
# to the build: https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#checks

# --- Selection --------------------------------------------------------------------------
# The 64-bit half of legacy/math/X87Math.cpp (the msvc8_x87_* routines, legacy/math/X87Routines.h): on x86-64 the
# x87 unit runs them, in GNU syntax for System V; without one (ARM64) they are software, with Intel's bits
# (legacy/math/X87Soft.h).
option(SCFA_SOFT_X87 "Run legacy/math's x87 routines in software even where an x87 unit exists" OFF)
if(SCFA_ARCH_X87)
  enable_language(ASM)
endif()
# Its files, and how they are compiled.
include(ScfaX87Codegen)
scfa_x87_codegen_options()
# Compiled once: the checks below link the very objects the simulation runs.
add_library(scfa_x87_soft STATIC EXCLUDE_FROM_ALL ${SCFA_X87_SOFT_SOURCES})
target_include_directories(scfa_x87_soft PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_options(scfa_x87_soft PRIVATE "SHELL:-include platform/PlatformDefines.h")
target_link_libraries(scfa_x87_soft PUBLIC scfa_codegen)
if(SCFA_ARCH_X87 AND NOT SCFA_SOFT_X87)
  target_sources(scfa_sim PRIVATE "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Math64.S")
else()
  target_link_libraries(scfa_sim PUBLIC scfa_x87_soft)
  # It defines the routines' msvc8_x87_* names, which X87Math64.S has otherwise.
  target_compile_definitions(scfa_x87_soft PRIVATE SCFA_SOFT_X87=1)
  target_compile_definitions(scfa_sim_settings INTERFACE SCFA_SOFT_X87=1)
endif()

# --- Checks -----------------------------------------------------------------------------
# scfa_x87_cases: the software with the inputs, digests and files every check shares (tools/x87-oracle/X87Cases.h).
add_library(scfa_x87_cases OBJECT EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87Cases.cpp"
  ${SCFA_X87_TESTING_SOURCES})
target_include_directories(scfa_x87_cases PUBLIC "${PROJECT_SOURCE_DIR}/tools/x87-oracle")
target_compile_options(scfa_x87_cases PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include platform/PlatformDefines.h>")
target_link_libraries(scfa_x87_cases PUBLIC scfa_x87_soft -pthread)

# How the two recorders below write what took them hours, and its test on files in memory. Neither is a part of the
# comparison, so a change here does not start the workflow.
add_library(scfa_x87_files STATIC EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87Files.cpp")
target_link_libraries(scfa_x87_files PUBLIC scfa_x87_cases)
add_executable(scfa_x87_files_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87FilesTests.cpp")
target_link_libraries(scfa_x87_files_tests PRIVATE scfa_x87_files scfa_x87_cases gtest_main)
add_test(NAME x87_files COMMAND scfa_x87_files_tests)
set_tests_properties(x87_files PROPERTIES LABELS "Sim")
set_target_properties(scfa_x87_files_tests PROPERTIES FOLDER "Tests/Sim")

# In every build: known results, special values, and the hard cases with Intel's outputs.
add_executable(scfa_x87_soft_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87SoftTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87HardCaseTests.cpp")
target_link_libraries(scfa_x87_soft_tests PRIVATE scfa_x87_cases gtest_main)
# The hard cases go into the program, which CI also runs on machines without the sources. CMake writes
# the header: the oldest compilers of cmake/settings/tools.cmake have no #embed.
set(_scfa_x87_hard_cases "${PROJECT_SOURCE_DIR}/tests/x87_reference/hard-cases.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_scfa_x87_hard_cases}")
file(READ "${_scfa_x87_hard_cases}" _text)
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/x87-generated/x87-hard-cases.inc" CONTENT "R\"x87(${_text})x87\"\n" @ONLY)
target_include_directories(scfa_x87_soft_tests PRIVATE "${CMAKE_BINARY_DIR}/x87-generated")
add_test(NAME x87_soft COMMAND scfa_x87_soft_tests)

# In every build: the fast paths against the model, each helper against exact integer arithmetic
# (tests/x87_soft/X87Reference.h), and the simulation's functions in front of them. Not in the full check, which
# compares the same routines with Intel, so a change of these tests does not start it.
add_executable(scfa_x87_fast_tests EXCLUDE_FROM_ALL
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87FastTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87SoftDivisionTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/HeightInterpolationTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87RoundingTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87DoubleTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87MicroOpsTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87RegisterTests.cpp"
  "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87IntegerTests.cpp")
target_link_libraries(scfa_x87_fast_tests PRIVATE gtest_main)
add_test(NAME x87_fast COMMAND scfa_x87_fast_tests)

# Tools for a change of the software (docs/development/X87_MATH.md, Checks):
# - scfa_x87_fast_proof: every float of the one-operand routines, a corpus and a search next to the rounding midpoints
#   for the rest, fast paths against the model.
# - scfa_x87_helper_sweep: the helpers of the tests above over their whole domain.
# - scfa_x87_stage_bench: the cost of each stage (reduction, evaluation, rounding decision, model, whole routine).
add_executable(scfa_x87_fast_proof EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87FastProof.cpp")
add_executable(scfa_x87_helper_sweep EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87HelperSweep.cpp")
add_executable(scfa_x87_stage_bench EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87StageBench.cpp")
foreach(_target scfa_x87_fast_tests scfa_x87_fast_proof scfa_x87_helper_sweep scfa_x87_stage_bench)
  target_sources(${_target} PRIVATE ${SCFA_X87_TESTING_SOURCES})
  target_include_directories(${_target} PRIVATE "${PROJECT_SOURCE_DIR}")
  target_compile_options(${_target} PRIVATE "SHELL:-include platform/PlatformDefines.h")
  target_link_libraries(${_target} PRIVATE scfa_x87_soft -pthread)
endforeach()
# These also run X87Math.cpp on the software, where the simulation of this build uses the x87 unit too.
foreach(_target scfa_x87_fast_tests scfa_x87_helper_sweep)
  target_sources(${_target} PRIVATE
    "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Math.cpp" "${PROJECT_SOURCE_DIR}/src/legacy/math/Libm.cpp")
  target_compile_definitions(${_target} PRIVATE SCFA_SOFT_X87=1)
endforeach()

# On any CPU: every input against the digests an Intel CPU gave.
add_executable(scfa_x87_soft_digest EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87SoftDigest.cpp")
target_link_libraries(scfa_x87_soft_digest PRIVATE scfa_x87_cases)
# Without symbols, debug lines and a build id, equal code gives an equal program. The workflow compares the program with
# the base's, to skip the full check after a comment or a rename.
if(SCFA_PLATFORM_ANDROID)
  scfa_options_for(_options link x87-digest)
  target_link_options(scfa_x87_soft_digest PRIVATE ${_options})
endif()

# Chooses the inputs of the hard cases.
add_executable(scfa_x87_hard_cases EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87HardCases.cpp")
target_link_libraries(scfa_x87_hard_cases PRIVATE scfa_x87_files scfa_x87_cases)

# On an Intel CPU, which the stored hard cases prove it to be: records the digests and the hard cases' outputs.
if(SCFA_ARCH_X87 AND NOT SCFA_SOFT_X87)
  add_executable(scfa_x87_oracle EXCLUDE_FROM_ALL
    "${PROJECT_SOURCE_DIR}/tools/x87-oracle/X87Oracle.cpp"
    "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Math64.S")
  target_link_libraries(scfa_x87_oracle PRIVATE scfa_x87_files scfa_x87_cases)
  target_include_directories(scfa_x87_oracle PRIVATE "${CMAKE_BINARY_DIR}/x87-generated")
endif()

# --- What starts the full check ---------------------------------------------------------
# tests/x87_soft/X87WorkflowTests.cpp holds the workflow's path filter equal to these files, what they include and the
# toolchain files of its builds, and its jobs to every part of every set.
add_executable(scfa_x87_workflow_tests EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tests/x87_soft/X87WorkflowTests.cpp")
target_link_libraries(scfa_x87_workflow_tests PRIVATE scfa_x87_cases gtest_main)
# The three programs the workflow runs, and their libraries. Not scfa_x87_oracle and scfa_x87_hard_cases: what they make
# is stored in tests/x87_reference, and only a change there changes a check.
set(_scfa_x87_inputs "")
foreach(_target scfa_x87_soft scfa_x87_cases scfa_x87_soft_tests scfa_x87_soft_digest scfa_x87_workflow_tests)
  get_target_property(_sources ${_target} SOURCES)
  list(APPEND _scfa_x87_inputs ${_sources})
endforeach()
scfa_glob_pattern(_scfa_x87_root "${PROJECT_SOURCE_DIR}")
file(GLOB _scfa_x87_settings CONFIGURE_DEPENDS "${_scfa_x87_root}/cmake/settings/*.cmake")
# The profile that the ARM64 build of the workflow takes, the names it is found by, and what makes both ready: another
# recording gives the routines another machine code.
scfa_processors(_scfa_x87_rows ANDROID ARM64)
list(GET _scfa_x87_rows 0 _scfa_x87_row)
scfa_processor_profile(_scfa_x87_profile "${_scfa_x87_row}" ANDROID)
# One for a single compiler goes before it, so each of them counts from the day it is stored.
cmake_path(GET _scfa_x87_profile FILENAME _scfa_x87_name)
string(REGEX REPLACE "(-[a-z]+-[0-9]+)?[.]profdata$" "" _scfa_x87_name "${_scfa_x87_name}")
file(GLOB _scfa_x87_profiles CONFIGURE_DEPENDS "${_scfa_x87_root}/cmake/pgo/${_scfa_x87_name}*.profdata")
list(APPEND _scfa_x87_inputs
  ${_scfa_x87_profiles}
  "${PROJECT_SOURCE_DIR}/cmake/pgo/apple-to-ndk.txt"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaPgoNames.cmake"
  # Intel's results: the program holds the hard cases, scfa_x87_soft_digest reads the digests.
  "${_scfa_x87_hard_cases}"
  "${PROJECT_SOURCE_DIR}/tests/x87_reference/digests.txt"
  # The compiler settings; the tests read the toolchain files from the two builds the workflow makes.
  "${CMAKE_CURRENT_LIST_FILE}"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaX87Codegen.cmake"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaCheckX87Commands.cmake"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaCodegen.cmake"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaCompilerCache.cmake"
  ${_scfa_x87_settings}
  "${PROJECT_SOURCE_DIR}/.github/workflows/x87-reference.yml"
  # What the workflow builds, and with which NDK, and which row of cmake/settings a build gets. The rest of the command
  # (cmake/launch) can stop the workflow and not change its programs.
  "${PROJECT_SOURCE_DIR}/cmake/launch/checks/x87-reference.cmake"
  "${PROJECT_SOURCE_DIR}/cmake/launch/commands/check.cmake"
  "${PROJECT_SOURCE_DIR}/.github/actions/**"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaSettings.cmake"
  "${PROJECT_SOURCE_DIR}/cmake/ScfaApplySettings.cmake"
  # What every configured build reads (tests/launch/ActionsCacheRules.cpp, WhatABuildReadsIsInItsFilter). After such a
  # change the comparison with the base's program says whether the sets run.
  "${PROJECT_SOURCE_DIR}/.gitmodules"
  "${PROJECT_SOURCE_DIR}/CMakeLists.txt"
  "${PROJECT_SOURCE_DIR}/CMakePresets.json"
  "${PROJECT_SOURCE_DIR}/dependencies/patches/**"
  "${PROJECT_SOURCE_DIR}/dependencies/zlib"
  "${PROJECT_SOURCE_DIR}/docs/reference/SWITCHES.md")
list(JOIN _scfa_x87_inputs "\n" _scfa_x87_inputs)
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/x87-inputs.txt" CONTENT "${_scfa_x87_inputs}\n" @ONLY)
target_compile_definitions(scfa_x87_workflow_tests PRIVATE
  SCFA_SOURCE_DIR="${PROJECT_SOURCE_DIR}" SCFA_BUILD_DIR="${CMAKE_BINARY_DIR}")
# It counts the commands of each file, and a multi-configuration generator writes one for each configuration.
get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _multi_config)
  add_test(NAME x87_workflow COMMAND scfa_x87_workflow_tests)
  set_tests_properties(x87_workflow PROPERTIES LABELS "Sim")
endif()
set_target_properties(scfa_x87_workflow_tests PROPERTIES FOLDER "Tests/Sim")
set_target_properties(scfa_x87_soft_tests scfa_x87_fast_tests PROPERTIES FOLDER "Tests/Sim")
set_tests_properties(x87_soft x87_fast PROPERTIES LABELS "Sim")
