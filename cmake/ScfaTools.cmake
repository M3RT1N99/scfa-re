# Added in our engine implementation (https://github.com/Draiget/scfa-re/issues/610): reads the versions of the tools,
# libraries and images, which stand in cmake/settings/tools.cmake and nowhere else.
#
# The build and the commands include this file and ask with scfa_tool_of, or with scfa_library_of for a library. Scripts
# run it:
#
#   cmake "-DTOOL=LINUX llvm RELEASE" -P cmake/ScfaTools.cmake             prints one value
#   cmake -DOUTPUTS=<file> [-DCOMMIT=<commit>] -P cmake/ScfaTools.cmake    for .github/actions/tools: writes every
#                                                                          RELEASE as <system>-<name>=<value>
#   cmake "-DPACKAGES=ninja numpy" -DREQUIREMENTS=<file> -P cmake/ScfaTools.cmake    for pip, with this system's digests

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# Sets <names> to the rows of <text>, a tools.cmake, as "<SYSTEM> <name>", and <out>_<SYSTEM>_<name>_<KEY> to each value.
# A library's system is LIBRARY, that of a server's image IMAGE.
#
# GUARDED(security): the file is read as text and never included.
#   Why: Replay check and Nightly release take the versions of the commit that they build, with rights that the commit's
#     author does not have. An included file runs whatever is in it.
#   Guard: ToolRules.NobodyRunsTheFile in https://github.com/Draiget/scfa-re/blob/master/tests/launch/ToolRules.cpp
function(scfa_read_tools text names out) # OF_ANOTHER_COMMIT behind them: a word that this commit does not know is passed over
  string(REGEX REPLACE "\n *#[^\n]*" "" text "\n${text}") # a comment between the words of a row too
  # And one behind a word, as CMake reads it: else it would belong to the address or digest before it.
  string(REGEX REPLACE "(\n([^\"\n#]|\"[^\"\n]*\")*[^ \n#]) +#[^\n]*" "\\1" text "${text}")
  string(REPLACE ";" "," text "${text}")
  string(REGEX REPLACE "\nscfa_library\\(" "\nscfa_tool(LIBRARY " text "${text}")
  string(REGEX REPLACE "\nscfa_image\\(" "\nscfa_tool(IMAGE " text "${text}")
  string(REGEX MATCHALL "(^|\n)scfa_tool\\([^\n]+(\n  [A-Z0-9]+ [^\n]+)*" rows "${text}")
  set(several SHA256 URL MIRROR FOLDER FILE PATCH JUDGED) # words that a row can have more than once
  set(all "")
  foreach(row IN LISTS rows)
    if(NOT row MATCHES "scfa_tool\\(([A-Z]+) ([A-Za-z0-9-]+) (RELEASE [^\n]+.*)\\)[ \n]*$")
      message(FATAL_ERROR "cmake/settings/tools.cmake: not `scfa_tool(<SYSTEM> <name> RELEASE <value>`:${row}")
    endif()
    set(name "${CMAKE_MATCH_1} ${CMAKE_MATCH_2}")
    set(place "${out}_${CMAKE_MATCH_1}_${CMAKE_MATCH_2}")
    string(REGEX REPLACE "\n *" ";" words "${CMAKE_MATCH_3}")
    foreach(key IN LISTS several)
      set(all_${key} "")
    endforeach()
    foreach(word IN LISTS words)
      string(REGEX MATCH "^([A-Z0-9]+) \"?([^\"]*)" _ "${word}")
      set(key "${CMAKE_MATCH_1}")
      set(value "${CMAKE_MATCH_2}")
      if(key STREQUAL "JUDGED") # an id, then a text in quotes
        string(REGEX REPLACE "^JUDGED +|\"" "" value "${word}")
      endif()
      if(key IN_LIST several)
        list(APPEND all_${key} "${value}")
      elseif(key MATCHES "^(RELEASE|NEWEST|HELD|PACKAGE|SIGNED|UNCHECKED|UNASKED|LICENSE|FOR|SUBMODULE|COMMIT|TAG|FREE|PROOF|NOTES)$")
        set("${place}_${key}" "${value}" PARENT_SCOPE)
      elseif(NOT "${ARGN}" STREQUAL "OF_ANOTHER_COMMIT")
        message(FATAL_ERROR "cmake/settings/tools.cmake, ${name}: no such word as in `${word}`")
      endif()
    endforeach()
    foreach(key IN LISTS several)
      set("${place}_${key}" "${all_${key}}" PARENT_SCOPE)
    endforeach()
    list(APPEND all "${name}")
  endforeach()
  set(${names} "${all}" PARENT_SCOPE)
endfunction()

# Reads the file once in a run of CMake, into the properties SCFA_TOOL_<SYSTEM>_<name>_<KEY>, and into
# SCFA_LIBRARY_OF_<folder> the library that each folder of dependencies/ belongs to.
function(_scfa_load_tools)
  set(file "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/settings/tools.cmake")
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
  endif()
  get_property(names GLOBAL PROPERTY SCFA_TOOL_NAMES)
  if(names)
    return()
  endif()
  file(READ "${file}" text)
  scfa_read_tools("${text}" names tool)
  foreach(name IN LISTS names)
    string(REPLACE " " "_" place "${name}")
    foreach(key IN ITEMS RELEASE NEWEST HELD PACKAGE SIGNED UNCHECKED UNASKED LICENSE FOR SUBMODULE COMMIT TAG FREE PROOF NOTES SHA256
        URL MIRROR FOLDER FILE PATCH)
      set_property(GLOBAL PROPERTY "SCFA_TOOL_${place}_${key}" "${tool_${place}_${key}}")
    endforeach()
    if(name MATCHES "^LIBRARY (.*)$")
      set(library "${CMAKE_MATCH_1}")
      set_property(GLOBAL PROPERTY "SCFA_LIBRARY_OF_${library}" "${library}")
      get_filename_component(folder "${tool_${place}_SUBMODULE}" NAME)
      set_property(GLOBAL PROPERTY "SCFA_LIBRARY_OF_${folder}" "${library}")
      foreach(url IN LISTS tool_${place}_URL)
        if(url MATCHES "^([^ ]+) ")
          set_property(GLOBAL PROPERTY "SCFA_LIBRARY_OF_${CMAKE_MATCH_1}" "${library}")
        endif()
      endforeach()
    endif()
  endforeach()
  set_property(GLOBAL PROPERTY SCFA_TOOL_NAMES "${names}")
endfunction()

# Sets <out> to the <key> of a row, SHA256 with the platform behind it: scfa_tool_of(version WINDOWS llvm RELEASE),
# scfa_tool_of(sum ALL ninja SHA256 linux-x64). Stops when there is none, so that a misspelt name is no empty version.
function(scfa_tool_of out system name key)
  _scfa_load_tools()
  get_property(value GLOBAL PROPERTY "SCFA_TOOL_${system}_${name}_${key}")
  if(ARGC EQUAL 5)
    list(FILTER value INCLUDE REGEX "^${ARGV4} ")
    string(REGEX REPLACE "^[^ ]+ " "" value "${value}")
  endif()
  if(value STREQUAL "")
    message(FATAL_ERROR "cmake/settings/tools.cmake has no ${key} ${ARGN} for ${system} ${name}")
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# What fetches the library whose place is dependencies/<folder>, from its row; of a submodule, which git fetches, only the
# release and the patches. Sets
#   <out>_RELEASE   its release
#   <out>_URLS      its address, then those of the same file elsewhere
#   <out>_SHA256    the digest of the archive
#   <out>_FILE      the archive's name in the cache
#   <out>_FOLDER    the folder inside the archive, or ""
#   <out>_PATCHES   the files of dependencies/patches, in their order
function(scfa_library_of out folder)
  _scfa_load_tools()
  get_property(library GLOBAL PROPERTY "SCFA_LIBRARY_OF_${folder}")
  if(NOT library)
    message(FATAL_ERROR "cmake/settings/tools.cmake has no library ${folder}")
  endif()
  foreach(key IN ITEMS RELEASE URL MIRROR SHA256 FILE FOLDER PATCH)
    get_property(${key} GLOBAL PROPERTY "SCFA_TOOL_LIBRARY_${library}_${key}")
  endforeach()
  string(SUBSTRING "${RELEASE}" 0 8 short)
  foreach(key IN ITEMS URL MIRROR SHA256 FILE FOLDER)
    set(own "")
    foreach(value IN LISTS ${key})
      # A library with one download names no folder; SHA256 always has a word before the digest.
      if(value MATCHES "^([^ ]+) (.+)$")
        if(CMAKE_MATCH_1 STREQUAL folder OR (key STREQUAL "SHA256" AND CMAKE_MATCH_1 STREQUAL "any"))
          list(APPEND own "${CMAKE_MATCH_2}")
        endif()
      else()
        list(APPEND own "${value}")
      endif()
    endforeach()
    string(REPLACE "<release>" "${RELEASE}" own "${own}")
    string(REPLACE "<short>" "${short}" own "${own}")
    set(${key} "${own}")
  endforeach()
  get_property(submodule GLOBAL PROPERTY "SCFA_TOOL_LIBRARY_${library}_SUBMODULE")
  if(NOT submodule AND (URL STREQUAL "" OR NOT SHA256 MATCHES "^[0-9a-f]+$"))
    message(FATAL_ERROR "cmake/settings/tools.cmake, LIBRARY ${library}: no URL or no SHA256 for ${folder}")
  endif()
  if(FILE STREQUAL "")
    get_filename_component(FILE "${URL}" NAME)
  endif()
  list(TRANSFORM PATCH APPEND ".patch")
  set(${out}_RELEASE "${RELEASE}" PARENT_SCOPE)
  set(${out}_URLS "${URL};${MIRROR}" PARENT_SCOPE)
  if(MIRROR STREQUAL "")
    set(${out}_URLS "${URL}" PARENT_SCOPE)
  endif()
  set(${out}_SHA256 "${SHA256}" PARENT_SCOPE)
  set(${out}_FILE "${FILE}" PARENT_SCOPE)
  set(${out}_FOLDER "${FOLDER}" PARENT_SCOPE)
  set(${out}_PATCHES "${PATCH}" PARENT_SCOPE)
endfunction()

# Sets <number> to the numbers of the version <found>, and <early> to ON when it is a state before that release, as
# 5.2.0-rc1 or 6.0.0git are.
function(_scfa_version_parts number early found)
  string(REGEX MATCH "^[0-9]+([.][0-9]+)*" numbers "${found}")
  set(${number} "${numbers}" PARENT_SCOPE)
  set(${early} OFF PARENT_SCOPE)
  if(found MATCHES "^[0-9.]+-?(alpha|beta|rc|git|svn|dev|trunk)")
    set(${early} ON PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to the version in <banner>, which a clang prints for --version, with what marks a state before a release.
function(scfa_clang_version out banner)
  string(REGEX MATCH "clang version ([0-9]+[.][0-9]+[.][0-9]+(-?(alpha|beta|rc|git|svn|dev|trunk)[0-9]*)?)" _ "${banner}")
  set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

# Sets <out> to what is wrong with <found>, the version that this computer has of a row's tool: "" from its RELEASE on, with
# no upper end. <what> names the tool for people, <install> the command that brings it.
#
# GUARDED(design): a version is only ever a minimum.
#   Why: https://github.com/Draiget/scfa-re/blob/master/docs/rules/a-version-is-a-minimum.md
#   Guard: ToolRules.AVersionIsOnlyAMinimum in https://github.com/Draiget/scfa-re/blob/master/tests/launch/ToolRules.cpp
function(scfa_too_old out system name found what install)
  scfa_tool_of(release ${system} ${name} RELEASE)
  _scfa_version_parts(number early "${found}")
  set(${out} "" PARENT_SCOPE)
  if(found STREQUAL "")
    set(${out} "${what} ${release} or newer, and none is here. To install it:\n  ${install}" PARENT_SCOPE)
  elseif(number VERSION_LESS release OR (early AND NOT number VERSION_GREATER release))
    set(${out} "${what} ${release} or newer, and this one is ${found}. To install it:\n  ${install}" PARENT_SCOPE)
  endif()
endfunction()

# The same for <python>, the program that is to run a script of the project; also when it does not start.
function(scfa_python_lacks out python install)
  get_property(known GLOBAL PROPERTY "SCFA_VERSION_OF_${python}" SET)
  if(NOT known) # a command can ask for each script that it starts
    execute_process(COMMAND "${python}" -c "import platform; print(platform.python_version())"
      OUTPUT_VARIABLE found ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    set_property(GLOBAL PROPERTY "SCFA_VERSION_OF_${python}" "${found}")
  endif()
  get_property(found GLOBAL PROPERTY "SCFA_VERSION_OF_${python}")
  scfa_too_old(wrong ALL python "${found}" "Python" "${install}")
  set(${out} "${wrong}" PARENT_SCOPE)
endfunction()

# Stops the build for a tool that is too old, and a package with the version of a release (`scfa package` with
# --version, which sets SCFA_EXPECT_VERSION, or of a release's commit, which sets SCFA_TOOLS_OF_RELEASE) for each other
# one than RELEASE: all its players get what was played before. For another one
# in any other build it leaves a line for `scfa health`, in the list SCFA_OTHER_THAN_RELEASED, a property.
function(scfa_at_least system name found what install)
  set(as_released "${SCFA_TOOLS_OF_RELEASE}${SCFA_EXPECT_VERSION}") # read in each build, else CMake calls them unused
  scfa_too_old(wrong ${system} ${name} "${found}" "${what}" "${install}")
  if(wrong)
    message(FATAL_ERROR "The build needs ${wrong}")
  endif()
  scfa_tool_of(release ${system} ${name} RELEASE)
  _scfa_version_parts(number early "${found}")
  if(early OR number VERSION_LESS release OR number VERSION_GREATER release)
    if(as_released)
      message(FATAL_ERROR "A package with the version of a release is made with ${what} ${release}, and this one is "
        "${found}. To install it:\n  ${install}")
    endif()
    set_property(GLOBAL APPEND PROPERTY SCFA_OTHER_THAN_RELEASED
      "${what} ${found}. The released game is built with ${release}, and both are right")
  endif()
endfunction()

# Sets <out> to the first of the folders <...> whose tool is new enough, else to the first of them, so that its version can
# be named, or to "" without any. The function <reader> sets its first argument to the version in the folder that is its
# second.
function(scfa_first_new_enough out system name reader)
  set(first "")
  foreach(folder IN LISTS ARGN)
    if(first STREQUAL "")
      set(first "${folder}")
    endif()
    cmake_language(CALL "${reader}" version "${folder}")
    scfa_too_old(wrong ${system} ${name} "${version}" "" "")
    if(NOT wrong)
      set(first "${folder}")
      break()
    endif()
  endforeach()
  set(${out} "${first}" PARENT_SCOPE)
endfunction()

# Sets <out> to what is wrong with the Ninja <program>, or to "". <install> is as for scfa_too_old.
function(scfa_ninja_too_old out program install)
  execute_process(COMMAND "${program}" --version OUTPUT_VARIABLE version ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE _)
  scfa_too_old(wrong ALL ninja "${version}" "Ninja" "${install}")
  set(${out} "${wrong}" PARENT_SCOPE)
endfunction()

# Whether <value> can go into an address, a cache's name and a container's: a version, or an image with its digest.
function(_scfa_is_plain out value)
  string(REGEX MATCH "^([A-Za-z0-9.-]+|(ubuntu|redis):[0-9.]+@sha256:[0-9a-f]+)$" plain "${value}")
  if(plain STREQUAL "")
    set(${out} FALSE PARENT_SCOPE)
  else()
    set(${out} TRUE PARENT_SCOPE)
  endif()
endfunction()

# Plants what the author of a commit could write in place of a version. Runs before each reading for a workflow.
function(_scfa_prove_plain)
  foreach(bad IN ITEMS "1.2/../../x" "1.2 -x" "$(id)" "`id`" "1.2\nllvm=9" "ubuntu:22.04" "redis:7" "somebody/image@sha256:0a" "1.2'" "%0A" "")
    _scfa_is_plain(plain "${bad}")
    if(plain)
      message(FATAL_ERROR "cmake/ScfaTools.cmake takes `${bad}` for a version")
    endif()
  endforeach()
endfunction()

# Writes what pip installs: each of <packages> in its version, with the digest of its file for this system.
function(scfa_tools_for_pip file packages)
  string(TOLOWER "${CMAKE_HOST_SYSTEM_NAME}" system)
  string(REPLACE "darwin" "macos" system "${system}")
  set(arch x64)
  if(system STREQUAL "macos")
    set(arch arm64)
  endif()
  set(lines "")
  string(REGEX MATCHALL "[^ ]+" packages "${packages}")
  foreach(name IN LISTS packages)
    scfa_tool_of(release ALL "${name}" RELEASE)
    scfa_tool_of(digest ALL "${name}" SHA256 "pypi-${system}-${arch}")
    string(APPEND lines "${name}==${release} --hash=sha256:${digest}\n")
  endforeach()
  file(WRITE "${file}" "${lines}")
endfunction()

# Sets <out> to this file's rows in <commit>, "" when it has no such file yet. Anything else that gives no text stops: the
# versions of another commit would be taken for its own.
function(_scfa_rows_of_commit out git commit)
  include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ScfaGitVariables.cmake")
  set(file cmake/settings/tools.cmake)
  execute_process(COMMAND "${git}" ls-tree --full-tree --name-only "${commit}" -- "${file}" OUTPUT_VARIABLE there
    COMMAND_ERROR_IS_FATAL ANY)
  set(text "")
  if(there)
    execute_process(COMMAND "${git}" show "${commit}:${file}" OUTPUT_VARIABLE text COMMAND_ERROR_IS_FATAL ANY)
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# For a workflow: every RELEASE as an output, of <commit> when one is given. One from before the file gets this one's.
function(_scfa_tools_for_workflow file commit)
  _scfa_prove_plain()
  file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/settings/tools.cmake" text)
  if(commit)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ScfaGitVariables.cmake")
    find_program(git git REQUIRED)
    if(NOT commit MATCHES "^[0-9a-f]+$")
      message(FATAL_ERROR "Not a commit: ${commit}")
    endif()
    execute_process(COMMAND "${git}" cat-file -e "${commit}^{commit}" RESULT_VARIABLE missing ERROR_QUIET)
    if(missing)
      execute_process(COMMAND "${git}" fetch --quiet --depth=1 origin "${commit}" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    _scfa_rows_of_commit(theirs "${git}" "${commit}")
    if(theirs)
      set(text "${theirs}")
    endif()
  endif()
  _scfa_workflow_outputs(outputs "${text}")
  file(TO_CMAKE_PATH "${file}" file)
  file(APPEND "${file}" "${outputs}")
  message("${outputs}")
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND DEFINED ENV{GITHUB_ACTIONS})
    scfa_tool_of(sdk MACOS sdk RELEASE) # of this commit: an older one has no such row
    _scfa_choose_xcode("${sdk}")
  endif()
endfunction()

# Sets <out> to the lines of outputs for <text>, the file of any commit: an open pull request can be of a time with other
# words in its rows, and each workflow of master reads it.
function(_scfa_workflow_outputs out text)
  scfa_read_tools("${text}" names tool OF_ANOTHER_COMMIT)
  set(outputs "")
  list(FILTER names EXCLUDE REGEX "^(LIBRARY|IMAGE) ") # no workflow takes one of these
  foreach(name IN LISTS names)
    string(REPLACE " " "_" place "${name}")
    set(value "${tool_${place}_RELEASE}")
    # They go into addresses, names of caches and of containers.
    _scfa_is_plain(plain "${value}")
    if(NOT plain)
      message(FATAL_ERROR "cmake/settings/tools.cmake, ${name}: `${value}` is neither a plain version nor an image "
        "with its digest")
    endif()
    string(REGEX REPLACE "^ALL " "" name "${name}")
    string(REPLACE " " "-" name "${name}")
    string(TOLOWER "${name}" name)
    string(APPEND outputs "${name}=${value}\n")
  endforeach()
  if(NOT "${tool_WINDOWS_llvm_SHA256}" MATCHES "zst-windows-x64 ([0-9a-f]+)")
    string(REGEX MATCH "windows-x64 ([0-9a-f]+)" _ "${tool_WINDOWS_llvm_SHA256}") # a row from before the second archive
  endif()
  set(windows_llvm "${CMAKE_MATCH_1}")
  string(REGEX MATCH "linux-x64 ([0-9a-f]+)" _ "${tool_ANDROID_ndk_SHA256}")
  set(android_ndk "${CMAKE_MATCH_1}")
  foreach(digest IN ITEMS windows_llvm android_ndk)
    string(LENGTH "${${digest}}" length)
    if(NOT length EQUAL 64) # empty, it would go into the steps as if there were nothing to compare
      message(FATAL_ERROR "cmake/settings/tools.cmake of this commit has no digest for ${digest}")
    endif()
    string(REPLACE "_" "-" name "${digest}")
    string(APPEND outputs "${name}-sha256=${${digest}}\n")
  endforeach()
  set(${out} "${outputs}" PARENT_SCOPE)
endfunction()

# The image of a Mac has several, and the active one changes with the image: the steps after this one get that with the SDK
# of RELEASE, which a release is built with too, else the newest with a newer one.
function(_scfa_choose_xcode version)
  include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ScfaXcode.cmake")
  scfa_find_xcode(folder others "${version}" RELEASED)
  if(NOT folder)
    scfa_find_xcode(folder others "${version}")
  endif()
  if(NOT folder)
    message(FATAL_ERROR "No Xcode here has the macOS SDK ${version}: ${others}")
  endif()
  execute_process(COMMAND sudo xcode-select --switch "${folder}" COMMAND_ERROR_IS_FATAL ANY)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  if(OUTPUTS)
    _scfa_tools_for_workflow("${OUTPUTS}" "${COMMIT}")
  elseif(REQUIREMENTS)
    scfa_tools_for_pip("${REQUIREMENTS}" "${PACKAGES}")
  elseif(TOOL)
    separate_arguments(TOOL)
    scfa_tool_of(value ${TOOL})
    execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${value}")
  else()
    message(FATAL_ERROR "Usage: cmake \"-DTOOL=LINUX llvm RELEASE\" -P cmake/ScfaTools.cmake")
  endif()
endif()
