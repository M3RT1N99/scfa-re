# What the checkouts of a user share, so that a worktree or a second clone needs neither the network nor the time again:
# downloads/ has files as they came, built/ what takes long to make of them and is the same for every checkout.
#
# Both are in the folder SCFA_CACHE_DIR, a variable of CMake or else of the environment; without one, in scfa-re-build
# where the system keeps caches. OFF shares nothing. Then, and when the folder cannot be used, which one line tells, the
# functions below do nothing, and a caller goes on as for an entry that is not there: the cache never stops a build.
#
# An entry is one file or folder, downloads/<name> or built/<name>. Checkouts use it at the same time, and it may be
# deleted whenever nobody does, because of these rules:
# - Its name holds a digest of all that decides its content, so that no name ever means two contents.
# - It has the name only when it is complete: it is made beside its place and then renamed.
# - Who makes, copies or deletes it holds its lock. A process holds one such lock at a time.
# - Nothing refers to it afterwards. One that is gone is made again.
#
#   set(entry "built/dxc-${digest}")
#   scfa_cache_use(dxc "${entry}")                 # at every configure or build
#   scfa_cache_lock("${entry}")
#   scfa_cache_fetch(found "${entry}" "${folder}")
#   if(NOT found)
#     ...                                          # make the files in the folder, as without a cache
#     scfa_cache_store("${entry}" "${folder}" libdxcompiler.dylib)
#   endif()
#   scfa_cache_unlock("${entry}")
#
# `scfa health` shows the cache; `scfa clean cache` and `clean unused` make room.

# Engine addition: https://github.com/Draiget/scfa-re/issues/641
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaDelete.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaLock.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaLongLists.cmake")

# ---- The folder ----

# Sets <out> to the folder of the cache, whether it is there yet or not, and to "" when nothing is shared.
function(scfa_cache_dir out)
  set(dir "${SCFA_CACHE_DIR}")
  if(dir STREQUAL "")
    set(dir "$ENV{SCFA_CACHE_DIR}")
  endif()
  if(dir STREQUAL "")
    if(CMAKE_HOST_WIN32)
      set(dir "$ENV{LOCALAPPDATA}")
    elseif(CMAKE_HOST_APPLE AND IS_ABSOLUTE "$ENV{HOME}")
      set(dir "$ENV{HOME}/Library/Caches")
    elseif(IS_ABSOLUTE "$ENV{XDG_CACHE_HOME}")
      set(dir "$ENV{XDG_CACHE_HOME}")
    elseif(IS_ABSOLUTE "$ENV{HOME}")
      set(dir "$ENV{HOME}/.cache")
    endif()
    if(dir)
      # Not scfa-re: on Windows the game keeps the player's sign-in in the folder of that name.
      string(APPEND dir "/scfa-re-build")
    endif()
  endif()
  if(NOT dir) # OFF, or a system that names no place
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  cmake_path(SET dir NORMALIZE "${dir}")
  if(NOT IS_ABSOLUTE "${dir}")
    # No whole path: from another folder it would be another cache. The build goes on without one.
    get_property(refused GLOBAL PROPERTY SCFA_CACHE_REFUSED)
    if(NOT dir STREQUAL refused)
      _scfa_cache_refuse("${dir}" "is no whole path, which SCFA_CACHE_DIR takes, or OFF to share nothing")
    endif()
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  string(REGEX REPLACE "(.)/$" "\\1" dir "${dir}")
  set(${out} "${dir}" PARENT_SCOPE)
endfunction()

# Sets <out> to the names of what is in <folder>, hidden files too.
function(_scfa_cache_list out folder)
  scfa_glob_pattern(pattern "${folder}")
  file(GLOB names LIST_DIRECTORIES ON RELATIVE "${folder}" "${pattern}/*")
  list(REMOVE_ITEM names .DS_Store) # the Finder's
  set(${out} "${names}" PARENT_SCOPE)
endfunction()

# Sets <why> to the reason when somebody else than this user can put files into <dir>, also as another folder in its
# place: the build runs what is in there. <dir> may not be there yet.
function(_scfa_cache_who_writes why dir)
  set(${why} "" PARENT_SCOPE)
  foreach(question -u -un -g -gn)
    execute_process(COMMAND id ${question} OUTPUT_VARIABLE id${question} OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endforeach()
  # Many systems give each user a group of the same name with nobody else in it, and open new folders to it. Others have
  # one for all, as "staff" on macOS.
  set(group -perm -0020)
  if("${id-un}" STREQUAL "${id-gn}")
    list(APPEND group ! -group "${id-g}")
  endif()

  set(folders "")
  foreach(folder "${dir}" "${dir}/downloads" "${dir}/built" "${dir}/locks" "${dir}/used-by")
    if(IS_DIRECTORY "${folder}")
      list(APPEND folders "${folder}")
    endif()
  endforeach()
  if(folders)
    execute_process(COMMAND find -H ${folders} -prune "(" ! -user "${id-u}" -o -perm -0002 ")" OUTPUT_VARIABLE open
      RESULT_VARIABLE failed ERROR_QUIET)
    if(open OR failed)
      set(${why} "it belongs to another user, or every user can write to it" PARENT_SCOPE)
      return()
    endif()
    execute_process(COMMAND find -H ${folders} -prune ${group} OUTPUT_VARIABLE open RESULT_VARIABLE failed ERROR_QUIET)
    if(open OR failed)
      set(${why} "it can be written by each user of its group, which `chmod -R go-w ${dir}` ends" PARENT_SCOPE)
      return()
    endif()
  endif()

  # Whoever can write into a folder above it can put another one in its place. The system's own folders end the search.
  set(there "${dir}") # or the first folder above it that is there: a new CMake stops at a path that leads to nothing
  while(there AND NOT IS_DIRECTORY "${there}")
    cmake_path(GET there PARENT_PATH there)
  endwhile()
  file(REAL_PATH "${there}" folder)
  set(folders "")
  if(NOT there STREQUAL dir)
    list(APPEND folders "${folder}")
  endif()
  while(TRUE)
    cmake_path(GET folder PARENT_PATH parent)
    if(parent STREQUAL folder)
      break()
    endif()
    set(folder "${parent}")
    if(IS_DIRECTORY "${folder}")
      list(APPEND folders "${folder}")
    endif()
  endwhile()
  execute_process(COMMAND find -H ${folders} -prune -user 0 OUTPUT_VARIABLE system ERROR_QUIET)
  string(REPLACE "\n" ";" system "${system}")
  set(owner "")
  if(NOT "${id-u}" STREQUAL "0") # in a container root's home folder can be one from outside, with the owner that it has there
    set(owner ! -user "${id-u}" -o)
  endif()
  foreach(folder IN LISTS folders)
    if(folder IN_LIST system)
      return()
    endif()
    execute_process(COMMAND find -H "${folder}" -prune "(" ${owner} -perm -0002 -o ${group} ")" OUTPUT_VARIABLE open
      RESULT_VARIABLE failed ERROR_QUIET)
    if(open OR failed)
      set(${why} "it is in ${folder}, which belongs to another user or is open to others (`chmod go-w` ends that)"
        PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Takes the right to write into <path>, and into all that is in it, from everybody but this user. What a system gives to
# new folders can hold it.
function(_scfa_cache_close path)
  if(NOT CMAKE_HOST_WIN32)
    execute_process(COMMAND chmod -R go-w "${path}" OUTPUT_QUIET ERROR_QUIET)
  endif()
endfunction()

# Sets <out> to "cache" when <dir> is such a cache, which its mark tells, to "free" when it can become one, because it
# is not there or empty or was one when this process opened it, and to "taken" when it must stay as it is. <out>_why
# then says why: "it ...".
function(scfa_cache_state out dir)
  set(${out} taken PARENT_SCOPE)
  # Lists of CMake have the path in them. A `;` would cut it there, and a lone bracket join it with the next element.
  set(list "${dir};next")
  list(LENGTH list count)
  if(NOT count EQUAL 2)
    set(${out}_why "it has ; or a lone [ or ] in its path" PARENT_SCOPE)
    return()
  endif()
  # Behind a link are somebody's own files, which `clean cache` would take for entries.
  foreach(part downloads built locks used-by)
    if(IS_SYMLINK "${dir}/${part}")
      set(${out}_why "it has a link in place of its folder ${part}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out}_why "it has other files in it" PARENT_SCOPE)

  # First what is there, then the mark: a cache that another process is making has the mark before anything else.
  _scfa_cache_list(others "${dir}")
  list(FILTER others EXCLUDE REGEX "^\\.CACHEDIR\\.TAG\\.") # a mark that is not in its place yet
  set(state free)
  # Who deletes a cache that is in use leaves what is made meanwhile, and without the mark nobody could use it again.
  get_property(opened GLOBAL PROPERTY SCFA_CACHE_OPENED)
  if(others AND NOT dir STREQUAL opened)
    set(state taken)
    # After a power failure the mark can be missing, as the last file that was written. No other folder has these names.
    if("locks" IN_LIST others AND "used-by" IN_LIST others)
      list(REMOVE_ITEM others downloads built locks used-by)
      if(NOT others)
        set(state free)
      endif()
    endif()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${dir}/CACHEDIR.TAG" OUTPUT_VARIABLE tag ERROR_QUIET)
  if(tag MATCHES "${SCFA_CACHE_MARK}")
    set(state cache)
  endif()
  if(NOT CMAKE_HOST_WIN32)
    _scfa_cache_who_writes(why "${dir}")
    if(why)
      set(state taken)
      set(${out}_why "${why}" PARENT_SCOPE)
    endif()
  endif()
  set(${out} ${state} PARENT_SCOPE)
endfunction()

# Says once why <dir> is not used. The build goes on without it. A NOTICE, as all here that somebody should know: a
# configure shows nothing else of the processes that it starts.
function(_scfa_cache_refuse dir why)
  message(NOTICE "Nothing is shared with other checkouts: ${dir} ${why}")
  set_property(GLOBAL PROPERTY SCFA_CACHE_REFUSED "${dir}")
  set_property(GLOBAL PROPERTY SCFA_CACHE_OPENED "")
endfunction()

# Sets <out> to the folder of the cache, ready for entries, and to "" when nothing is shared.
function(scfa_cache_open out)
  scfa_cache_dir(dir)
  get_property(opened GLOBAL PROPERTY SCFA_CACHE_OPENED)
  # Without its mark it was deleted meanwhile. What this process writes would make a folder of it that no cache may use.
  if(NOT dir OR (dir STREQUAL opened AND EXISTS "${dir}/CACHEDIR.TAG"))
    set(${out} "${dir}" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
  get_property(refused GLOBAL PROPERTY SCFA_CACHE_REFUSED)
  if(dir STREQUAL refused)
    return()
  endif()

  scfa_cache_state(state "${dir}")
  if(state STREQUAL "taken")
    string(REGEX REPLACE "^it " "" why "${state_why}")
    _scfa_cache_refuse("${dir}" "${why}. The cache needs a folder of its own: -DSCFA_CACHE_DIR=<folder>")
    return()
  endif()
  # Here and below, what writes or reads a file of the cache is a process of its own, or it gives a result: file() ends
  # the process when the file is closed to this user, or when somebody deletes it in this moment.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E make_directory "${dir}" RESULT_VARIABLE failed OUTPUT_QUIET ERROR_QUIET)
  if(NOT failed AND state STREQUAL "free")
    _scfa_cache_close("${dir}")
    # The first line keeps the folder out of backups: https://bford.info/cachedir/
    scfa_write_file(failed "${dir}/CACHEDIR.TAG" "Signature: 8a477f597d28d172789f06886806bc55
# What the checkouts of https://github.com/Draiget/scfa-re share. To empty it: scfa clean cache
")
  endif()
  if(failed)
    _scfa_cache_refuse("${dir}" "cannot be written")
    return()
  endif()
  # A new file tells whether a folder can be written; its name is none of an entry or a note.
  string(RANDOM LENGTH 8 random)
  set(folders "${dir}/downloads" "${dir}/built" "${dir}/locks" "${dir}/used-by")
  list(TRANSFORM folders APPEND "/.${random}~" OUTPUT_VARIABLE files)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E make_directory ${folders} RESULT_VARIABLE failed OUTPUT_QUIET
    ERROR_QUIET)
  if(NOT failed)
    if(state STREQUAL "free")
      _scfa_cache_close("${dir}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E touch ${files} RESULT_VARIABLE failed OUTPUT_QUIET ERROR_QUIET)
    foreach(file IN LISTS files)
      scfa_delete(kept "${dir}" "${file}")
    endforeach()
  endif()
  if(failed)
    _scfa_cache_refuse("${dir}" "has a folder that cannot be written")
    return()
  endif()
  set_property(GLOBAL PROPERTY SCFA_CACHE_OPENED "${dir}")
  set(${out} "${dir}" PARENT_SCOPE)
endfunction()

# ---- Entries ----

# Sets <out> to ON when <entry> can be the name of one.
function(_scfa_cache_is_entry out entry)
  set(${out} OFF PARENT_SCOPE)
  if(entry MATCHES "^(downloads|built)/[A-Za-z0-9][A-Za-z0-9._+-]*$")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to where <entry> is once it is made, and to "" when nothing is shared.
function(scfa_cache_path out entry)
  _scfa_cache_is_entry(right "${entry}")
  if(NOT right)
    message(FATAL_ERROR "The shared cache has no place for ${entry}")
  endif()
  scfa_cache_open(path)
  if(path)
    string(APPEND path "/${entry}")
  endif()
  set(${out} "${path}" PARENT_SCOPE)
endfunction()

# Sets <out> to the file that is locked for <entry>. It always stays: others may be waiting for it.
function(scfa_cache_lock_file out entry)
  scfa_cache_dir(dir)
  string(REPLACE "/" "-" name "${entry}")
  set(${out} "${dir}/locks/${name}" PARENT_SCOPE)
endfunction()

# Sets <out> to the root of this checkout.
function(_scfa_cache_checkout out)
  get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  set(${out} "${root}" PARENT_SCOPE)
endfunction()

# Waits until nobody else makes, copies or deletes <entry>, then keeps the others from it until scfa_cache_unlock or
# until this process ends.
function(scfa_cache_lock entry)
  scfa_cache_path(path "${entry}")
  if(NOT path)
    return()
  endif()
  scfa_cache_lock_file(file "${entry}")
  # After a build of the user root it can be closed to this one. file(LOCK) would end this process there.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E touch "${file}" RESULT_VARIABLE failed OUTPUT_QUIET ERROR_QUIET)
  if(failed)
    scfa_cache_dir(dir)
    _scfa_cache_refuse("${dir}" "has a lock that cannot be written: ${file}")
    return()
  endif()
  scfa_lock_closed(why "${file}")
  if(why)
    scfa_cache_dir(dir)
    _scfa_cache_refuse("${dir}" "has a lock that belongs to ${why}")
    return()
  endif()
  _scfa_cache_checkout(root)
  scfa_try_lock(holder "${file}" "a build in ${root}")
  if(holder)
    message(STATUS "Waiting for ${holder}, which makes or copies ${entry}")
    scfa_wait_for_lock("${file}" "a build in ${root}")
  endif()
endfunction()

# As scfa_cache_lock, but waits for nobody: sets <out> to who has the lock of <entry>, and to "" when this process has it
# now. scfa_cache_unlock follows in both cases.
function(scfa_cache_try_lock out entry)
  scfa_cache_lock_file(file "${entry}")
  _scfa_cache_checkout(root)
  scfa_try_lock(holder "${file}" "a build in ${root}")
  set(${out} "${holder}" PARENT_SCOPE)
endfunction()

# When the cache is gone and cannot be made again, the lock goes with this process.
function(scfa_cache_unlock entry)
  scfa_cache_lock_file(file "${entry}")
  scfa_cache_open(dir) # where somebody deleted the cache, file(LOCK) makes the file of the lock again
  if(dir OR EXISTS "${file}")
    scfa_release_locks("${file}")
  endif()
endfunction()

# Sets <out> to where to make the file or folder that becomes <entry>, and to "" when nothing is shared. The caller has
# the lock, so what is there is of a process that did not end well: it goes.
function(scfa_cache_begin out entry)
  scfa_cache_path(path "${entry}")
  if(path)
    string(REGEX REPLACE "/([^/]+)$" "/.\\1" path "${path}")
    scfa_cache_dir(dir)
    scfa_delete(kept "${dir}" "${path}")
    if(kept)
      message(NOTICE "Other checkouts have to get ${entry} themselves: ${kept}")
      set(path "")
    endif()
  endif()
  set(${out} "${path}" PARENT_SCOPE)
endfunction()

# Says <why> the cache does not get <entry>, and deletes what is there of it.
function(scfa_cache_without entry why)
  string(REGEX REPLACE "[ \n]+" " " why "${why}")
  string(STRIP "${why}" why)
  message(NOTICE "Other checkouts have to get ${entry} themselves: ${why}")
  scfa_cache_begin(made "${entry}")
endfunction()

# Makes that <entry> and sets <failed> to 0, or says why it cannot.
function(scfa_cache_finish failed entry)
  scfa_cache_path(path "${entry}")
  set(why ON)
  if(path)
    string(REGEX REPLACE "/([^/]+)$" "/.\\1" made "${path}")
    scfa_cache_dir(dir)
    scfa_delete(why "${dir}" "${path}")
    if(NOT why)
      _scfa_cache_close("${made}")
      scfa_move(why "${made}" "${path}")
    endif()
    if(why)
      scfa_cache_without("${entry}" "${why}")
    endif()
  endif()
  set(${failed} "${why}" PARENT_SCOPE)
endfunction()

# Keeps copies of the files and folders <names>... in <folder> as <entry>, or says why not.
function(scfa_cache_store entry folder)
  scfa_cache_path(path "${entry}")
  scfa_cache_begin(made "${entry}")
  if(NOT made) # also when the cache went between the two lines
    return()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DFOLDER=${folder}" "-DNAMES=${ARGN}" "-DMADE=${made}" "-DENTRY=${path}"
      -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ScfaCacheStore.cmake"
    RESULT_VARIABLE failed OUTPUT_QUIET ERROR_VARIABLE why)
  if(failed)
    string(REGEX REPLACE "^CMake Error at [^\n]*" "" why "${why}")
    scfa_cache_without("${entry}" "${why}")
  endif()
endfunction()

# Sets <out> to ON when <folder> has the files of the entry at <path> as they were stored.
function(_scfa_cache_has_files out folder path)
  set(${out} OFF PARENT_SCOPE)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${path}/SHA256SUMS" OUTPUT_VARIABLE sums ERROR_QUIET)
  if(NOT sums MATCHES "^(.+\n)([0-9a-f]+)\n$") # the last line is the digest of the others
    return()
  endif()
  set(sums "${CMAKE_MATCH_1}")
  set(whole "${CMAKE_MATCH_2}")
  string(SHA256 have "${sums}")
  if(NOT have STREQUAL whole)
    return()
  endif()
  string(REGEX REPLACE "[0-9a-f]+  ([^\n]+)\n" "\\1;" names "${sums}")
  set(have "")
  while(names)
    scfa_take_part(part names)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sha256sum ${part} WORKING_DIRECTORY "${folder}"
      RESULT_VARIABLE failed OUTPUT_VARIABLE some ERROR_QUIET)
    string(APPEND have "${some}")
  endwhile()
  if(have STREQUAL sums)
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <found> to ON when <entry> is there, and puts a copy of its files into <folder> then. They get the time of the
# copy, as a build needs them. A damaged entry, as a power failure leaves one, is deleted.
function(scfa_cache_fetch found entry folder)
  set(${found} OFF PARENT_SCOPE)
  scfa_cache_path(path "${entry}")
  if(NOT path OR NOT EXISTS "${path}")
    return()
  endif()
  # Not file(COPY), which leaves out a file that is almost as old as the one it would replace.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_directory "${path}/files" "${folder}" OUTPUT_QUIET ERROR_QUIET)
  _scfa_cache_has_files(right "${folder}" "${path}")
  if(NOT right)
    # Not every wrong copy is of a wrong entry: the disk of this checkout may be full.
    _scfa_cache_has_files(whole "${path}/files" "${path}")
    if(whole)
      message(NOTICE "The ${entry} of the shared cache cannot be copied to ${folder}")
    else()
      message(NOTICE "The shared cache has a damaged ${entry}, which is made again")
      scfa_cache_dir(dir)
      scfa_delete(kept "${dir}" "${path}")
    endif()
  endif()
  set(${found} ${right} PARENT_SCOPE)
endfunction()

# ---- Who needs what ----

# Sets <out> to the 16 digits that stand for <text> in the name of a note.
function(_scfa_cache_digest out text)
  string(SHA256 digest "${text}")
  string(SUBSTRING "${digest}" 0 16 digest)
  set(${out} "${digest}" PARENT_SCOPE)
endfunction()

# Notes that this checkout needs <entry> as its <what>, instead of the one that it noted before. `clean unused` keeps
# what a checkout noted for as long as that checkout exists. Each <what> has a file of its own, because the processes of
# one build note at the same time, and two files when it is both downloaded and built, as FFmpeg is. The names hold
# digests of the checkout and of the entry, so nobody has to read a file here.
function(scfa_cache_use what entry)
  scfa_cache_path(path "${entry}")
  if(NOT path)
    return()
  endif()
  scfa_cache_dir(dir)
  _scfa_cache_checkout(root)
  _scfa_cache_digest(user "${root}")
  _scfa_cache_digest(needs "${entry}")
  string(REGEX MATCH "^[a-z]+" kind "${entry}")
  set(note "${dir}/used-by/${user}-${kind}-${what}-")
  set(file "${note}${needs}")
  if(NOT EXISTS "${file}")
    scfa_glob_pattern(pattern "${note}")
    string(REPEAT "?" 16 any)
    file(GLOB others "${pattern}${any}")
    # Another build of this checkout can make the same note at this moment.
    list(FILTER others EXCLUDE REGEX "-${needs}$")
    scfa_write_file(failed "${file}" "${entry}\n${root}\n")
    if(failed)
      _scfa_cache_refuse("${dir}" "cannot be written. Is its disk full?")
    elseif(others)
      # Not before the new note is there, because `clean unused` must find one at every moment.
      scfa_delete(kept "${dir}" ${others})
    endif()
  endif()
endfunction()

# Sets <out> to TRUE when the checkout <folder> was deleted, and to FALSE also when it is on a disk that is not connected.
function(_scfa_cache_is_gone out folder)
  set(${out} FALSE PARENT_SCOPE)
  if(IS_DIRECTORY "${folder}")
    return()
  endif()
  # Where the systems put a disk that comes and goes. One that is not connected can leave its empty folder.
  set(disks "/Volumes/[^/]+|(/run)?/media/[^/]+(/[^/]+)?|/mnt/[^/]+|//[^/]+/[^/]+")
  if(CMAKE_HOST_WIN32)
    string(APPEND disks "|[A-Za-z]:")
  endif()
  # One MATCHES: with two, the one that fails can come last, and it empties CMAKE_MATCH_1.
  if(folder MATCHES "^(${disks})/")
    _scfa_cache_list(there "${CMAKE_MATCH_1}/")
    if(NOT there)
      return()
    endif()
  endif()
  set(${out} TRUE PARENT_SCOPE)
endfunction()

# Sets <needed> to the digests of the entries that checkouts noted, <old> to the notes of checkouts that are gone, and
# <unread> to the reason when nobody can tell whether the checkout of some note is gone. What such a note names is
# needed too.
#
# A build can replace a note at any moment, and file(READ) would end this process then. `cmake -E cat` goes on, but can
# lose all that comes after the missing one and still report success. So nothing follows from a note that was not read.
# A checkout is gone when the folder that one of its notes tells is not there, but its disk is. The names of all its notes start with the
# digest of that folder.
function(_scfa_cache_notes needed old unread)
  scfa_cache_dir(dir)
  _scfa_cache_list(names "${dir}/used-by")
  list(FILTER names EXCLUDE REGEX "^\\.") # not in its place yet
  set(known "")
  set(gone "")
  set(why "a build changes them")
  set(rest "${names}")
  while(rest)
    scfa_take_part(part rest)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E cat ${part} WORKING_DIRECTORY "${dir}/used-by"
      RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_QUIET ENCODING UTF-8)
    if(NOT status MATCHES "^[0-9]+$") # it did not start or did not end by itself
      set(why "${status}")
    endif()
    while(text MATCHES "^[^\n]*\n([^\n]*)\n(.*)$")
      set(text "${CMAKE_MATCH_2}")
      _scfa_cache_digest(user "${CMAKE_MATCH_1}")
      list(APPEND known ${user})
      _scfa_cache_is_gone(is_gone "${CMAKE_MATCH_1}")
      if(is_gone)
        list(APPEND gone ${user})
      endif()
    endwhile()
  endwhile()
  set(${unread} "" PARENT_SCOPE)
  set(entries "")
  set(notes "")
  foreach(name IN LISTS names)
    string(SUBSTRING "${name}" 0 16 user)
    if(user IN_LIST gone)
      list(APPEND notes "${dir}/used-by/${name}")
      continue()
    endif()
    string(REGEX MATCH "[^-]+$" entry "${name}")
    list(APPEND entries "${entry}")
    if(NOT user IN_LIST known)
      set(${unread} "${why}" PARENT_SCOPE)
    endif()
  endforeach()
  set(${needed} "${entries}" PARENT_SCOPE)
  set(${old} "${notes}" PARENT_SCOPE)
endfunction()

# ---- Making room ----

# These work on a folder that is a cache, as scfa_cache_state tells, and make none.

# Sets <entries> to every entry that is there, also one that a process did not finish, and <unused> to those of them
# that no checkout needs any more: every checkout that noted it is gone or has noted another one since.
function(scfa_cache_entries entries unused)
  scfa_cache_dir(dir)
  set(all "")
  foreach(kind downloads built)
    _scfa_cache_list(names "${dir}/${kind}")
    foreach(name IN LISTS names)
      string(REGEX REPLACE "^\\." "" name "${name}")
      _scfa_cache_is_entry(right "${kind}/${name}")
      if(right)
        list(APPEND all "${kind}/${name}")
      endif()
    endforeach()
  endforeach()
  list(REMOVE_DUPLICATES all)
  _scfa_cache_notes(needed old unread)
  if(NOT unread STREQUAL "")
    message(NOTICE "Some notes in ${dir}/used-by cannot be read (${unread}), so what their checkouts need stays")
  endif()
  set(free "")
  foreach(entry IN LISTS all)
    _scfa_cache_digest(digest "${entry}")
    # A profile of this computer took hours to record, and the next one replaces it (cmake/launch/profiles.cmake).
    if(NOT digest IN_LIST needed AND NOT entry MATCHES "-profile-")
      list(APPEND free "${entry}")
    endif()
  endforeach()
  set(${entries} "${all}" PARENT_SCOPE)
  set(${unused} "${free}" PARENT_SCOPE)
endfunction()

# Sets <out> to ON when a note says that a checkout needs <entry>. The caller has its lock, so none comes unseen.
function(scfa_cache_is_noted out entry)
  scfa_cache_dir(dir)
  _scfa_cache_digest(digest "${entry}")
  _scfa_cache_list(names "${dir}/used-by")
  list(FILTER names INCLUDE REGEX "-${digest}$")
  set(${out} OFF PARENT_SCOPE)
  if(names)
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to the files and folders that hold <entry>, finished or not.
function(scfa_cache_files out entry)
  scfa_cache_dir(dir)
  string(REPLACE "/" "/." unfinished "${entry}")
  set(files "")
  foreach(file "${dir}/${entry}" "${dir}/${unfinished}")
    if(EXISTS "${file}")
      list(APPEND files "${file}")
    endif()
  endforeach()
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# Deletes <entry>, whose lock the caller has. It loses its name first: when this process is stopped in the middle, what
# remains is an unfinished one.
function(scfa_cache_delete entry)
  scfa_cache_dir(dir)
  string(REPLACE "/" "/." unfinished "${entry}")
  scfa_delete(kept "${dir}" "${dir}/${unfinished}")
  scfa_why_it_stays(why "${dir}" "${dir}/${entry}")
  if(EXISTS "${dir}/${entry}" AND NOT why)
    scfa_move(failed "${dir}/${entry}" "${dir}/${unfinished}")
    scfa_delete(kept "${dir}" "${dir}/${unfinished}" "${dir}/${entry}")
  endif()
endfunction()

# Deletes the notes of the checkouts that are gone.
function(scfa_cache_forget)
  _scfa_cache_notes(needed old unread)
  if(old)
    scfa_cache_dir(dir)
    scfa_delete(kept "${dir}" ${old})
  endif()
endfunction()
