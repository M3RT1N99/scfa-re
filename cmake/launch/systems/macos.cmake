# What the commands of scfa-re need to know about macOS. Its presets are macos-arm64-<profile>.

# Without this, the commands would end with the name of a preset that is not there.
set(SCFA_SYSTEM_TITLE "macOS") # in the guides
if(NOT SCFA_HOST STREQUAL "macos-arm64")
  execute_process(COMMAND /usr/sbin/sysctl -n hw.optional.arm64 OUTPUT_VARIABLE silicon ERROR_QUIET)
  if(silicon EQUAL 1)
    message("CMake runs here as a program for Intel processors, which Rosetta translates, and the build needs one for \
Apple silicon. Either this terminal runs under Rosetta: then use another one, or turn off \"Open using Rosetta\" in the \
Finder's information on it. Or CMake itself is for Intel.\nTo install it: brew install cmake, with the Homebrew of \
/opt/homebrew (https://brew.sh)")
  else()
    message("This Mac has an Intel processor, and the game builds on Apple silicon only so far: https://github.com/Draiget/scfa-re/issues/273")
  endif()
  scfa_exit(1)
endif()

# Until Apple's tools are installed, its git, make, python3 and compiler are placeholders: whoever starts one only gets
# a window that offers to install them.
execute_process(COMMAND xcode-select -p
  RESULT_VARIABLE status OUTPUT_VARIABLE tools ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
if(CMAKE_HOST_APPLE AND (NOT status EQUAL 0 OR NOT EXISTS "${tools}/usr/bin/git")) # another system only shows a Mac's commands
  message("Apple's command line tools are not installed: the compiler, the debugger, git, make and python3.
To install them: xcode-select --install")
  scfa_exit(1)
endif()

# Finds the game, FAF's data folder and the vault as the Linux release does, and starts the engine on them.
set(SCFA_LAUNCHER sh tools/release/linux/scfa-launch)

# The game and the player of recorded games, in the build folder.
set(SCFA_GAME scfa_client)
set(SCFA_HEADLESS headless)

# The program of each part in the build folder. cmake/settings/parts.cmake has their targets.
set(SCFA_FILE_OF_game ${SCFA_GAME})
set(SCFA_FILE_OF_server server)
set(SCFA_FILE_OF_headless ${SCFA_HEADLESS})

# For `check --plan --same`: the program that prints what the simulation registers (tests/registry), in the build
# folder, and the compiler's program with its options that lists what a program imports, "" where that list is not
# compared: only the build for Windows keeps its program without a window free of some libraries by that list.
set(SCFA_REGISTRATION_DUMP scfa_registration_dump_sim)
set(SCFA_IMPORTS_READER "")

# The variables that name other folders to the launcher.
set(SCFA_GAME_FOLDERS "SCFA_FA_PATH, SCFA_DATA_DIR and SCFA_VAULT_PATH")

# The game's settings, which name the mods that are selected.
set(SCFA_GAME_SETTINGS "$ENV{HOME}/Library/Application Support/Gas Powered Games/Supreme Commander Forged Alliance/Game.prefs")

# The debugger, with what stands between it and the program. <folder> is the build's, whose lldbinit tells it where the
# sources are (cmake/ScfaCompilerCache.cmake).
set(SCFA_DEBUGGER lldb -S <folder>/lldbinit --)

# Starts a program and samples it until it ends; the report's name comes first.
set(SCFA_PROFILER sh tools/perf/sample.sh)

# Prints for each file that follows its disk and its number there, its blocks of 512 bytes and how many names it has.
set(SCFA_FILE_STATUS /usr/bin/stat -f "%d-%i %b %l")
set(SCFA_FILE_BLOCK 512)

# `path`. A new terminal window starts a login shell, which reads other files than a shell that is started in it.
include("${SCFA_ROOT}/cmake/launch/posix-path.cmake")
set(SCFA_LOGIN_SHELL ON)

# The rows of cmake/settings/tools.cmake that a command fetches here and not elsewhere.
set(SCFA_TOOLS_OF_SYSTEM "MACOS llvm")

# The programs no build can do without; make is for FFmpeg and python3 for DXC, which the game builds from source.
set(SCFA_BUILD_NEEDS ninja git make python3)

# Sets <out> to the version of the LLVM that somebody has named for the build, "" without one.
function(scfa_system_llvm out)
  set(version "")
  if(EXISTS "$ENV{LLVM_ROOT}/bin/clang++")
    execute_process(COMMAND "$ENV{LLVM_ROOT}/bin/clang++" --version OUTPUT_VARIABLE banner ERROR_QUIET)
    scfa_clang_version(version "${banner}")
  endif()
  set(${out} "${version}" PARENT_SCOPE)
endfunction()

# Sets <out> to the command that installs <program>: Apple's tools come together, everything else from Homebrew.
function(scfa_install_command program out)
  if(program MATCHES "^(git|lldb|make|python3)$")
    set(${out} "xcode-select --install" PARENT_SCOPE)
  elseif(program STREQUAL "pwsh")
    set(${out} "brew install powershell" PARENT_SCOPE)
  else()
    set(${out} "brew install ${program}" PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to the command that runs the rest on a terminal of its own.
function(scfa_own_terminal out)
  set(${out} script -q /dev/null ${ARGN} PARENT_SCOPE)
endfunction()

# Sets <out> to a program that runs from <folder>, or that builds or tests in it, and to "" when there is none: macOS
# deletes the files of a running program without a word. With BUILDS only what builds or tests there counts.
function(scfa_program_in folder out)
  set(${out} "" PARENT_SCOPE)
  file(REAL_PATH "${folder}" folder)
  # For each of the user's processes lines with "p" and its number, "c" and its name, then "f" and "n" for each file:
  # "cwd" for its current folder, "txt" for a program or a library. In the C locale a letter outside ASCII is a number.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env LC_ALL=en_US.UTF-8 /usr/sbin/lsof -w +c 0 -F pcfn -d cwd,txt
    OUTPUT_VARIABLE processes ERROR_QUIET)
  if(NOT processes)
    set(${out} "a program that lsof does not name" PARENT_SCOPE)
    return()
  endif()
  scfa_pack(folder "${folder}")
  scfa_pack(processes "${processes}")
  string(REPLACE "\np" ";" processes "\n${processes}")
  foreach(process IN LISTS processes)
    string(REPLACE "\nn${folder}\n" "\nn${folder}/\n" process "${process}\n")
    string(FIND "${process}" "\nftxt\nn${folder}/" runs)
    string(FIND "${process}" "\nfcwd\nn${folder}/" works)
    if(NOT runs EQUAL -1 OR NOT works EQUAL -1)
      string(REGEX MATCH "^([0-9]+)\nc([^\n]*)" head "${process}")
      set(name "${CMAKE_MATCH_2}")
      set(text "${name} (process ${CMAKE_MATCH_1})")
      if((NOT runs EQUAL -1 AND NOT ARGN) OR name MATCHES "^(ninja|make|ctest)$") # not a terminal that stands in the folder
        set(${out} "${text}" PARENT_SCOPE)
        return()
      endif()
    endif()
  endforeach()
endfunction()

# What `health` reports only here.
function(scfa_system_health)
  # Without developer mode macOS asks for an administrator's password before lldb may start a program.
  execute_process(COMMAND /usr/sbin/DevToolsSecurity -status OUTPUT_VARIABLE mode ERROR_VARIABLE mode)
  if(mode MATCHES "disabled") # it says nothing when it did not start
    scfa_report(warning "developer mode is off: `debug` waits until an administrator allows it in macOS's dialog"
      "To allow it once for all: sudo DevToolsSecurity -enable")
  endif()
endfunction()
