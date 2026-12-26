# In a file of its own: cmake/deps asks it too where SCFA_FETCH_DEPENDENCIES=OFF leaves ScfaDependencies.cmake out.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# Sets <folder> to where the library <name> is: a folder of somebody's own, which <variable> or the environment names and
# nothing here changes, or dependencies/<name>. Sets <ours> to ON for the second. The usual folder is never kept in the
# cache: it would look like somebody's own at the next configure, and the library would stay at its old release. A build
# folder that has it there from before loses it. https://github.com/Draiget/scfa-re/issues/884
function(scfa_library_folder folder ours name variable)
  set(own "${${variable}}")
  if(DEFINED ENV{${variable}})
    file(TO_CMAKE_PATH "$ENV{${variable}}" own)
  endif()
  set(usual "${SCFA_DEPENDENCIES_DIR}/${name}")
  # One folder has many spellings: with a slash at its end, from the build folder, or with other capitals on Windows.
  foreach(one IN ITEMS "${own}" "${usual}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../dependencies/${name}")
    if(NOT one STREQUAL "")
      cmake_path(ABSOLUTE_PATH one BASE_DIRECTORY "${CMAKE_BINARY_DIR}" NORMALIZE) # it need not be there yet
      string(REGEX REPLACE "(.)/$" "\\1" one "${one}")
      if(CMAKE_HOST_WIN32)
        string(TOLOWER "${one}" one)
      endif()
    endif()
    list(APPEND spelled "x${one}")
  endforeach()
  list(POP_FRONT spelled mine)
  if(mine STREQUAL "x" OR mine IN_LIST spelled)
    unset(${variable} CACHE)
    set(${folder} "${usual}" PARENT_SCOPE)
    set(${ours} ON PARENT_SCOPE)
  else()
    set(${variable} "${own}" CACHE PATH "Somebody's own folder of ${name}" FORCE) # Ninja configures without the environment
    set(${folder} "${own}" PARENT_SCOPE)
    set(${ours} OFF PARENT_SCOPE)
  endif()
endfunction()
