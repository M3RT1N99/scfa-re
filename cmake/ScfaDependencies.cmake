# ScfaDependencies.cmake - puts dependencies/ into the state the build needs.
#
# Runs at configure time (the top-level CMakeLists.txt includes it) and on its own:
#   cmake -P cmake/ScfaDependencies.cmake
#
#   * Git submodules, the rows with SUBMODULE: initialised when
#     missing and moved when their pin changes, always with core.autocrlf=false.
#     A new one is cloned from the cache that checkouts share (cmake/ScfaDownloads.cmake)
#     and has only its pinned commit; `git fetch --unshallow` in it gets the others.
#     Git for Windows turns autocrlf on system-wide, and converted line endings
#     break the CR-exact patches.
#   * Downloads, each checked against the digest of its row in cmake/settings/tools.cmake, kept once
#     for each user (cmake/ScfaDownloads.cmake), linked from dependencies/.downloads and extracted into
#     dependencies/<name>.
#   * Patches (dependencies/patches): applied in order onto a fresh baseline. A
#     stamp file in each tree records the patches (and their hashes) it carries,
#     so a re-run does nothing and a changed patch re-creates the tree from its
#     baseline. A tree without a stamp (one made before this script) is adopted
#     as it is when its last patch is already applied (line endings aside),
#     patched when it is the baseline, and re-created from the baseline otherwise.
#
#   * The DirectX SDK (June 2010): an installed one, else its headers and libraries
#     extracted from Microsoft's installer (see scfa_dependency_dxsdk).
#
# What is missing is fetched, extracted and patched at the same time, by a process for each dependency.
#
# SCFA_DEPENDENCIES_ONLY, a list of names (dxsdk for the DirectX SDK), limits a run to those;
# the Linux build (cmake/ScfaPosix.cmake) names its own list. For example:
#   cmake -DSCFA_DEPENDENCIES_ONLY="zlib;monocypher" -P cmake/ScfaDependencies.cmake
# A run without it takes what Windows needs, and with SCFA_DEPENDENCIES_OF_ALL=ON also what only Linux, macOS and Android
# do. SCFA_DEPENDENCIES_BUT, such a list too, leaves those out.
#
# FFmpeg, whose sources nobody changes, is not in dependencies/ but once for all checkouts (cmake/ScfaSources.cmake).

if(CMAKE_SCRIPT_MODE_FILE)
  include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/ScfaLegacyNames.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaDownloads.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGitVariables.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaLibraryFolder.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaSources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")

get_filename_component(_scfa_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT SCFA_DEPENDENCIES_DIR)
  set(SCFA_DEPENDENCIES_DIR "${_scfa_root}/dependencies")
endif()
set(_scfa_patches "${SCFA_DEPENDENCIES_DIR}/patches")
if(NOT IS_DIRECTORY "${_scfa_patches}")
  message(FATAL_ERROR "Dependencies: SCFA_DEPENDENCIES_DIR is ${SCFA_DEPENDENCIES_DIR}, which has no folder patches. \
It has to be the folder dependencies of a checkout, this one's or another's: its patches and submodules are there. To \
share downloads between checkouts, name a folder with SCFA_CACHE_DIR instead.")
endif()
set(_scfa_downloads "${SCFA_DEPENDENCIES_DIR}/.downloads")
set(_scfa_lock "${_scfa_downloads}/lock")
set(_scfa_dependencies_script "${CMAKE_CURRENT_LIST_FILE}")
find_program(SCFA_GIT git REQUIRED)

# In a run that only looks (_scfa_only_look, see the end), notes that <name> is missing or out of date and leaves the
# calling function before it changes anything.
macro(_scfa_note_missing name)
  if(_scfa_only_look)
    set_property(GLOBAL APPEND PROPERTY SCFA_DEPENDENCIES_MISSING "${name}")
    return()
  endif()
endmacro()

function(_scfa_git dir out_rc)
  get_filename_component(_parent "${dir}" DIRECTORY)
  # GIT_CEILING_DIRECTORIES keeps git from treating a downloaded tree as part
  # of this repository, so patch paths resolve against the tree itself.
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${_parent}"
            "${SCFA_GIT}" -c core.autocrlf=false ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  set(${out_rc} "${_rc}" PARENT_SCOPE)
  set(_scfa_git_output "${_out}${_err}" PARENT_SCOPE)
endfunction()

# Sets <out> to the whole <path> that git named when it ran in <dir>: --path-format=absolute would need Git 2.31.
function(_scfa_git_path out dir path)
  string(STRIP "${path}" path)
  if(NOT path STREQUAL "")
    get_filename_component(path "${path}" ABSOLUTE BASE_DIR "${dir}")
  endif()
  set(${out} "${path}" PARENT_SCOPE)
endfunction()

function(_scfa_apply_patch dir patch out_rc)
  _scfa_git("${dir}" _rc apply ${ARGN} --unsafe-paths --whitespace=nowarn "${_scfa_patches}/${patch}")
  set(${out_rc} "${_rc}" PARENT_SCOPE)
  set(_scfa_git_output "${_scfa_git_output}" PARENT_SCOPE)
endfunction()

# The stamp's hashes alone, one per line: a stamp written under the patches' old names still describes the same tree.
function(_scfa_patch_stamp_hashes out text)
  string(REGEX REPLACE "[^\n ]+ ([0-9a-fA-F]+)\n" "\\1\n" _hashes "${text}")
  set(${out} "${_hashes}" PARENT_SCOPE)
endfunction()

# The stamp: one "<patch> <sha256>" line per patch, in order.
function(_scfa_patch_stamp_text out)
  set(_text "")
  foreach(_patch IN LISTS ARGN)
    file(SHA256 "${_scfa_patches}/${_patch}" _hash)
    string(APPEND _text "${_patch} ${_hash}\n")
  endforeach()
  set(${out} "${_text}" PARENT_SCOPE)
endfunction()

# Deletes the tree of a download, under another name: ended halfway, a configure would leave a tree without the record of
# its archive, and that one is taken for somebody's own and kept as it is.
function(_scfa_delete_tree dir)
  string(MD5 _old "${dir}")
  set(_old "${_scfa_downloads}/old-${_old}")
  file(REMOVE_RECURSE "${_old}")
  file(MAKE_DIRECTORY "${_scfa_downloads}")
  if(EXISTS "${dir}")
    file(RENAME "${dir}" "${_old}" RESULT _failed)
    if(_failed)
      message(FATAL_ERROR "Dependencies: ${dir} has to be replaced, and another program uses it: ${_failed}")
    endif()
  endif()
  file(REMOVE_RECURSE "${_old}")
endfunction()

# Re-creates a tree from its baseline: a fresh extraction for a download, a
# hard reset and clean for a submodule. What a submodule holds besides its
# patch stamp (edits and new files, its patches' changes among them) goes into
# its own stash first, so a reset never deletes anyone's work (issue #644);
# configure stops if it can't be kept.
function(_scfa_rebaseline name kind)
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  if(kind STREQUAL "submodule")
    _scfa_git("${_dir}" _rc status --porcelain --untracked-files=all)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "Dependencies: could not read the state of dependencies/${name}, so it is left as it is:\n"
                          "${_scfa_git_output}")
    endif()
    string(REGEX REPLACE "\\?\\? \\.(scfa|faf)-patches\n?" "" _changes "${_scfa_git_output}")
    string(STRIP "${_changes}" _changes)
    if(NOT _changes STREQUAL "")
      _scfa_git("${_dir}" _rc stash push --include-untracked -q
                -m "scfa-re configure: dependencies/${name} as it was before configure reset it")
      if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "Dependencies: dependencies/${name} has changes a reset would delete, and they could not "
                            "be kept in its stash:\n${_scfa_git_output}\nCommit or stash them, then configure again.")
      endif()
      message(NOTICE "NOTE: dependencies/${name} held changes of its own or of its patches; they are in its "
                     "stash before the reset (git -C dependencies/${name} stash show -p --include-untracked)")
    endif()
    # Without an index the reset writes every file, also one that a global autocrlf converted when someone checked the
    # submodule out by hand: git takes that one for unchanged.
    _scfa_git("${_dir}" _rc rm -r -q --cached .)
    _scfa_git("${_dir}" _rc reset --hard -q)
    _scfa_git("${_dir}" _rc2 clean -fdxq)
    if(_rc OR _rc2)
      message(FATAL_ERROR "Dependencies: could not reset dependencies/${name}: ${_scfa_git_output}")
    endif()
  else()
    _scfa_delete_tree("${_dir}")
    _scfa_download_tree(${name})
  endif()
endfunction()

# Applies the patches of one tree, those of its row in cmake/settings/tools.cmake. See the header.
function(scfa_dependency_patches name kind)
  if((SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY) OR name IN_LIST SCFA_DEPENDENCIES_BUT)
    return()
  endif()
  scfa_library_of(_library ${name})
  set(_patches ${_library_PATCHES})
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  set(_stamp "${_dir}/.scfa-patches")
  # The stamp's name before 2026-12-08. It is read, not removed: an older checkout sharing this folder keeps using it.
  set(_old_stamp "${_dir}/.faf-patches")
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    # A changed patch re-runs configure on the next build, which re-applies it.
    foreach(_patch IN LISTS _patches)
      set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_scfa_patches}/${_patch}")
    endforeach()
  endif()
  _scfa_patch_stamp_text(_want ${_patches})
  _scfa_patch_stamp_hashes(_want_hashes "${_want}")
  if(NOT EXISTS "${_stamp}" AND EXISTS "${_old_stamp}")
    file(READ "${_old_stamp}" _old)
    _scfa_patch_stamp_hashes(_old_hashes "${_old}")
    if(_old_hashes STREQUAL _want_hashes)
      file(WRITE "${_stamp}" "${_want}")
      return()
    endif()
    file(COPY_FILE "${_old_stamp}" "${_stamp}")
  endif()
  if(EXISTS "${_stamp}")
    file(READ "${_stamp}" _have)
    _scfa_patch_stamp_hashes(_have_hashes "${_have}")
    if(_have_hashes STREQUAL _want_hashes)
      return()
    endif()
    _scfa_note_missing(${name})
    message(STATUS "Dependencies: patches for dependencies/${name} changed, re-creating it from its baseline")
    _scfa_rebaseline(${name} ${kind})
  else()
    _scfa_note_missing(${name})
    # Already patched, whatever its line endings (an older copy may have been
    # converted to CRLF): the patches are not applied a second time.
    list(GET _patches -1 _last)
    _scfa_apply_patch("${_dir}" "${_last}" _rc --reverse --check --ignore-whitespace)
    if(_rc EQUAL 0)
      message(STATUS "Dependencies: dependencies/${name} already carries its patches")
      file(WRITE "${_stamp}" "${_want}")
      return()
    endif()
    # Neither patched nor the baseline (an older copy, other line endings, local
    # edits): start over from the baseline.
    list(GET _patches 0 _first)
    _scfa_apply_patch("${_dir}" "${_first}" _rc --check)
    if(NOT _rc EQUAL 0)
      message(STATUS "Dependencies: dependencies/${name} is not its baseline, re-creating it")
      _scfa_rebaseline(${name} ${kind})
    endif()
  endif()
  foreach(_patch IN LISTS _patches)
    _scfa_apply_patch("${_dir}" "${_patch}" _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "Dependencies: ${_patch} does not apply to dependencies/${name}:\n${_scfa_git_output}\n"
                          "Delete dependencies/${name} (or reset the submodule) and configure again.")
    endif()
    message(STATUS "Dependencies: applied ${_patch}")
  endforeach()
  file(WRITE "${_stamp}" "${_want}")
endfunction()

# --- Submodules -----------------------------------------------------------------------
function(scfa_dependency_submodule name)
  if((SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY) OR name IN_LIST SCFA_DEPENDENCIES_BUT)
    return()
  endif()
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  _scfa_git("${_scfa_root}" _rc ls-files -s -- "dependencies/${name}")
  string(REGEX MATCH "^160000 ([0-9a-f]+)" _m "${_scfa_git_output}")
  set(_want "${CMAKE_MATCH_1}")
  set(_from_cache "")
  set(_whole "")
  if(_want)
    scfa_cache_use("${name}" "downloads/${_want}.git")
  endif()
  if(EXISTS "${_dir}/.git")
    if(NOT _want)
      return()
    endif()
    # Together, because each configure asks this, and starting git is slow on Windows.
    _scfa_git("${_dir}" _rc rev-parse HEAD --git-path index)
    string(REGEX MATCH "^([^\n]*)\n([^\n]*)" _m "${_scfa_git_output}")
    set(_have "${CMAKE_MATCH_1}")
    _scfa_git_path(_index "${_dir}" "${CMAKE_MATCH_2}")
    if(_have STREQUAL _want)
      if(NOT _rc EQUAL 0 OR EXISTS "${_index}" OR IS_DIRECTORY "${_dir}/.git"
          OR NOT _dir STREQUAL "${_scfa_root}/dependencies/${name}")
        return()
      endif()
      # git writes the index last, so an earlier configure was stopped while git wrote the files. Without the file .git,
      # which names the repository, git writes them all again. They have no patches then, so no stamp may say so.
      file(REMOVE "${_dir}/.git" "${_dir}/.scfa-patches")
    endif()
  endif()
  if(EXISTS "${_dir}/.git")
    # Follow a pin change (a pull that moved the gitlink): back to the baseline,
    # check out the new commit, and let scfa_dependency_patches re-apply.
    _scfa_note_missing(${name})
    message(STATUS "Dependencies: moving dependencies/${name} to ${_want}")
    _scfa_rebaseline(${name} submodule)
  else()
    _scfa_note_missing(${name})
    message(STATUS "Dependencies: fetching submodule dependencies/${name}")
    # The cache stands in for the server in this one command, so the clone's origin is still the server.
    _scfa_git("${_scfa_root}" _rc config --get "submodule.dependencies/${name}.url")
    if(NOT _rc EQUAL 0)
      _scfa_git("${_scfa_root}" _rc config --file .gitmodules --get "submodule.dependencies/${name}.url")
    endif()
    string(STRIP "${_scfa_git_output}" _url)
    if(_rc EQUAL 0 AND _want)
      scfa_download_commit(_shared "${_url}" "${_want}")
      if(_shared)
        # Not with -c, where the name of a setting ends at its first `=`, and the folder's name may have one.
        set(_n "$ENV{GIT_CONFIG_COUNT}")
        if(NOT _n)
          set(_n 0)
        endif()
        math(EXPR _next "${_n} + 1")
        math(EXPR _count "${_n} + 2")
        set(_from_cache "${CMAKE_COMMAND}" -E env GIT_CONFIG_COUNT=${_count}
          GIT_CONFIG_KEY_${_n}=protocol.file.allow GIT_CONFIG_VALUE_${_n}=always
          "GIT_CONFIG_KEY_${_next}=url.file://${_shared}.insteadOf" "GIT_CONFIG_VALUE_${_next}=${_url}")
        # It has one commit anyway, and Git 2.34 (Ubuntu 22.04) cannot make a shallow clone of a shallow repository.
        set(_whole --no-recommend-shallow)
      endif()
    endif()
  endif()
  set(_update "${SCFA_GIT}" ${SCFA_GIT_SILENCE} -c core.autocrlf=false submodule update --init)
  if(_from_cache)
    _scfa_git("${_scfa_root}" _rc rev-parse --git-path "modules/dependencies/${name}")
    _scfa_git_path(_repository "${_scfa_root}" "${_scfa_git_output}")
    # What git may have made when it fails. In this checkout, also when SCFA_DEPENDENCIES_DIR is another's.
    set(_new "")
    foreach(_path "${_repository}" "${_scfa_root}/dependencies/${name}/.git")
      if(NOT EXISTS "${_path}")
        list(APPEND _new "${_path}")
      endif()
    endforeach()
    execute_process(COMMAND ${_from_cache} ${_update} ${_whole} -- "dependencies/${name}"
      WORKING_DIRECTORY "${_scfa_root}" RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
    scfa_end_download_commit("${_want}")
    if(_rc EQUAL 0)
      set(_update "")
    else()
      # Nothing else in the folder goes, because it may be somebody's. git writes the files there only when it has the
      # whole repository, with every object checked. That one stays then, and without the file .git, which names it, git
      # checks it out once more, over half-written files too. A repository from before stays anyway.
      execute_process(COMMAND "${SCFA_GIT}" --git-dir "${_repository}" rev-parse --quiet --verify "HEAD^{commit}"
        RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
      if(_rc EQUAL 0)
        list(REMOVE_ITEM _new "${_repository}")
      endif()
      file(REMOVE_RECURSE ${_new})
      scfa_check_commit(_state "${_want}")
      message(NOTICE "Dependencies: getting ${name} from the shared cache failed: its ${_state}. Next: ${_url}")
    endif()
  endif()
  if(_update)
    execute_process(COMMAND ${_update} -- "dependencies/${name}"
      WORKING_DIRECTORY "${_scfa_root}" RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_VARIABLE _err)
  endif()
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "Dependencies: git submodule update failed for dependencies/${name}:\n${_err}")
  endif()
  # Keep the setting for later checkouts.
  _scfa_git("${_dir}" _rc config core.autocrlf false)
endfunction()

# --- Downloads ------------------------------------------------------------------------
# What each one is, its address and its digest: its row in cmake/settings/tools.cmake.

# Sets <out> to one SHA-256 for the names and the contents of all files in <folder>.
function(_scfa_folder_sha256 out folder)
  scfa_glob_pattern(_pattern "${folder}")
  file(GLOB_RECURSE _files LIST_DIRECTORIES FALSE RELATIVE "${folder}" "${_pattern}/*")
  list(SORT _files)
  set(_all "")
  foreach(_file IN LISTS _files)
    file(SHA256 "${folder}/${_file}" _sha256)
    string(APPEND _all "${_sha256}  ${_file}\n")
  endforeach()
  string(SHA256 _all "${_all}")
  set(${out} "${_all}" PARENT_SCOPE)
endfunction()

# Unpacks the archive <file> with this SHA-256 into <scratch>, a folder for nothing else. <only> is what to take of it,
# "" for everything; the URLs follow. With <contents>, the SHA-256 of all that comes out (_scfa_folder_sha256), that alone
# decides whether it worked, and not what the unpacker says.
function(_scfa_unpack scratch file sha256 only contents)
  if(only)
    list(PREPEND only PATTERNS)
  endif()
  # The archive may be one file for all checkouts, and an older commit in one of them writes into it at any time. So
  # what is checked and unpacked is a copy that nobody else has. One that is wrong already gets the archive fetched
  # again.
  set(_own "${scratch}.archive")
  foreach(_try first second)
    scfa_download(_archive "${file}" "${sha256}" ${ARGN})
    if(NOT _archive)
      message(FATAL_ERROR "Dependencies: download failed:${_archive_failure}")
    endif()
    file(COPY_FILE "${_archive}" "${_own}")
    scfa_has_sha256(_right "${_own}" "${sha256}")
    if(_right)
      break()
    endif()
  endforeach()
  if(NOT _right)
    message(FATAL_ERROR "Dependencies: something keeps changing ${_archive}. Configure again when it is done.")
  endif()
  file(REMOVE_RECURSE "${scratch}")
  # The files are as new as this moment, not as old as in the archive: Ninja compares times, and in a folder that is kept
  # the objects of the version before would look newer than the sources of this one.
  # https://github.com/Draiget/scfa-re/issues/645
  if(contents)
    # In a process of its own, as the first complaint of the unpacker ends the script that asked for it.
    file(MAKE_DIRECTORY "${scratch}")
    list(REMOVE_AT only 0)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xf "${_own}" --touch -- ${only} WORKING_DIRECTORY "${scratch}"
      OUTPUT_VARIABLE _said ERROR_VARIABLE _said)
    _scfa_folder_sha256(_out "${scratch}")
    if(NOT _out STREQUAL contents)
      message(FATAL_ERROR "Dependencies: CMake ${CMAKE_VERSION} does not unpack ${file} rightly. ${_said}")
    endif()
  else()
    file(ARCHIVE_EXTRACT INPUT "${_own}" DESTINATION "${scratch}" TOUCH ${only})
  endif()
  file(REMOVE "${_own}")
endfunction()

function(_scfa_download_tree name)
  scfa_library_of(_library ${name})
  string(REPLACE "/" "-" _scratch_name "${name}")
  set(_scratch "${_scfa_downloads}/extract-${_scratch_name}")
  _scfa_unpack("${_scratch}" "${_library_FILE}" "${_library_SHA256}" "" "" ${_library_URLS})
  get_filename_component(_parent "${SCFA_DEPENDENCIES_DIR}/${name}" DIRECTORY)
  file(MAKE_DIRECTORY "${_parent}")
  set(_tree "${_scratch}")
  if(_library_FOLDER)
    string(APPEND _tree "/${_library_FOLDER}")
  endif()
  # Before the tree gets its name: a configure that is killed in between would leave one that no new pin replaces.
  file(WRITE "${_tree}/.scfa-download" "${_library_SHA256}\n")
  file(RENAME "${_tree}" "${SCFA_DEPENDENCIES_DIR}/${name}")
  file(REMOVE_RECURSE "${_scratch}")
endfunction()

function(scfa_dependency_download name)
  if((SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY) OR name IN_LIST SCFA_DEPENDENCIES_BUT)
    return()
  endif()
  scfa_library_of(_library ${name})
  scfa_use_download(${name} "${_library_FILE}" "${_library_SHA256}")
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  if(EXISTS "${_dir}")
    # A tree this script extracted records its archive's checksum (in .faf-download before 2026-12-08). When the pin
    # has moved to another version since, the tree is extracted again (and its patches applied again). So is a tree
    # without the record, of which nobody knows the version, unless it is somebody's own checkout.
    set(_record "${_dir}/.scfa-download")
    if(NOT EXISTS "${_record}")
      set(_record "${_dir}/.faf-download")
    endif()
    set(_have "")
    if(EXISTS "${_record}")
      file(STRINGS "${_record}" _have LIMIT_COUNT 1)
    elseif(EXISTS "${_dir}/.git")
      message(STATUS "Dependencies: ${_dir} is a checkout of its own and stays as it is")
      return()
    endif()
    if(_have STREQUAL _library_SHA256)
      return()
    endif()
    _scfa_note_missing(${name})
    message(STATUS "Dependencies: ${name} is not of the archive that is pinned now; extracting it again")
    _scfa_delete_tree("${_dir}")
  endif()
  _scfa_note_missing(${name})
  _scfa_download_tree(${name})
endfunction()

# Sets <out> to whether dependencies/<name> is only what an earlier commit had there as a submodule: git leaves its files
# when a checkout goes on to a commit without it, and shows them as new ones then. Its repository stays in .git/modules,
# from which git brings the files back for an earlier commit. With a change in it, it is not: that may be somebody's work.
function(_scfa_former_submodule out name)
  set(${out} OFF PARENT_SCOPE)
  set(dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  if(NOT EXISTS "${dir}/.git" OR IS_DIRECTORY "${dir}/.git")
    return()
  endif()
  file(STRINGS "${dir}/.git" text LIMIT_COUNT 1)
  if(NOT text MATCHES "^gitdir: .*/modules/dependencies/${name}$")
    return()
  endif()
  # Empty when the checkout around it has no submodule there now. Not with _scfa_git, which hides that checkout from git.
  execute_process(COMMAND "${SCFA_GIT}" -C "${dir}" rev-parse --show-superproject-working-tree
    RESULT_VARIABLE failed OUTPUT_VARIABLE around ERROR_QUIET)
  if(failed OR NOT around STREQUAL "")
    return()
  endif()
  _scfa_git("${dir}" failed status --porcelain)
  if(NOT failed AND _scfa_git_output STREQUAL "")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Brings the sources of the library <name>, which no patch changes, to where scfa_source_folder says.
function(scfa_dependency_source name)
  if((SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY) OR name IN_LIST SCFA_DEPENDENCIES_BUT)
    return()
  endif()
  _scfa_former_submodule(_former ${name})
  if(_former)
    _scfa_note_missing(${name})
    message(STATUS "Dependencies: dependencies/${name} of an earlier commit goes")
    _scfa_delete_tree("${SCFA_DEPENDENCIES_DIR}/${name}")
  endif()
  scfa_library_of(_library ${name})
  scfa_source_folder(_folder ${name} _entry)
  if(_entry)
    scfa_cache_use("source-${name}" "${_entry}")
  endif()
  if(EXISTS "${_folder}/.scfa-download")
    return()
  endif()
  _scfa_note_missing(${name})
  scfa_use_download(${name} "${_library_FILE}" "${_library_SHA256}")
  get_filename_component(_place "${_folder}" DIRECTORY)
  if(_entry)
    scfa_cache_lock("${_entry}")
  endif()
  if(NOT EXISTS "${_folder}/.scfa-download") # another checkout can have made it meanwhile
    set(_made "")
    if(_entry)
      scfa_cache_begin(_made "${_entry}")
    endif()
    if(NOT _made)
      string(REGEX REPLACE "/([^/]+)$" "/.\\1" _made "${_place}")
      file(REMOVE_RECURSE "${_made}" "${_place}")
    endif()
    file(MAKE_DIRECTORY "${_made}")
    _scfa_unpack("${_made}/unpacked" "${_library_FILE}" "${_library_SHA256}" "" "" ${_library_URLS})
    file(RENAME "${_made}/unpacked/${_library_FOLDER}" "${_made}/${name}")
    file(REMOVE_RECURSE "${_made}/unpacked")
    file(WRITE "${_made}/${name}/.scfa-download" "${_library_SHA256}\n") # builds look at it (cmake/ScfaBuildOnce.cmake)
    if(_entry)
      scfa_cache_finish(_failed "${_entry}")
      if(_failed)
        message(FATAL_ERROR "Dependencies: the shared cache does not take ${name}: ${_failed}")
      endif()
    else()
      file(RENAME "${_made}" "${_place}")
    endif()
  endif()
  if(_entry)
    scfa_cache_unlock("${_entry}")
  endif()
endfunction()

# --- DirectX SDK (June 2010) -----------------------------------------------------------
# An installed SDK is used as it is. Only when none is found, or the one found is not
# June 2010 (D3DX_SDK_VERSION 43), are its Include and Lib folders extracted from
# Microsoft's installer into dependencies/dxsdk; nothing is installed. Its licence
# does not allow redistributing them, so they come from Microsoft, not from here.
# Of its Include and Lib folders. The unpacker of CMake 4.5 (libarchive 3.8.9) gives them out and then refuses a part of
# the archive that nobody asked for ("LZX decompression failed"), so what it gave out is what is looked at.
scfa_tool_of(_scfa_dxsdk_contents LIBRARY dxsdk SHA256 contents)

function(_scfa_dxsdk_is_june2010 dir out)
  set(${out} FALSE PARENT_SCOPE)
  if(EXISTS "${dir}/Include/d3dx9core.h" AND EXISTS "${dir}/Lib/x86/d3dx9.lib" AND EXISTS "${dir}/Lib/x64/d3dx9.lib")
    file(STRINGS "${dir}/Include/d3dx9core.h" _version REGEX "^#define D3DX_SDK_VERSION 43")
    if(_version)
      set(${out} TRUE PARENT_SCOPE)
    endif()
  endif()
endfunction()

function(scfa_dependency_dxsdk)
  if((SCFA_DEPENDENCIES_ONLY AND NOT "dxsdk" IN_LIST SCFA_DEPENDENCIES_ONLY) OR "dxsdk" IN_LIST SCFA_DEPENDENCIES_BUT)
    return()
  endif()
  set(_candidates "")
  if(NOT SCFA_DXSDK_FORCE_DOWNLOAD)  # SCFA_DXSDK_FORCE_DOWNLOAD=ON tests the fallback
    if(SCFA_DXSDK_DIR)
      list(APPEND _candidates "${SCFA_DXSDK_DIR}")
    endif()
    if(DEFINED ENV{DXSDK_DIR})
      file(TO_CMAKE_PATH "$ENV{DXSDK_DIR}" _env)
      list(APPEND _candidates "${_env}")
    endif()
    list(APPEND _candidates "C:/Program Files (x86)/Microsoft DirectX SDK (June 2010)")
  endif()
  list(APPEND _candidates "${SCFA_DEPENDENCIES_DIR}/dxsdk")
  foreach(_dir IN LISTS _candidates)
    string(REGEX REPLACE "/$" "" _dir "${_dir}")
    _scfa_dxsdk_is_june2010("${_dir}" _ok)
    if(_ok)
      set(_found "${_dir}")
      break()
    endif()
  endforeach()
  if(NOT _found)
    _scfa_note_missing(dxsdk)
    scfa_library_of(_library dxsdk)
    message(STATUS "Dependencies: no DirectX SDK (June 2010) found, extracting its headers and libraries from "
                   "${_library_URLS}")
    scfa_use_download(dxsdk "${_library_FILE}" "${_library_SHA256}")
    set(_scratch "${_scfa_downloads}/extract-dxsdk")
    _scfa_unpack("${_scratch}" "${_library_FILE}" "${_library_SHA256}" "DXSDK/Include/*;DXSDK/Lib/*"
      "${_scfa_dxsdk_contents}" ${_library_URLS})
    _scfa_delete_tree("${SCFA_DEPENDENCIES_DIR}/dxsdk")
    file(RENAME "${_scratch}/DXSDK" "${SCFA_DEPENDENCIES_DIR}/dxsdk")
    file(REMOVE_RECURSE "${_scratch}")
    set(_found "${SCFA_DEPENDENCIES_DIR}/dxsdk")
    _scfa_dxsdk_is_june2010("${_found}" _ok)
    if(NOT _ok)
      message(FATAL_ERROR "Dependencies: the extracted DirectX SDK is incomplete: ${_found}")
    endif()
  endif()
  if(NOT _found STREQUAL "${SCFA_DXSDK_DIR}")
    message(STATUS "Dependencies: DirectX SDK (June 2010): ${_found}")
  endif()
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    set(SCFA_DXSDK_DIR "${_found}" CACHE PATH "DirectX SDK (June 2010): D3DX9, XACT3, X3DAudio" FORCE)
  endif()
endfunction()

# --- The dependencies -------------------------------------------------------------------

function(_scfa_dependencies)
  scfa_library_folder(_folder freetype freetype SCFA_FREETYPE_DIR)
  scfa_library_folder(_folder msdfgen msdfgen SCFA_MSDFGEN_DIR)
  scfa_library_folder(_folder zstd zstd SCFA_ZSTD_DIR)
  scfa_library_folder(_folder googletest googletest SCFA_GTEST_DIR)
  scfa_dependency_dxsdk()
  scfa_dependency_submodule(zlib)
  scfa_dependency_submodule(FX11)
  scfa_dependency_submodule(vulkan)
  scfa_dependency_download(dxc)
  scfa_dependency_source(ffmpeg)
  scfa_dependency_download(libjuice)
  scfa_dependency_download(libplum)
  scfa_dependency_download(libdatachannel)
  scfa_dependency_download(usrsctp)
  scfa_dependency_download(plog)
  scfa_dependency_download(mbedtls)
  scfa_dependency_download(monocypher)
  scfa_dependency_download(DirectXTex)
  scfa_dependency_download(imgui)
  scfa_dependency_download(SDL3)
  if(SCFA_DEPENDENCIES_ONLY OR SCFA_DEPENDENCIES_OF_ALL)
    # Not for Windows, dxc-linux for Linux alone (see their entries above): a run that doesn't name them skips them.
    scfa_dependency_download(DirectX-Headers)
    scfa_dependency_download(FAudio)
    scfa_dependency_download(dxc-linux)
    scfa_dependency_download(DirectXMath)
    scfa_dependency_download(stb)
    # macOS only.
    scfa_dependency_download(MoltenVK)
    # macOS and Android.
    scfa_dependency_download(dxc-source)
    scfa_dependency_download(dxc-spirv-headers)
    scfa_dependency_download(dxc-spirv-tools)
    scfa_dependency_download(dxc-directx-headers)
    # Android only.
    scfa_dependency_download(libarchive)
    scfa_dependency_download(xz)
  endif()
  if(freetype)
    scfa_dependency_download(freetype)
  endif()
  if(msdfgen)
    scfa_dependency_download(msdfgen)
  endif()
  scfa_dependency_download(lunasvg)
  scfa_dependency_download(meshoptimizer)
  scfa_dependency_download(exo2)
  if(zstd)
    scfa_dependency_download(zstd)
  endif()
  if(googletest)
    scfa_dependency_download(googletest)
  endif()

  scfa_dependency_patches(libplum download)
  scfa_dependency_patches(libjuice download)
  scfa_dependency_patches(libdatachannel download)
  scfa_dependency_patches(SDL3 download)
  scfa_dependency_patches(lunasvg download)
  if(freetype)
    scfa_dependency_patches(freetype download)
  endif()
  if(SCFA_DEPENDENCIES_ONLY OR SCFA_DEPENDENCIES_OF_ALL)
    # Not for Windows, as its download above.
    scfa_dependency_patches(FAudio download)
  endif()
endfunction()

# Sets <out> to the names of the dependencies that are missing or out of date.
function(_scfa_missing_dependencies out)
  set(_scfa_only_look TRUE)
  set_property(GLOBAL PROPERTY SCFA_DEPENDENCIES_MISSING "")
  _scfa_dependencies()
  get_property(missing GLOBAL PROPERTY SCFA_DEPENDENCIES_MISSING)
  list(REMOVE_DUPLICATES missing)
  set(${out} "${missing}" PARENT_SCOPE)
endfunction()

# Enters the submodules among the arguments in the repository's configuration. All worktrees share that file, and git
# fails instead of waiting when another process writes it.
function(_scfa_init_submodules)
  set(names ${ARGN})
  list(FILTER names INCLUDE REGEX "^(zlib|FX11|vulkan)$")
  _scfa_git("${_scfa_root}" failed rev-parse --git-common-dir)
  if(names AND NOT failed)
    _scfa_git_path(common "${_scfa_root}" "${_scfa_git_output}")
    scfa_wait_for_lock("${common}/scfa-submodules.lock" "a configure")
    list(TRANSFORM names PREPEND "dependencies/")
    _scfa_git("${_scfa_root}" failed submodule init -- ${names}) # `submodule update` below reports what fails here
    scfa_release_locks("${common}/scfa-submodules.lock")
  endif()
endfunction()

# Brings the dependencies of the arguments up to date at the same time, each in a process of its own that runs this
# script.
function(_scfa_dependencies_at_once)
  set(missing ${ARGN})
  if(NOT missing)
    return()
  endif()

  # A `;` or a lone bracket in a path would cut or join the commands, and a process would configure whatever folder this
  # one is in. Then this process does the work alone.
  set(paths "${SCFA_DEPENDENCIES_DIR};${_scfa_dependencies_script};${SCFA_GIT};${CMAKE_COMMAND};end")
  list(LENGTH paths count)
  if(NOT count EQUAL 5)
    return()
  endif()

  set(settings "")
  foreach(name IN ITEMS SCFA_DEPENDENCIES_DIR SCFA_GIT)
    if(DEFINED ${name})
      list(APPEND settings "-D${name}=${${name}}")
    endif()
  endforeach()
  # A folder that this process cannot use is not tried again, and its path could cut the command in two.
  scfa_cache_open(cache)
  if(NOT cache)
    set(cache OFF)
  endif()
  list(APPEND settings "-DSCFA_CACHE_DIR=${cache}")
  set(commands "")
  foreach(name IN LISTS missing)
    # The DirectX SDK is only missing here when no installed one will do.
    list(APPEND commands COMMAND "${CMAKE_COMMAND}" --log-level=NOTICE ${settings} -DSCFA_DXSDK_FORCE_DOWNLOAD=ON
      "-DSCFA_DEPENDENCIES_ONLY=${name}" -DSCFA_DEPENDENCIES_CHILD=ON -P "${_scfa_dependencies_script}")
  endforeach()
  list(JOIN missing ", " names)
  message(STATUS "Dependencies: fetching ${names}")
  # Commands of one execute_process run at the same time, as in a pipe. So each keeps its standard output empty: the
  # next one does not read it, and may be gone.
  set(ENV{SCFA_DEPENDENCIES_PARENT} "${_scfa_lock}")
  execute_process(${commands} RESULTS_VARIABLE results OUTPUT_QUIET ERROR_VARIABLE errors)
  unset(ENV{SCFA_DEPENDENCIES_PARENT})
  set(failed "")
  foreach(name result IN ZIP_LISTS missing results)
    if(NOT result STREQUAL "0")
      list(APPEND failed "${name}")
    endif()
  endforeach()
  if(failed)
    list(JOIN failed ", " failed)
    message(FATAL_ERROR "Dependencies: ${failed} could not be made ready; the others are. Configure again to repeat \
only these.\n${errors}")
  elseif(errors)
    message("${errors}")
  endif()
endfunction()

function(_scfa_update_dependencies)
  # Without this, a process that a configure started would wait below for that configure, which waits for it.
  if("$ENV{SCFA_DEPENDENCIES_PARENT}" STREQUAL _scfa_lock)
    message(FATAL_ERROR "Dependencies: a configure started this process without SCFA_DEPENDENCIES_CHILD")
  endif()
  # Another build folder of this checkout may be configured right now, and what it replaces is gone for a moment: so
  # nobody looks before the lock. It ends with this process, also when an error ends that. Without a lock, where
  # this user cannot write, a look is all that may follow.
  if(NOT EXISTS "${_scfa_downloads}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E make_directory "${_scfa_downloads}" ERROR_QUIET)
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E touch "${_scfa_lock}" RESULT_VARIABLE closed ERROR_QUIET)
  if(NOT closed)
    scfa_try_lock(other "${_scfa_lock}" "a configure of ${CMAKE_BINARY_DIR}")
    if(other)
      message(STATUS "Dependencies: waiting for ${other}")
      scfa_wait_for_lock("${_scfa_lock}" "a configure of ${CMAKE_BINARY_DIR}")
    endif()
  endif()
  _scfa_missing_dependencies(missing)
  if(missing AND closed)
    list(JOIN missing ", " missing)
    message(FATAL_ERROR "Dependencies: ${missing} must be fetched or updated, and this user cannot write \
${_scfa_lock}. Without that lock another configure could work on the same files.")
  endif()
  if(missing)
    _scfa_init_submodules(${missing})
    _scfa_dependencies_at_once(${missing})
    _scfa_dependencies()
  endif()
  scfa_release_locks("${_scfa_lock}")
endfunction()

# A process that _scfa_dependencies_at_once started never starts others: each copy would start more, without end.
if(SCFA_DEPENDENCIES_CHILD)
  # One that a stopped configure left behind may still be at work on the same dependency.
  scfa_wait_for_lock("${_scfa_downloads}/${SCFA_DEPENDENCIES_ONLY}.lock" "a configure")
  _scfa_dependencies()
else()
  _scfa_update_dependencies()
endif()
