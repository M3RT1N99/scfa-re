# A small program of ours that needs no other part of the game, built in seconds and started at once: the checks of a pull
# request (cmake/gates/Check.cmake). They run where nothing of the game is built, and before anything is.
#
#   scfa_small_tool()   builds one.

# Engine addition: https://github.com/Draiget/scfa-re/issues/941
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# scfa_small_tool(<out> <target> <source> <build>)
#
# Builds the project <source>, a folder by its path from the root, in the folder <build>, and sets <out> to its program
# <target>. The build does nothing when no source of it changed, and says something only when it fails. The folder stays
# locked until this script ends: two that run at once wait for each other.
function(scfa_small_tool out target source build)
  get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  file(MAKE_DIRECTORY "${build}")
  file(LOCK "${build}/lock" GUARD PROCESS RESULT_VARIABLE why)
  if(why)
    message(FATAL_ERROR "${build}/lock: ${why}")
  endif()

  set(program "${build}/${target}")
  if(CMAKE_HOST_WIN32)
    set(toolchain clang-cl-x64)
    string(APPEND program ".exe")
  elseif(CMAKE_HOST_APPLE)
    set(toolchain macos-clang-arm64)
  else()
    cmake_host_system_information(RESULT processor QUERY OS_PLATFORM)
    if(processor STREQUAL "aarch64")
      set(toolchain linux-clang-arm64)
    else()
      set(toolchain linux-clang-x64)
    endif()
  endif()
  if(NOT EXISTS "${build}/build.ninja")
    # With the compiler of this computer's builds; one that only runs these programs has none, and any for C++23 will do.
    set(first "")
    foreach(compiler "-DCMAKE_TOOLCHAIN_FILE=${root}/cmake/toolchains/${toolchain}.cmake" -UCMAKE_TOOLCHAIN_FILE)
      execute_process(COMMAND "${CMAKE_COMMAND}" --fresh -S "${root}/${source}" -B "${build}" -G Ninja
        -DCMAKE_BUILD_TYPE=Release "${compiler}" OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE status)
      if(status EQUAL 0)
        break()
      endif()
      file(REMOVE "${build}/build.ninja")
      if(first STREQUAL "")
        set(first "${said}") # what this computer's builds lack, and how to get it
      endif()
    endforeach()
    if(NOT status EQUAL 0)
      message("${first}\n\nWithout ${toolchain}.cmake:\n${said}")
      message(FATAL_ERROR
        "${source} was not configured (${status}): it needs the compiler of the game or another for C++23")
    endif()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}"
    OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE status)
  if(NOT status EQUAL 0)
    message("${said}")
    message(FATAL_ERROR "${source} did not build (${status})")
  endif()
  set(${out} "${program}" PARENT_SCOPE)
endfunction()
