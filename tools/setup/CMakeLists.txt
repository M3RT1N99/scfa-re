# scfa-re-setup (issue #648): installs the engine from a GitHub release, and swaps the files for the game's updater.
# It links the code it shares with the game (scfa_update, scfa_online); scfa_setup_core is everything but main, for
# its tests (tests/setup). The nightly release builds it with the engine (Windows x64: scfa-re-setup.exe, which
# installs either Windows engine; Linux: scfa-re-setup-linux).

add_library(scfa_setup_core STATIC
  Checks.cpp
  GameFiles.cpp
  Install.cpp
  PlatformPosix.cpp
  PlatformWindows.cpp
  Release.cpp
  Run.cpp
  "${PROJECT_SOURCE_DIR}/src/scfa/core/diagnostics/BuildInfo.cpp")
scfa_ours(scfa_setup_core)
target_include_directories(scfa_setup_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(scfa_setup_core PUBLIC scfa_update PRIVATE scfa_zlib scfa_codegen)
# The release's version for --help and fa_path.lua's ClientVersion (scfa::diag::BuildVersion). Included here too: the
# generated header's folder is a variable of the scope that includes it (src/ on Windows).
include("${PROJECT_SOURCE_DIR}/cmake/ScfaBuildInfo.cmake")
scfa_build_info(scfa_setup_core ${SCFA_TARGET_ARCH})
include("${PROJECT_SOURCE_DIR}/cmake/ScfaTools.cmake")
scfa_tool_of(_oldest_glibc LINUX oldest-glibc RELEASE)
if(NOT _oldest_glibc MATCHES "^([0-9]+)[.]([0-9]+)$")
  message(FATAL_ERROR "cmake/settings/tools.cmake, LINUX oldest-glibc: `${_oldest_glibc}` is not <major>.<minor>")
endif()
target_compile_definitions(scfa_setup_core PRIVATE
  SCFA_OLDEST_GLIBC_MAJOR=${CMAKE_MATCH_1} SCFA_OLDEST_GLIBC_MINOR=${CMAKE_MATCH_2})
if(SCFA_PLATFORM_WINDOWS)
  # The registry, known folders and IShellLinkW for the shortcuts.
  target_link_libraries(scfa_setup_core PUBLIC advapi32 shell32 ole32 uuid)
endif()
set_target_properties(scfa_setup_core PROPERTIES FOLDER "tools")

add_executable(scfa_re_setup SetupMain.cpp)
scfa_ours(scfa_re_setup)
target_link_libraries(scfa_re_setup PRIVATE scfa_setup_core scfa_codegen)
set_target_properties(scfa_re_setup PROPERTIES OUTPUT_NAME "scfa-re-setup" FOLDER "tools")
if(SCFA_PLATFORM_LINUX)
  # The installer runs on glibc 2.34 as the client does: the same hypot and hypotf.
  target_sources(scfa_re_setup PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/posix/GlibcHypot.cpp")
  target_include_directories(scfa_re_setup PRIVATE "${PROJECT_SOURCE_DIR}/src")
endif()
if(SCFA_PLATFORM_WINDOWS)
  # The game's icon.
  target_sources(scfa_re_setup PRIVATE "${PROJECT_SOURCE_DIR}/src/moho/app/MohoResources.rc")
endif()
