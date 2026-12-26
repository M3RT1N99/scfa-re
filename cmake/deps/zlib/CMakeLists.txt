# dependencies/zlib is the madler/zlib submodule as it is (its row in cmake/settings/tools.cmake). Its functions for gzip
# files (gz*.c) are left out: nothing here calls them, and they alone need HAVE_UNISTD_H.

set(_zlib_src "${SCFA_DEPENDENCIES_DIR}/zlib")
if(NOT EXISTS "${_zlib_src}/deflate.c")
  message(FATAL_ERROR "zlib sources not found in ${_zlib_src} (git submodule update --init)")
endif()

add_library(scfa_zlib STATIC
  "${_zlib_src}/adler32.c" "${_zlib_src}/compress.c" "${_zlib_src}/crc32.c"
  "${_zlib_src}/deflate.c" "${_zlib_src}/infback.c" "${_zlib_src}/inffast.c"
  "${_zlib_src}/inflate.c" "${_zlib_src}/inftrees.c" "${_zlib_src}/trees.c"
  "${_zlib_src}/uncompr.c" "${_zlib_src}/zutil.c")
target_include_directories(scfa_zlib PUBLIC "${_zlib_src}")
target_compile_definitions(scfa_zlib PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
if(SCFA_PLATFORM_POSIX)
  # Added in our engine implementation (dedicated-server plan WPL.3): the Linux
  # build's spelling.
  target_compile_options(scfa_zlib PRIVATE -w)
else()
  target_compile_options(scfa_zlib PRIVATE /W0)
endif()
target_link_libraries(scfa_zlib PRIVATE scfa_codegen)
set_target_properties(scfa_zlib PROPERTIES FOLDER "dependencies")
