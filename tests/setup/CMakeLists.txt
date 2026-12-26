# scfa-re-setup and what it shares with the game (tools/setup, src/update; issue #648): its install, update and
# uninstall with their undo, the signed release.json, the FAF sign-in it hands to the game and FAF's game files, against
# a stand-in server on 127.0.0.1, and the release key. Ported from the Go installer's tests. Also the Android app's
# import of Forged Alliance's files from an archive (src/update/FaArchive.cpp, compiled in here: only the Android build
# has it in a library). Added from tests/CMakeLists.txt (Windows) and cmake/ScfaPosix.cmake (Linux and macOS).

add_executable(scfa_setup_tests EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/FaArchiveTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/HttpRedirectTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/SetupGameFilesTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/SetupInstallTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/UpdateLibraryTests.cpp"
  "${PROJECT_SOURCE_DIR}/src/update/FaArchive.cpp")
target_link_libraries(scfa_setup_tests PRIVATE scfa_setup_core scfa_mbedtls scfa_zlib gtest_main)
# The release key's PEM file is read from the source tree.
set_property(SOURCE "${CMAKE_CURRENT_LIST_DIR}/UpdateLibraryTests.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
  "SCFA_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
if(SCFA_PLATFORM_WINDOWS)
  target_compile_options(scfa_setup_tests PRIVATE /EHsc)
  target_compile_definitions(scfa_setup_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(scfa_setup_tests PROPERTIES FOLDER "Tests/Setup")
add_test(NAME setup COMMAND scfa_setup_tests)
set_tests_properties(setup PROPERTIES LABELS "Setup")
