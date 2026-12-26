# A server that accepts a connection and then says nothing would hold a download for good, and with it the lock of its
# entry in the shared cache, for which other checkouts wait. So each call to a server ends after a long silence. This is
# no limit on its duration: a slow one goes on for as long as anything arrives.
#
#   file(DOWNLOAD "${url}" ... INACTIVITY_TIMEOUT ${SCFA_SILENCE} STATUS status)
#   scfa_download_error(text "${status}")
#   scfa_passes(passes "${status}" "${log}")
#   scfa_git_passes(passes "${error}")
#   execute_process(COMMAND git ${SCFA_GIT_SILENCE} fetch ...)
#
# tests/launch/ScriptRules.cpp fails when a call goes without it, and when anything else gets a limit.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# In seconds. Only tests/launch/programs.cmake sets it to less.
if(NOT DEFINED SCFA_SILENCE)
  set(SCFA_SILENCE 300)
endif()
# Less than a byte in a second, over that time. For these calls only; nobody's configuration of git changes.
set(SCFA_GIT_SILENCE -c http.lowSpeedLimit=1 -c http.lowSpeedTime=${SCFA_SILENCE})

# Sets <out> to what went wrong, from the STATUS of file(DOWNLOAD).
function(scfa_download_error out status)
  list(GET status 0 number)
  list(GET status 1 text)
  if(number EQUAL 28) # curl's "Timeout was reached", and nothing here has another one
    set(text "the server sent nothing for ${SCFA_SILENCE} seconds")
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# How long to wait before each further try of a call that a server refused for the moment, in seconds: what curl's
# `--retry 5` waits. No limit on the call itself.
if(NOT DEFINED SCFA_WAITS)
  set(SCFA_WAITS 1 2 4 8 16)
endif()

# The answers after which another try can succeed: those that curl's `--retry` repeats,
# https://curl.se/docs/manpage.html#--retry
set(SCFA_PASSING_ANSWERS "408|429|500|502|503|504|522|524")

# Sets <out> to whether another try can succeed where this one did not, from the STATUS and the LOG of file(DOWNLOAD):
# the server refused for the moment, or the connection broke. A file that is not there is not there the next time, and
# neither is a server without an address: whoever has no network is told so at once.
function(scfa_passes out status log)
  set(${out} OFF PARENT_SCOPE)
  list(GET status 0 number)
  string(REGEX MATCHALL "\nHTTP/[0-9.]+ [0-9]+" answers "\n${log}") # one for each redirect and proxy, the last one counts
  list(POP_BACK answers last)
  if(last MATCHES " [45][0-9][0-9]$")
    if(last MATCHES " (${SCFA_PASSING_ANSWERS})$")
      set(${out} ON PARENT_SCOPE)
    endif()
  elseif(number MATCHES "^(18|28|52|55|56|92)$") # half a file, silence, no answer, not sent, not received, HTTP/2 broke
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()

# The same from what git writes when a fetch fails.
function(scfa_git_passes out error)
  set(${out} OFF PARENT_SCOPE)
  if(error MATCHES "returned error: ([0-9]+)")
    if(CMAKE_MATCH_1 MATCHES "^(${SCFA_PASSING_ANSWERS})$")
      set(${out} ON PARENT_SCOPE)
    endif()
  elseif(error MATCHES "RPC failed|early EOF|hung up unexpectedly|reset by peer|timed out")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()
