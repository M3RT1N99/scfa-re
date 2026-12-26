# Added in our engine implementation (https://github.com/Draiget/scfa-re/issues/1103): the build tools of a workflow's
# job. A job uses none that its computer brings, but those of cmake/settings/tools.cmake, and says which it used.
#
#   cmake "-DTOOLS=cmake ninja" -DFOLDER=<folder> -DPATHS=<file> -P cmake/ScfaJobTools.cmake
#     Puts each tool into FOLDER, its digest compared, and its folder into the file PATHS, one a line ($GITHUB_PATH).
#     With -DVARIABLES=<file> ($GITHUB_ENV) an "llvm" among them goes there as LLVM_ROOT and not into PATH: only the
#     toolchain files take it.
#   cmake "-DUSED=cmake ninja" -P cmake/ScfaJobTools.cmake
#     Prints the versions that the job finds, and stops when one is older than its RELEASE.
#
# The CMake of the computer runs the first, as nothing else is there yet.
# https://github.com/Draiget/scfa-re/blob/master/docs/development/TOOLCHAINS.md#the-tools-of-a-workflow

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/ScfaBringTools.cmake")

function(_scfa_job_install)
  set(ENV{SCFA_CACHE_DIR} "${FOLDER}")
  scfa_this_computer(computer)
  foreach(name IN LISTS TOOLS)
    set(system ALL)
    if(name STREQUAL "llvm")
      set(system MACOS) # Windows and Linux have actions of their own for it
    endif()
    scfa_fetch_tool(programs why ${system} ${name} "${computer}")
    if(programs STREQUAL "")
      message(FATAL_ERROR "The job gets no ${name}: ${why}")
    endif()
    if(name STREQUAL "llvm")
      get_filename_component(root "${programs}" DIRECTORY)
      file(APPEND "${VARIABLES}" "LLVM_ROOT=${root}\n")
      continue()
    endif()
    file(TO_NATIVE_PATH "${programs}" programs)
    file(APPEND "${PATHS}" "${programs}\n")
  endforeach()
endfunction()

function(_scfa_job_used)
  foreach(name IN LISTS USED)
    set(system ALL)
    unset(program_${name}) # a value, an empty one too, stops the search
    if(name STREQUAL "llvm")
      set(system MACOS)
      find_program(program_${name} clang PATHS "$ENV{LLVM_ROOT}/bin" NO_DEFAULT_PATH NO_CACHE)
    else()
      find_program(program_${name} "${name}" NO_CACHE)
    endif()
    if(NOT program_${name})
      message(FATAL_ERROR "The job has no ${name}")
    endif()
    execute_process(COMMAND "${program_${name}}" --version OUTPUT_VARIABLE said ERROR_VARIABLE said
      COMMAND_ERROR_IS_FATAL ANY)
    if(NOT said MATCHES "([0-9]+(\\.[0-9]+)+)")
      message(FATAL_ERROR "${program_${name}} does not say its version: ${said}")
    endif()
    set(found "${CMAKE_MATCH_1}")
    scfa_tool_of(release ${system} ${name} RELEASE)
    message(STATUS "${name} ${found}, ${program_${name}}")
    if(found VERSION_LESS release)
      message(FATAL_ERROR "The job uses ${name} ${found} of its computer, and cmake/settings/tools.cmake names ${release}."
        " Use .github/actions/tools before the first step that needs it")
    endif()
  endforeach()
endfunction()

separate_arguments(TOOLS)
separate_arguments(USED)
if(TOOLS AND FOLDER AND PATHS)
  file(TO_CMAKE_PATH "${FOLDER}" FOLDER)
  file(TO_CMAKE_PATH "${PATHS}" PATHS)
  _scfa_job_install()
elseif(USED)
  _scfa_job_used()
else()
  message(FATAL_ERROR "Usage: cmake \"-DTOOLS=<names>\" -DFOLDER=<folder> -DPATHS=<file> -P cmake/ScfaJobTools.cmake, or -DUSED=<names>")
endif()
