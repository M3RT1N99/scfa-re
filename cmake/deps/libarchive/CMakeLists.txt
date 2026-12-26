# libarchive (BSD-2-Clause, COPYING in the tree): reads the archive a player chose for the Android app's import
# of Forged Alliance's files (src/update/FaArchiveAndroid.cpp): zip (Zip64 too), rar (RAR 4 and 5), 7z and tar, the
# last also gzip- or xz-compressed. dependencies/libarchive is the release archive,
# its row in cmake/settings/tools.cmake. Only what reading those takes, with scfa_archive_config.h in place of the configure
# step. zlib is the device's own (the NDK's libz), kept current for archives from anywhere, not the engine's scfa_zlib
# (zlib); liblzma is scfa_lzma (cmake/deps/xz).

set(SCFA_LIBARCHIVE_DIR "${SCFA_DEPENDENCIES_DIR}/libarchive" CACHE PATH "Where the libarchive release is unpacked")
set(_la "${SCFA_LIBARCHIVE_DIR}/libarchive")
if(NOT EXISTS "${_la}/archive.h")
  message(FATAL_ERROR "Dependencies: libarchive not found in ${SCFA_LIBARCHIVE_DIR} (cmake -P cmake/ScfaDependencies.cmake)")
endif()

set(_la_sources
    archive_acl.c
    archive_blake2s_ref.c
    archive_blake2sp_ref.c
    archive_check_magic.c
    archive_crc32.c
    archive_cryptor.c
    archive_digest.c
    archive_entry.c
    archive_entry_sparse.c
    archive_entry_xattr.c
    archive_hmac.c
    archive_options.c
    archive_ppmd7.c
    archive_ppmd8.c
    archive_random.c
    archive_rb.c
    archive_read.c
    archive_read_add_passphrase.c
    archive_read_open_fd.c
    archive_read_set_options.c
    archive_read_support_filter_gzip.c
    archive_read_support_filter_none.c
    archive_read_support_filter_xz.c
    archive_read_support_format_7zip.c
    archive_read_support_format_rar.c
    archive_read_support_format_rar5.c
    archive_read_support_format_tar.c
    archive_read_support_format_zip.c
    archive_string.c
    archive_string_sprintf.c
    archive_time.c
    archive_util.c
    archive_virtual.c)
list(TRANSFORM _la_sources PREPEND "${_la}/")

find_package(ZLIB REQUIRED)
add_library(scfa_archive STATIC ${_la_sources})
target_include_directories(scfa_archive SYSTEM PUBLIC "${_la}")
# Built for Android, archive.h includes android_lf.h, libarchive's large-file names for bionic.
target_include_directories(scfa_archive PRIVATE "${SCFA_LIBARCHIVE_DIR}/contrib/android/include")
# A static library: archive.h declares its functions without dllimport.
target_compile_definitions(scfa_archive PUBLIC LIBARCHIVE_STATIC)
target_compile_definitions(scfa_archive PRIVATE
    "PLATFORM_CONFIG_H=\"${CMAKE_CURRENT_SOURCE_DIR}/scfa_archive_config.h\"")
target_compile_options(scfa_archive PRIVATE -w)
target_link_libraries(scfa_archive PRIVATE ZLIB::ZLIB scfa_lzma scfa_codegen)
set_target_properties(scfa_archive PROPERTIES FOLDER "dependencies")
