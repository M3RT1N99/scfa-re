# Which workflows GitHub has, for `check` and for cmake/launch/check-files.cmake, so that both see the same ones.
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/../ScfaGlob.cmake")
get_filename_component(SCFA_WORKFLOWS "${CMAKE_CURRENT_LIST_DIR}/../../.github/workflows" ABSOLUTE)

# Sets <out> to their names, the files without folder and ending.
function(scfa_workflow_names out)
  scfa_glob_pattern(pattern "${SCFA_WORKFLOWS}")
  file(GLOB files RELATIVE "${SCFA_WORKFLOWS}" "${pattern}/*.yml" "${pattern}/*.yaml")
  list(TRANSFORM files REPLACE "[.]ya?ml$" "")
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# Sets <out> to the text of the workflow <name>.
function(scfa_read_workflow out name)
  set(file "${SCFA_WORKFLOWS}/${name}.yml")
  if(NOT EXISTS "${file}")
    set(file "${SCFA_WORKFLOWS}/${name}.yaml")
  endif()
  file(READ "${file}" text)
  set(${out} "${text}" PARENT_SCOPE)
endfunction()
