# Which ccache the builds of this checkout use, or why they do without one: for ScfaCompilerCache.cmake, and for
# `scfa health`, which has no project and gives the same reasons.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")
scfa_tool_of(SCFA_CCACHE_OLDEST ALL ccache RELEASE)

# Runs ccache with these arguments, for the function below, and sets _answer to what it prints. When that fails, what it
# said is the reason.
macro(_scfa_ask_ccache)
  execute_process(COMMAND "${_ccache}" ${ARGN} RESULT_VARIABLE _status OUTPUT_VARIABLE _answer ERROR_VARIABLE _said)
  if(NOT _status EQUAL 0)
    string(REGEX REPLACE "^ccache: error: |\n.*" "" _said "${_said}")
    if(_said STREQUAL "")
      set(_said "${_status}")
    endif()
    set(${why} "ccache fails: ${_said}" PARENT_SCOPE)
    set(SCFA_CCACHE_FAILED ON CACHE INTERNAL "ccache was there and failed in the last configure")
    return()
  endif()
endmacro()

# scfa_find_ccache(<ccache> <why> [<compiler> <folder> [<setting>=<value>...]])
#   Sets <ccache> to the program, or to "" and <why> to the reason. A program that <ccache> names already stays, when it
#   is still there. With a compiler, an empty source in <folder> is compiled through it: only that shows whether its
#   cache can be written.
function(scfa_find_ccache out why)
  # cmake/launch/configured.cmake runs CMake again while it is ON: a full disk or a lock passes.
  set(SCFA_CCACHE_FAILED OFF CACHE INTERNAL "ccache was there and failed in the last configure")
  set(_ccache "${${out}}")
  set(${out} "" PARENT_SCOPE)
  if(NOT CMAKE_HOST_WIN32 AND CMAKE_CURRENT_FUNCTION_LIST_DIR MATCHES ":") # ccache divides its lists there
    set(${why} "the path of this checkout holds a colon" PARENT_SCOPE)
    return()
  endif()
  if(NOT EXISTS "${_ccache}")
    unset(_ccache)
    find_program(_ccache ccache NO_CACHE)
  endif()
  if(NOT _ccache)
    set(${why} "ccache is not installed" PARENT_SCOPE)
    return()
  endif()
  _scfa_ask_ccache(--version)
  string(REGEX MATCH "[0-9.]+" _version "${_answer}")
  if(_version VERSION_LESS SCFA_CCACHE_OLDEST) # also when it says none
    set(${why} "${_ccache} is not ccache ${SCFA_CCACHE_OLDEST} or newer" PARENT_SCOPE)
    return()
  endif()
  _scfa_ask_ccache(--get-config disable)
  if(_answer MATCHES "true")
    set(${why} "ccache is switched off in its configuration" PARENT_SCOPE)
    return()
  endif()
  if(ARGC GREATER 2)
    set(_settings ${ARGN})
    list(REMOVE_AT _settings 0 1)
    set(_source "${ARGV3}/scfa-ccache")
    file(CONFIGURE OUTPUT "${_source}.cpp" CONTENT "")
    # Nothing before the compiler, as a developer's own settings may have it; and it writes, also what it has already.
    set(_object -o "${_source}.o")
    if(CMAKE_HOST_WIN32) # clang-cl
      set(_object "/Fo${_source}.obj")
    endif()
    _scfa_ask_ccache(${_settings} prefix_command= prefix_command_cpp= recache=true "${ARGV2}" -c "${_source}.cpp"
      ${_object})
  endif()
  set(${out} "${_ccache}" PARENT_SCOPE)
  set(${why} "" PARENT_SCOPE)
endfunction()
