# scfa_write_file(<failed> <file> <text>) gives <file> this text and sets <failed> to 0, or it leaves the file as it is
# and sets <failed> to something else. Nobody ever reads half of the text.
#
# For files that a build can do without. file(WRITE) ends the process that cannot open the file, and of a full disk it
# says nothing: the file is empty then. So another process writes, with this file as its script, and reads it again.

# Engine addition: https://github.com/Draiget/scfa-re/issues/641
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  function(scfa_write_file failed file text)
    execute_process(COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" -- "${file}" "${text}"
      RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    set(${failed} "${result}" PARENT_SCOPE)
  endfunction()

  # Sets <out> to the text of <file>, which another process may replace at this moment, and to "" when it cannot be read.
  # Windows refuses a file that is just being replaced, and file(READ) would end this process then.
  function(scfa_read_file out file)
    if(NOT CMAKE_HOST_WIN32)
      file(READ "${file}" text)
      set(${out} "${text}" PARENT_SCOPE)
      return()
    endif()
    foreach(attempt RANGE 20)
      execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${file}"
        RESULT_VARIABLE failed OUTPUT_VARIABLE text ERROR_QUIET ENCODING UTF-8)
      if(failed EQUAL 0 AND NOT text STREQUAL "") # a file that goes away while it is read reads as empty
        string(REPLACE "\r\n" "\n" text "${text}")
        set(${out} "${text}" PARENT_SCOPE)
        return()
      endif()
    endforeach()
    set(${out} "" PARENT_SCOPE)
  endfunction()
  return()
endif()

set(file "${CMAKE_ARGV4}")
set(text "${CMAKE_ARGV5}")
string(RANDOM LENGTH 8 random)
string(REGEX REPLACE "[^/]+$" ".\\0.${random}" made "${file}")
file(WRITE "${made}" "${text}")
file(READ "${made}" have)
if(NOT have STREQUAL text)
  file(REMOVE "${made}")
  message(FATAL_ERROR "The disk of ${file} is full")
endif()
file(RENAME "${made}" "${file}")
