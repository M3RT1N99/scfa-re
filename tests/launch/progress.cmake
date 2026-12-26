# Runs a step beside the reader of its log, as in a workflow, with a line each second: with WORKS=ON one that counts on,
# else one that stands. For the test Programs.AWorkflowTellsAStepThatStandsFromOneThatWorks.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
if(STEP)
  message("[1/9] first ${ODD}")
  foreach(number RANGE 2 5)
    if(NOT WORKS)
      message("      Start  7: a_test_that_waits")
      execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 5)
      break()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1.2)
    message("[${number}/9] next")
  endforeach()
  message(FATAL_ERROR "the step fails") # status 1
endif()
cmake_path(SET checkout NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../..")
set(SCFA_COMMAND scfa)
set(SCFA_HOST linux-x64)
set(SCFA_ROOT "${checkout}")
include("${checkout}/cmake/launch/steps.cmake")
set(SCFA_PROGRESS_SECONDS 1)
file(MAKE_DIRECTORY "${WORK}/tmp/logs")
set(SCFA_ROOT "${WORK}")
scfa_pack(odd "-DODD=a b;c]") # an argument that a list would break
string(REPEAT "clang x " 2000 long) # a command line in which one pattern for all of it looks for hours
scfa_run_with_progress(status tmp/logs/step.log step "${CMAKE_COMMAND}" -DSTEP=ON "-DWORKS=${WORKS}" "${odd}" "-DLONG=${long}"
  -P "${CMAKE_CURRENT_LIST_FILE}")
message("status ${status}")
