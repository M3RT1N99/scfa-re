# scfa-lua.nx2: FAF UI Lua that scfa-re ships until FAF releases it (data/fa-lua, written by
# tools/fa-lua/refresh.py; the engine side is src/moho/misc/ScfaLuaOverrides.h). The archive is a
# zip of manifest.txt and files/, packed again whenever one of them changes, and copied next to
# the executable of every target passed to scfa_stage_fa_lua_archive.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
# The release workflow packs files it refreshed that night, kept outside data/fa-lua: replacing the
# tracked files would make the build "-dirty" (cmake/ScfaBuildInfo.cmake, issue #525).
set(SCFA_FA_LUA_DIR "${PROJECT_SOURCE_DIR}/data/fa-lua" CACHE PATH "The manifest.txt and files/ that scfa-lua.nx2 is packed from")
file(TO_CMAKE_PATH "${SCFA_FA_LUA_DIR}" _scfa_fa_lua_dir) # backslashes: PowerShell's $PWD, in the Windows release job
set_property(CACHE SCFA_FA_LUA_DIR PROPERTY VALUE "${_scfa_fa_lua_dir}")
if(NOT EXISTS "${_scfa_fa_lua_dir}/manifest.txt")
  message(FATAL_ERROR "SCFA_FA_LUA_DIR: no manifest.txt in ${_scfa_fa_lua_dir}")
endif()
# A cache entry, not a plain variable: include_guard keeps a second include() (tests/) from
# running this file again, and a plain variable would exist only in the first one's directory.
set(SCFA_FA_LUA_ARCHIVE "${CMAKE_BINARY_DIR}/fa-lua/scfa-lua.nx2" CACHE INTERNAL "scfa-lua.nx2 as the build packs it")
scfa_glob_pattern(_scfa_pattern "${_scfa_fa_lua_dir}")
file(GLOB_RECURSE _scfa_fa_lua_files CONFIGURE_DEPENDS "${_scfa_pattern}/files/*")

# Sorted names and a fixed time stamp (scfa_pack_zip), so the same files give the same archive.
list(SORT _scfa_fa_lua_files)
set(_scfa_fa_lua_entries "manifest.txt")
foreach(_file IN LISTS _scfa_fa_lua_files)
  file(RELATIVE_PATH _entry "${_scfa_fa_lua_dir}" "${_file}")
  list(APPEND _scfa_fa_lua_entries "${_entry}")
endforeach()

# Not `cmake -E tar --format=zip`: its entries leave their sizes to a data descriptor, which the
# engine's zip reader skips, as the shipped game's does (tools/fa-lua/pack_zip.cpp).
if(SCFA_PLATFORM_ANDROID)
  # An Android build can't run what it builds: the packer is built for the build machine, with its own
  # compiler, from the same source (tools/fa-lua/CMakeLists.txt). Not CMAKE_CROSSCOMPILING: every
  # toolchain file sets that, the Windows and macOS ones too, whose builds run the packer they build.
  include(ExternalProject)
  set(_scfa_pack_zip_host "${CMAKE_BINARY_DIR}/host/fa-lua")
  set(_scfa_pack_zip "${_scfa_pack_zip_host}/scfa_pack_zip${CMAKE_HOST_EXECUTABLE_SUFFIX}")
  ExternalProject_Add(scfa_pack_zip
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/tools/fa-lua"
    BINARY_DIR "${_scfa_pack_zip_host}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    # Nothing is installed. The prefix is named because from CMake 4.5 on it has to be (its policy CMP0225).
    CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${_scfa_pack_zip}")
  # Built again when its source or its project changes, as the build machine's own build would be.
  ExternalProject_Add_StepDependencies(scfa_pack_zip build
    "${PROJECT_SOURCE_DIR}/tools/fa-lua/pack_zip.cpp" "${PROJECT_SOURCE_DIR}/tools/fa-lua/CMakeLists.txt")
else()
  add_executable(scfa_pack_zip "${PROJECT_SOURCE_DIR}/tools/fa-lua/pack_zip.cpp")
  scfa_ours(scfa_pack_zip)
  set_target_properties(scfa_pack_zip PROPERTIES FOLDER "Tools")
  set(_scfa_pack_zip "$<TARGET_FILE:scfa_pack_zip>")
endif()

add_custom_command(
  OUTPUT "${SCFA_FA_LUA_ARCHIVE}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/fa-lua"
  COMMAND "${_scfa_pack_zip}" "${SCFA_FA_LUA_ARCHIVE}" "${_scfa_fa_lua_dir}" ${_scfa_fa_lua_entries}
  # The packer's file too: an ExternalProject is a target with no file of its own to depend on.
  DEPENDS scfa_pack_zip "${_scfa_pack_zip}" "${_scfa_fa_lua_dir}/manifest.txt" ${_scfa_fa_lua_files}
  COMMENT "Packing scfa-lua.nx2"
  VERBATIM)
add_custom_target(scfa_fa_lua_archive DEPENDS "${SCFA_FA_LUA_ARCHIVE}")
# Puts the archive in `directory` (the folder `target`'s executable is built into) on every build,
# also when only the Lua changed and the executable isn't linked again.
function(scfa_stage_fa_lua_archive target directory)
  set(_staged "${directory}/scfa-lua.nx2")
  add_custom_command(
    OUTPUT "${_staged}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SCFA_FA_LUA_ARCHIVE}" "${_staged}"
    DEPENDS "${SCFA_FA_LUA_ARCHIVE}"
    VERBATIM)
  add_custom_target(${target}_fa_lua DEPENDS "${_staged}")
  add_dependencies(${target} ${target}_fa_lua)
endfunction()
