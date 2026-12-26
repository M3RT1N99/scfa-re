# Locks between processes, each on a file that is there for nothing else. The system gives a lock back when the process
# that has it ends, however it ends.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE) # as the program that _scfa_no_locks starts
  file(LOCK "${CMAKE_ARGV4}" GUARD PROCESS RESULT_VARIABLE failed)
  if(failed)
    message("${failed}")
  endif()
  return()
endif()
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaDelete.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaWriteFile.cmake")

# Sets <why> to why Windows has no locks in <folder>, which is there and can be written, with the remedy; to "" when it
# has. \\wsl.localhost has none, for one. With a TIMEOUT, CMake asks such a file system again and again, without an end
# and with a whole processor core (LockWithTimeout in
# https://gitlab.kitware.com/cmake/cmake/-/blob/v4.5.0/Source/cmFileLockWin32.cxx#L69-107), and without one it says so.
# But without one it also waits for whoever has the lock, so the question is about a file that nobody else knows. Another
# process asks: after a failure CMake keeps the file open until it ends, and Windows deletes no open file.
function(_scfa_no_locks why folder)
  get_property(known GLOBAL PROPERTY "SCFA_LOCKS_IN_${folder}") # "asked:" and the reason, once for each folder
  if(NOT known)
    foreach(attempt RANGE 2) # a virus scanner can have a new file for a moment
      string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef name)
      set(probe "${folder}/scfa-lock-${name}")
      scfa_made("${probe}")
      execute_process(COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" -- "${probe}"
        RESULT_VARIABLE status ERROR_VARIABLE failed)
      scfa_delete(kept "${folder}" "${probe}")
      string(REGEX REPLACE "[ \r\n]+" " " failed "${failed}")
      string(STRIP "${failed}" failed)
      if(status EQUAL 0 AND failed STREQUAL "")
        break()
      endif()
    endforeach()
    set(text "")
    if(NOT status EQUAL 0)
      set(text "a folder where no lock can be made, ${folder}: ${failed} (${status}). Look whether you can write there")
    elseif(NOT failed STREQUAL "")
      set(text "a disk without locks: Windows has none on that of ${folder} (${failed}), so two commands could write into \
one folder at once. Run the command in the system that this disk belongs to, for a folder of WSL in a terminal \
of its Linux, or clone the repository on a disk of Windows")
    endif()
    set(known "asked:${text}")
    set_property(GLOBAL PROPERTY "SCFA_LOCKS_IN_${folder}" "${known}")
  endif()
  string(REGEX REPLACE "^asked:" "" text "${known}")
  set(${why} "${text}" PARENT_SCOPE)
endfunction()

# Sets <why> to what keeps this user from having the lock <file>, with the remedy, as after a command with sudo; to ""
# when nothing does. file(LOCK) would end the script then, and only say "creation failed", or never end.
function(scfa_lock_closed why file)
  set(${why} "" PARENT_SCOPE)
  set(place "${file}")
  if(EXISTS "${place}")
    file(REAL_PATH "${place}" place) # it can be a link to another disk
  endif()
  while(NOT EXISTS "${place}") # file(LOCK) makes the file and its folders
    get_filename_component(place "${place}" DIRECTORY)
  endwhile()
  if(CMAKE_HOST_WIN32) # its answer also says when nothing can be written there
    if(NOT IS_DIRECTORY "${place}")
      get_filename_component(place "${place}" DIRECTORY)
    endif()
    _scfa_no_locks(text "${place}")
    set(${why} "${text}" PARENT_SCOPE)
    return()
  endif()
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    set(closed 1)
    if(IS_WRITABLE "${place}")
      set(closed 0)
    endif()
  else()
    execute_process(COMMAND test -w "${place}" RESULT_VARIABLE closed ERROR_QUIET)
  endif()
  if(closed EQUAL 1)
    set(${why} "another user, who owns ${place}, as after a command with sudo. To repair that: \
sudo chown -R \"$(id -un)\" '${place}'" PARENT_SCOPE)
  endif()
endfunction()

# Deletes the words beside the lock <file>. Who has a lock may write and delete them, so that is their proof.
function(_scfa_forget_holder file)
  get_filename_component(folder "${file}" DIRECTORY)
  scfa_made("${file}.holder")
  scfa_delete(kept "${folder}" "${file}.holder")
endfunction()

# Deletes the lock <file>, which nobody has and nobody can wait for.
function(scfa_delete_lock file)
  get_filename_component(folder "${file}" DIRECTORY)
  _scfa_forget_holder("${file}")
  scfa_delete(kept "${folder}" "${file}") # a lock is an empty file
endfunction()

# Notes that this process has the lock <file>, and for those who wait <who> that is. The words are in a file beside it,
# because the process would lose the lock when it closes the locked file.
function(_scfa_have_lock file who)
  _scfa_forget_holder("${file}") # of the last one, in case the new words cannot be written
  scfa_write_file(failed "${file}.holder" "${who}")
  set_property(GLOBAL APPEND PROPERTY SCFA_LOCKS "${file}")
endfunction()

# Sets <out> to the words of the other process that has the lock <file>, never to "": it may be writing them just now.
function(_scfa_lock_words out file)
  # Not file(READ), which ends this process when the other one deletes the file or keeps it closed.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${file}.holder" OUTPUT_VARIABLE words ERROR_QUIET)
  if(words STREQUAL "")
    set(words "another process")
  endif()
  set(${out} "${words}" PARENT_SCOPE)
endfunction()

# Takes the lock <file> and sets <holder> to "", or else to the words of the process that has it. <who> are the words
# for this one. A lock that this process has already stays so.
function(scfa_try_lock holder file who)
  set(${holder} "" PARENT_SCOPE)
  get_property(locks GLOBAL PROPERTY SCFA_LOCKS)
  if(file IN_LIST locks)
    return()
  endif()
  scfa_lock_closed(why "${file}")
  if(why)
    set(${holder} "${why}" PARENT_SCOPE)
    return()
  endif()
  file(LOCK "${file}" GUARD PROCESS RESULT_VARIABLE busy TIMEOUT 0)
  if(busy)
    _scfa_lock_words(words "${file}")
    set(${holder} "${words}" PARENT_SCOPE)
  else()
    _scfa_have_lock("${file}" "${who}")
  endif()
endfunction()

# Sets <holder> like scfa_try_lock, but takes no lock and leaves no file behind.
function(scfa_lock_holder holder file)
  set(${holder} "" PARENT_SCOPE)
  get_property(locks GLOBAL PROPERTY SCFA_LOCKS)
  if(file IN_LIST locks OR NOT EXISTS "${file}")
    return()
  endif()
  scfa_lock_closed(why "${file}")
  if(why)
    set(${holder} "${why}" PARENT_SCOPE)
    return()
  endif()
  file(LOCK "${file}" GUARD PROCESS RESULT_VARIABLE held TIMEOUT 0)
  if(held)
    _scfa_lock_words(words "${file}")
    set(${holder} "${words}" PARENT_SCOPE)
  else()
    file(LOCK "${file}" RELEASE)
  endif()
endfunction()

# Takes the lock <file> as soon as the other process gives it back, however long that is.
function(scfa_wait_for_lock file who)
  scfa_lock_closed(why "${file}")
  if(why)
    message(FATAL_ERROR "${file} is locked by ${why}.")
  endif()
  file(LOCK "${file}" GUARD PROCESS)
  _scfa_have_lock("${file}" "${who}")
endfunction()

# Gives back the locks <files>... that this process has, without arguments every one.
function(scfa_release_locks)
  get_property(locks GLOBAL PROPERTY SCFA_LOCKS)
  set(files ${ARGV})
  if(NOT files)
    set(files ${locks})
  endif()
  foreach(file IN LISTS files)
    if(file IN_LIST locks)
      _scfa_forget_holder("${file}")
      file(LOCK "${file}" RELEASE)
      list(REMOVE_ITEM locks "${file}")
    endif()
  endforeach()
  set_property(GLOBAL PROPERTY SCFA_LOCKS "${locks}")
endfunction()
