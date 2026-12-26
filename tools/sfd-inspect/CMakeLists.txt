include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
cmake_minimum_required(VERSION ${_scfa_release})
project(ScfaSfdDiagnostics LANGUAGES C CXX)
enable_testing()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  message(FATAL_ERROR "The player diagnostics require Windows DirectSound")
endif()
get_filename_component(SCFA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(SCFA_SFD_ASSET_DIR "" CACHE PATH "Optional installed game movies directory")
option(SCFA_SFD_ASAN "Instrument new backend and tests with AddressSanitizer" OFF)
set(SFD_ROOT "${SCFA_ROOT}/src/moho/movie/sfd")
# FFmpeg as the engine has it, built here as static libraries (needs clang-cl, see README.md).
add_subdirectory("${SCFA_ROOT}/cmake/deps/ffmpeg" ffmpeg)
# Its headers are system headers to the /W4 backend and tests.
set_target_properties(${SCFA_FFMPEG_TARGETS} ffmpeg PROPERTIES SYSTEM ON)
add_library(scfa-sfd STATIC
  "${SFD_ROOT}/SfdHeaderParser.cpp" "${SFD_ROOT}/SfdMetadata.cpp"
  "${SFD_ROOT}/FfmpegSfdDecoder.cpp" "${SFD_ROOT}/DirectSoundMovieSink.cpp"
  "${SFD_ROOT}/IndependentSfdBackend.cpp"
  "${SCFA_ROOT}/src/moho/audio/SofdecRuntime.cpp")
target_include_directories(scfa-sfd PUBLIC "${SCFA_ROOT}/src")
target_link_libraries(scfa-sfd PUBLIC FFmpeg::FFmpeg)
target_link_libraries(scfa-sfd PUBLIC dsound dxguid user32)
add_executable(sfd-inspect main.cpp)
target_link_libraries(sfd-inspect PRIVATE scfa-sfd psapi)
# The parser's synthetic tests are GoogleTest now: tests/movie/SfdHeaderParserTests.cpp in the engine build.
foreach(target scfa-sfd sfd-inspect)
  target_compile_options(${target} PRIVATE /W4 /permissive- /EHsc)
  if(SCFA_SFD_ASAN)
    # MSVC ASan is incompatible with /RTC1 and incremental linking.
    target_compile_options(${target} PRIVATE /fsanitize=address /Zi)
    target_link_options(${target} PRIVATE /INCREMENTAL:NO)
    # ASan keeps freed memory committed, so main.cpp's bound on the process's memory does not apply.
    target_compile_definitions(${target} PRIVATE SCFA_SFD_ASAN)
    string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
  endif()
endforeach()
if(SCFA_SFD_ASSET_DIR)
  add_test(NAME portrait-decode COMMAND sfd-inspect --decode "${SCFA_SFD_ASSET_DIR}/Abasi.sfd")
  add_test(NAME embedded-audio-decode COMMAND sfd-inspect --decode "${SCFA_SFD_ASSET_DIR}/e3_demo_cut.sfd")
  add_test(NAME portrait-playback COMMAND sfd-inspect --play "${SCFA_SFD_ASSET_DIR}/Abasi.sfd")
  add_test(NAME embedded-audio-playback COMMAND sfd-inspect --play-sound "${SCFA_SFD_ASSET_DIR}/e3_demo_cut.sfd")
  add_test(NAME embedded-audio-nosound COMMAND sfd-inspect --play "${SCFA_SFD_ASSET_DIR}/e3_demo_cut.sfd")
  # The main menu's movie: 1824x1024, the game's largest pictures. Half a second of them nears the player's queue limit.
  add_test(NAME large-playback COMMAND sfd-inspect --play "${SCFA_SFD_ASSET_DIR}/main_menu.sfd")
  add_test(NAME special-composition-rejected COMMAND sfd-inspect --reject "${SCFA_SFD_ASSET_DIR}/FMV_loading02.sfd")
  set_tests_properties(portrait-playback embedded-audio-playback embedded-audio-nosound large-playback
    PROPERTIES TIMEOUT 45)
endif()
