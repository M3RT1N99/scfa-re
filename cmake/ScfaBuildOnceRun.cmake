# The step of scfa_build_once: takes the files of a recipe from the shared cache, or makes them.
# https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaBuildOnce.cmake
#
#   cmake -DRECIPE=<file> -DBUILD=<folder> -DDEPENDENCIES=<folder> [-DSCFA_CACHE_DIR=<folder>] -P ScfaBuildOnceRun.cmake
#
# It starts itself again with -DRUN=ASK or -DRUN=COMMAND for the programs of the recipe: a process of its own can have
# the environment that the recipe names, and what all of them print goes to one place.

# Engine addition: https://github.com/Draiget/scfa-re/issues/641
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaCache.cmake")

set(STEP "${CMAKE_CURRENT_LIST_FILE}")
get_filename_component(CHECKOUT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(FOLDER "${RECIPE}" DIRECTORY)
file(REAL_PATH "${FOLDER}" WORK) # without links, as the programs that run there see it
string(APPEND WORK "/work")
set(RESULT "${FOLDER}/result")
set(LOG "${FOLDER}/log.txt")

# ---- The recipe ----

# What a recipe is made of: the words after one keyword of scfa_build_once. Sets the variable of that name, and runs the
# words as a program when this process is there for that keyword.
function(scfa_recipe keyword)
  set(${keyword} "${ARGN}" PARENT_SCOPE)
  if(NOT keyword STREQUAL "${RUN}")
    return()
  endif()
  # As code, because a list would lose an empty word and split one that has a ";" in it. The code only names the words:
  # whatever is in one, it stays a word.
  set(code "execute_process(COMMAND_ERROR_IS_FATAL ANY COMMAND")
  math(EXPR last "${ARGC} - 1")
  foreach(index RANGE 1 ${last})
    set(word_${index} "${ARGV${index}}")
    foreach(name WORK RESULT JOBS)
      string(REPLACE "<${name}>" "${${name}}" word_${index} "${word_${index}}")
    endforeach()
    string(APPEND code " \"\${word_${index}}\"")
  endforeach()
  cmake_language(EVAL CODE "${code})")
endfunction()

include("${RECIPE}")
if(RUN)
  return()
endif()

# As many jobs as the build was told to run, else one for each processor.
set(JOBS "$ENV{CMAKE_BUILD_PARALLEL_LEVEL}")
if(NOT JOBS)
  cmake_host_system_information(RESULT JOBS QUERY NUMBER_OF_LOGICAL_CORES)
endif()

# Runs the programs that the recipe has after <keyword>, with more options of execute_process, and sets <failed>.
macro(run_recipe failed keyword)
  set(environment "")
  if(ENVIRONMENT)
    set(environment /usr/bin/env -i ${ENVIRONMENT})
    foreach(name TMPDIR DEVELOPER_DIR) # the user's own folder for temporary files, and choice of an Xcode
      if(NOT "$ENV{${name}}" STREQUAL "")
        list(APPEND environment "${name}=$ENV{${name}}")
      endif()
    endforeach()
  endif()
  execute_process(COMMAND ${environment} "${CMAKE_COMMAND}" -DRUN=${keyword} "-DRECIPE=${RECIPE}" -DJOBS=${JOBS}
    -P "${STEP}" RESULT_VARIABLE ${failed} ${ARGN})
endmacro()

# ---- The digest ----

# Sets <out> to a digest of the content of <path>, a file or a folder.
function(content_digest out path)
  if(NOT IS_DIRECTORY "${path}")
    file(SHA256 "${path}" digest)
  else()
    scfa_glob_pattern(pattern "${path}")
    file(GLOB_RECURSE names RELATIVE "${path}" "${pattern}/*")
    # Not what git, Python and the Finder keep there.
    list(FILTER names EXCLUDE REGEX "(^|/)(\\.git|__pycache__|\\.DS_Store)(/|$)")
    set(digests "")
    foreach(name IN LISTS names)
      if(IS_SYMLINK "${path}/${name}" AND (IS_DIRECTORY "${path}/${name}" OR NOT EXISTS "${path}/${name}"))
        file(READ_SYMLINK "${path}/${name}" digest) # behind it is no file to read
      else()
        file(SHA256 "${path}/${name}" digest)
      endif()
      string(APPEND digests "${digest}  ${name}\n")
    endforeach()
    string(SHA256 digest "${digests}")
  endif()
  set(${out} "${digest}" PARENT_SCOPE)
endfunction()

# Sets <out> to a text that differs whenever something differs that decides the result.
function(make_key out)
  file(READ "${RECIPE}" recipe)
  run_recipe(failed ASK OUTPUT_VARIABLE answers ERROR_VARIABLE answers)
  if(failed)
    message(NOTICE "${answers}")
    message(FATAL_ERROR "${TITLE}: failed, because a program did not answer")
  endif()
  cmake_host_system_information(RESULT system QUERY OS_NAME OS_RELEASE OS_VERSION OS_PLATFORM)
  set(key "${recipe}\n# The answers\n${answers}\n# The system\n${system}\n\n")
  string(APPEND key "# The content of the inputs and of the step\n")
  foreach(input IN LISTS INPUTS ITEMS "${STEP}")
    content_digest(digest "${input}")
    string(APPEND key "${digest}  \"${input}\"\n")
  endforeach()
  foreach(place BUILD DEPENDENCIES CHECKOUT) # the inner folders first
    foreach(end "/" "\"")
      string(REPLACE "${${place}}${end}" "<${place}>${end}" key "${key}")
    endforeach()
  endforeach()
  set(${out} "${key}" PARENT_SCOPE)
endfunction()

# ---- The result ----

# Gives the result to the other checkouts as <entry>, or says why it is not for them.
function(share_result entry)
  scfa_glob_pattern(pattern "${RESULT}")
  file(GLOB_RECURSE names RELATIVE "${RESULT}" "${pattern}/*")
  foreach(name IN LISTS names)
    file(READ "${RESULT}/${name}" content)
    foreach(place "${BUILD}" "${DEPENDENCIES}" "${CHECKOUT}")
      file(REAL_PATH "${place}" real) # a program can have asked the system where it runs
      foreach(path "${place}" "${real}")
        string(FIND "${content}" "${path}/" at)
        if(NOT at EQUAL -1)
          message(STATUS "${TITLE}: not shared, because ${name} holds the path ${path}")
          return()
        endif()
      endforeach()
    endforeach()
  endforeach()
  file(GLOB names RELATIVE "${RESULT}" "${pattern}/*")
  scfa_cache_store("${entry}" "${RESULT}" ${names})
endfunction()

make_key(key)
string(SHA256 digest "${key}")
string(SUBSTRING "${digest}" 0 32 digest)
set(entry "built/${NAME}-${digest}")
scfa_cache_use("${NAME}" "${entry}")

# Files that are already the right ones stay as they are, and with them all that was made of them.
set(have "")
if(EXISTS "${FOLDER}/key.txt")
  file(READ "${FOLDER}/key.txt" have)
endif()
foreach(file IN LISTS FILES)
  if(NOT EXISTS "${RESULT}/${file}")
    set(have "")
  endif()
endforeach()
if(have STREQUAL key)
  return()
endif()

file(REMOVE_RECURSE "${FOLDER}/key.txt" "${LOG}" "${WORK}" "${RESULT}")
scfa_cache_lock("${entry}")
scfa_cache_fetch(found "${entry}" "${RESULT}")
if(found)
  message(STATUS "${TITLE}: taken from the shared cache")
else()
  file(REMOVE_RECURSE "${RESULT}") # what a damaged entry left
  file(MAKE_DIRECTORY "${WORK}" "${RESULT}")
  string(TIMESTAMP start "%s")
  run_recipe(failed COMMAND WORKING_DIRECTORY "${WORK}" OUTPUT_FILE "${LOG}" ERROR_FILE "${LOG}")
  string(TIMESTAMP end "%s")
  set(why "")
  foreach(file IN LISTS FILES)
    if(NOT failed AND NOT EXISTS "${RESULT}/${file}")
      set(failed ON)
      set(why ", because the commands made no ${file}")
    endif()
  endforeach()
  if(failed)
    file(SIZE "${LOG}" size)
    set(start 0)
    if(size GREATER 5000)
      math(EXPR start "${size} - 5000")
    endif()
    file(READ "${LOG}" text OFFSET ${start})
    message(NOTICE "${text}\nAll that the commands printed is in ${LOG}")
    message(FATAL_ERROR "${TITLE}: failed${why}")
  endif()
  math(EXPR seconds "${end} - ${start}")
  message(STATUS "${TITLE}: made in ${seconds} s")
  make_key(after)
  if(after STREQUAL key)
    share_result("${entry}")
  else()
    message(STATUS "${TITLE}: not shared, because its sources changed while it was made")
  endif()
  file(REMOVE_RECURSE "${WORK}")
endif()
scfa_cache_unlock("${entry}")
file(WRITE "${FOLDER}/key.txt" "${key}")
