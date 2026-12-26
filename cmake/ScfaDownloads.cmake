# What a configure downloads, once for all checkouts of a user: files known by their SHA-256, and single commits of git
# repositories. Both are entries of the shared cache:
# https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaCache.cmake
#
#   downloads/<sha256>-<name>   the file as it came. A checkout has a second name for it, a hard link, in
#                               dependencies/.downloads, so it needs the cache no more; on another disk, a copy.
#   downloads/<commit>.git      a bare repository with this one commit, to clone from
#
# No unpacked trees are shared: every checkout unpacks its own, which is faster than copying one, and nobody can change
# what another checkout compiles.
# Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/SharedCacheRules.cpp

# Engine addition: https://github.com/Draiget/scfa-re/issues/641
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaCache.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGitVariables.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaNetwork.cmake")

# Notes that this checkout needs the file <name> with this SHA-256 as its <what>. At every configure, also when the file
# is there, so that `clean unused` knows it.
function(scfa_use_download what name sha256)
  scfa_cache_use("${what}" "downloads/${sha256}-${name}")
endfunction()

# Sets <out> to ON when <file> is there and has this SHA-256. A process of its own reads it: file(SHA256) ends the one
# that cannot, as after a build of the user root.
function(scfa_has_sha256 out file sha256)
  set(${out} OFF PARENT_SCOPE)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sha256sum "${file}" OUTPUT_VARIABLE have ERROR_QUIET)
  if(have MATCHES "^${sha256} ")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Gives the file <own> a second name in the shared cache, as <entry>. With COPY_ON_ERROR another disk gets a copy.
function(_scfa_share_file own entry)
  scfa_cache_begin(made "${entry}")
  if(NOT made)
    return()
  endif()
  file(CREATE_LINK "${own}" "${made}" RESULT why ${ARGN})
  if(NOT why)
    scfa_cache_finish(failed "${entry}")
  elseif(ARGN)
    scfa_cache_without("${entry}" "${why}")
  endif()
endfunction()

# Puts the file of <entry> at <own>: the one that is there, else the cache's, else from the first of the URLs that has
# it; one that only refuses for the moment is asked again. Sets <failure> to why there is none, else to "". The caller has
# the lock of the entry.
function(_scfa_get_file failure own entry sha256)
  set(${failure} "" PARENT_SCOPE)
  scfa_cache_path(shared "${entry}")
  # The two are one file with two names, and an older commit in some checkout still writes into the one in .downloads.
  # So whichever is used is read again here, and a wrong one is replaced.
  scfa_has_sha256(right "${own}" "${sha256}")
  if(right)
    get_filename_component(downloads "${own}" DIRECTORY)
    scfa_marked(marked "${downloads}")
    if(NOT marked STREQUAL "here") # an older commit, or a copy: only this file puts a download there under its name
      scfa_mark(failed "${downloads}")
    endif()
    if(shared AND NOT EXISTS "${shared}")
      # Not on another disk, where it would be a copy: GitHub's Windows runners would make one in every job for nobody.
      _scfa_share_file("${own}" "${entry}")
    endif()
    return()
  endif()
  set(folder "${SCFA_DEPENDENCIES_DIR}")
  if(shared)
    scfa_has_sha256(right "${shared}" "${sha256}")
    if(right)
      scfa_make_room(failed "${folder}" "${own}")
      if(NOT failed)
        file(CREATE_LINK "${shared}" "${own}" RESULT failed COPY_ON_ERROR)
      endif()
      if(NOT failed)
        return()
      endif()
    endif()
  endif()

  # Into the checkout first: the cache may be full, closed or gone when the download ends.
  # The checksum is compared here, not by EXPECTED_HASH, which ends the configure before the next URL is tried.
  set(made "${own}.part")
  scfa_make_room(failed "${folder}" "${made}") # of a download that was ended
  if(failed)
    set(${failure} " ${made}: ${failed}" PARENT_SCOPE)
    return()
  endif()
  scfa_made("${made}")
  set(failures "")
  # Every URL once, then again those whose server refused for the moment.
  set(urls "${ARGN}")
  foreach(wait IN ITEMS 0 LISTS SCFA_WAITS)
    if(wait)
      message(NOTICE "-- Downloading again in ${wait} s:${failures}")
      execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${wait})
    endif()
    set(again "")
    foreach(url IN LISTS urls)
      message(NOTICE "-- Downloading ${url}") # not STATUS, which goes to the output: that is for the answer of a command
      set(header "")
      if(url MATCHES "^https://ghcr\\.io/") # it gives its public files to any token, and to nobody without one
        set(header HTTPHEADER "Authorization: Bearer QQ==")
      endif()
      file(DOWNLOAD "${url}" "${made}" ${header} INACTIVITY_TIMEOUT ${SCFA_SILENCE} STATUS status LOG log TLS_VERIFY ON)
      list(GET status 0 code)
      if(code EQUAL 0)
        file(SHA256 "${made}" have)
        if(have STREQUAL sha256)
          scfa_make_room(failed "${folder}" "${own}")
          if(NOT failed)
            scfa_move(failed "${made}" "${own}")
          endif()
          if(failed)
            set(${failure} " ${own}: ${failed}" PARENT_SCOPE)
            return()
          endif()
          _scfa_share_file("${own}" "${entry}" COPY_ON_ERROR)
          return()
        endif()
        set(status "SHA256 ${have}, expected ${sha256}")
      else()
        scfa_passes(passes "${status}" "${log}")
        if(passes)
          list(APPEND again "${url}")
        endif()
        scfa_download_error(status "${status}")
      endif()
      scfa_delete(kept "${folder}" "${made}")
      string(REPLACE "\n  ${url}: ${status}" "" failures "${failures}") # the same again
      string(APPEND failures "\n  ${url}: ${status}")
    endforeach()
    set(urls "${again}")
    if(NOT urls)
      break()
    endif()
  endforeach()
  if(NOT failures)
    set(failures " ${own} is not there")
  endif()
  set(${failure} "${failures}" PARENT_SCOPE)
endfunction()

# Sets <out> to the path of the file <name> with this SHA-256 in dependencies/.downloads. Without URLs it takes only
# what is on this computer. "" when there is none; <out>_failure says why.
function(scfa_download out name sha256)
  set(own "${SCFA_DEPENDENCIES_DIR}/.downloads/${name}")
  set(folder "${SCFA_DEPENDENCIES_DIR}/.downloads")
  if(NOT EXISTS "${folder}")
    scfa_mark(failed "${folder}")
  endif()
  set(entry "downloads/${sha256}-${name}")
  scfa_cache_lock("${entry}")
  _scfa_get_file(failure "${own}" "${entry}" "${sha256}" ${ARGN})
  scfa_cache_unlock("${entry}")
  if(failure)
    set(own "")
  endif()
  set(${out} "${own}" PARENT_SCOPE)
  set(${out}_failure "${failure}" PARENT_SCOPE)
endfunction()

# Sets <out> to a bare repository that holds <commit>, fetched from <url>; "" when nothing is shared, or when the server
# gives no single commit. Nobody deletes the repository before scfa_end_download_commit, which has to follow.
function(scfa_download_commit out url commit)
  set(${out} "" PARENT_SCOPE)
  set(entry "downloads/${commit}.git")
  scfa_cache_path(shared "${entry}")
  if(NOT shared)
    return()
  endif()
  scfa_cache_lock("${entry}")
  scfa_cache_path(shared "${entry}") # "" when the lock was refused
  set(failed "")
  if(NOT EXISTS "${shared}")
    set(failed 1)
    scfa_cache_begin(made "${entry}")
    if(made) # else refused since the first line
      message(NOTICE "-- Fetching ${commit} from ${url}")
      execute_process(COMMAND "${SCFA_GIT}" init --quiet --bare --template= "${made}" RESULT_VARIABLE failed OUTPUT_QUIET
                      ERROR_VARIABLE error)
      if(NOT failed)
        # Into a branch, because a clone takes only what a name leads to. Without maintenance, which Git 2.54 leaves at
        # work after a fetch, while somebody may delete the entry.
        foreach(wait IN ITEMS 0 LISTS SCFA_WAITS)
          if(wait)
            message(STATUS "Fetching again in ${wait} s: ${error}")
            execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${wait})
          endif()
          execute_process(COMMAND "${SCFA_GIT}" ${SCFA_GIT_SILENCE} -c maintenance.auto=false --git-dir "${made}" fetch
                                  --quiet --depth 1 "${url}" "${commit}:refs/heads/pin"
                          RESULT_VARIABLE failed OUTPUT_QUIET ERROR_VARIABLE error)
          scfa_git_passes(passes "${error}")
          if(NOT failed OR NOT passes)
            break()
          endif()
        endforeach()
      endif()
      if(failed)
        scfa_cache_without("${entry}" "${error}")
      else()
        scfa_cache_finish(failed "${entry}")
      endif()
    endif()
  endif()
  if(failed)
    scfa_cache_unlock("${entry}")
  else()
    set(${out} "${shared}" PARENT_SCOPE)
  endif()
endfunction()

# After scfa_download_commit gave a repository, when it was read.
function(scfa_end_download_commit commit)
  scfa_cache_unlock("downloads/${commit}.git")
endfunction()

# After a clone from the repository of <commit> failed: sets <out> to its state, "repository is gone", "... damaged" or
# "... whole", and deletes a damaged one.
function(scfa_check_commit out commit)
  set(entry "downloads/${commit}.git")
  scfa_cache_path(shared "${entry}")
  scfa_cache_lock("${entry}")
  scfa_cache_path(shared "${entry}") # "" when the lock was refused
  if(NOT EXISTS "${shared}")
    set(state "repository is gone")
  else()
    execute_process(COMMAND "${SCFA_GIT}" --git-dir "${shared}" fsck --full --no-dangling RESULT_VARIABLE failed
      OUTPUT_QUIET ERROR_QUIET)
    if(failed)
      set(state "repository is damaged")
      scfa_cache_delete("${entry}")
    else()
      set(state "repository is whole")
    endif()
  endif()
  scfa_cache_unlock("${entry}")
  set(${out} "${state}" PARENT_SCOPE)
endfunction()
