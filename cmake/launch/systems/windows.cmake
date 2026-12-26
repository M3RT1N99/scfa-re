# What the commands of scfa-re need to know about Windows. Its presets are windows-x64-<profile>.
# build.ps1 builds with the same toolchain file and copies the game into FAF's folder; the commands here leave that
# folder as it is and start the game from their own build folder.

# Finds FAF's data folder and starts the engine on it.
set(SCFA_SYSTEM_TITLE "Windows") # in the guides
set(SCFA_LAUNCHER cmake -P tools/release/windows/scfa-launch.cmake --)

# The game and the player of recorded games, in the build folder.
set(SCFA_GAME src/main_x64.exe)
set(SCFA_HEADLESS src/headless_x64.exe)

# The program of each part in the build folder. cmake/settings/parts.cmake has their targets.
set(SCFA_FILE_OF_game ${SCFA_GAME})
set(SCFA_FILE_OF_server src/server_x64.exe)
set(SCFA_FILE_OF_headless ${SCFA_HEADLESS})

# For `check --plan --same`: the program that prints what the simulation registers (tests/registry), in the build
# folder, and the compiler's program with its options that lists what a program imports, "" where that list is not
# compared: only the build for Windows keeps its program without a window free of some libraries by that list.
set(SCFA_REGISTRATION_DUMP src/scfa_registration_dump_sim.exe)
set(SCFA_IMPORTS_READER llvm-readobj.exe --coff-imports)
set(SCFA_FILE_OF_editor src/editor/ScfaEditor_x64.exe)

# The variables that name other folders to the launcher.
set(SCFA_GAME_FOLDERS "SCFA_DATA_DIR. FAF's client names the others in its fa_path.lua")

# The game's settings, which name the mods that are selected.
file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}" SCFA_GAME_SETTINGS)
string(APPEND SCFA_GAME_SETTINGS "/Gas Powered Games/Supreme Commander Forged Alliance/Game.prefs")

# Both print a line for each program that runs, which begins with its name in quotes.
set(SCFA_RUNNING_PROGRAMS tasklist /FO CSV /NH)
# tasklist has no command lines, and FAF's client may run in a Java of another name.
set(SCFA_RUNNING_COMMANDS powershell -NoProfile -NonInteractive -Command
  "Get-CimInstance Win32_Process | ForEach-Object { '\"' + $_.Name + '\" ' + $_.CommandLine }")

# The debugger, with what stands between it and the program: LLVM's, which reads what the build writes.
set(SCFA_DEBUGGER lldb --)

# Starts a program and samples it until it ends; the report's name comes first. It needs a 64-bit Python.
set(SCFA_PROFILER python scripts/perf/sampler64.py --run)
set(SCFA_PROFILER_NEEDS python3)

# What the Linux inside this system does for it, by command, and why (cmake/launch/wsl.cmake).
set(SCFA_IN_WSL_test_races "clang-cl has no ThreadSanitizer")
set(SCFA_WSL_BUILD build/linux-x64-races) # that it makes in this checkout
set(SCFA_WSL_SYSTEM Ubuntu-22.04) # the one of LINUX image in cmake/settings/tools.cmake
set(SCFA_WSL_ASKS cmake/launch/systems/linux-programs.sh) # who works in a build folder there
set(SCFA_WSL_TOOLCHAIN "tools/linux/toolchain.sh --client") # without the option no pkg-config and no ccache
include("${CMAKE_CURRENT_LIST_DIR}/../wsl.cmake")

# The bytes of a block that SCFA_FILE_STATUS counts: Cygwin's, from which Git's programs come.
set(SCFA_FILE_BLOCK 1024)

# The rows of cmake/settings/tools.cmake that a command fetches here and not elsewhere.
set(SCFA_TOOLS_OF_SYSTEM "WINDOWS llvm")

# The programs no build can do without.
set(SCFA_BUILD_NEEDS ninja git)
set(SCFA_MORE_NEEDS bash du)
set(SCFA_NEEDED_FOR_bash "needed by `test coverage`")
set(SCFA_NEEDED_FOR_du "needed by `clean`, which shows no sizes without it")

# Sets <out> to the version of LLVM that a build here would take, "" without one.
function(scfa_system_llvm out)
  set(root "C:/Program Files/LLVM") # as in cmake/toolchains/clang-cl-common.cmake
  if(DEFINED ENV{LLVM_ROOT})
    set(root "$ENV{LLVM_ROOT}")
  endif()
  execute_process(COMMAND "${root}/bin/clang-cl.exe" --version OUTPUT_VARIABLE banner ERROR_QUIET RESULT_VARIABLE none)
  scfa_clang_version(version "${banner}")
  set(${out} "${version}" PARENT_SCOPE)
endfunction()

# `fetch` in a terminal: Visual Studio's own installer asks for an administrator, so it starts only when somebody says so.
function(scfa_system_fetch)
  set(installer "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/Installer")
  if(NOT EXISTS "${installer}/vswhere.exe" OR NOT EXISTS "${installer}/setup.exe")
    return()
  endif()
  execute_process(COMMAND "${installer}/vswhere.exe" -latest -products * -property installationPath
    OUTPUT_VARIABLE studio OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(studio STREQUAL "")
    return()
  endif()
  execute_process(COMMAND choice /C YN /M "Update Visual Studio too? Windows asks for an administrator"
    RESULT_VARIABLE answer)
  if(answer EQUAL 1)
    execute_process(COMMAND "${installer}/setup.exe" update --installPath "${studio}" --passive --norestart)
  endif()
endfunction()

# ---- Programs ----

set(SCFA_PROGRAM_python3 python) # python.org calls it so

# Finds the programs before a command runs; `help` does without it. A dry run for this system on another one keeps the
# names. A macro: what it sets is for the whole script.
macro(scfa_system_programs)
if(CMAKE_HOST_WIN32)
  # LLVM's installer does not put its programs on PATH: lldb, clang-format, llvm-cov.
  if(DEFINED ENV{LLVM_ROOT})
    file(TO_CMAKE_PATH "$ENV{LLVM_ROOT}" SCFA_LLVM)
  else()
    set(SCFA_LLVM "C:/Program Files/LLVM") # as in cmake/toolchains/clang-cl-common.cmake
  endif()
  file(TO_NATIVE_PATH "${SCFA_LLVM}/bin" _folder)
  set(ENV{PATH} "$ENV{PATH};${_folder}")

  # Windows itself has a python that only opens its store.
  execute_process(COMMAND python --version RESULT_VARIABLE _status OUTPUT_VARIABLE _version ERROR_QUIET)
  if(NOT _status EQUAL 0 OR NOT _version MATCHES "^Python 3")
    set(SCFA_PROGRAM_python3 python-NOTFOUND)
  endif()

  # Git for Windows brings these without putting them on PATH, where System32's bash is WSL's and its `find` looks for
  # text. Git names a folder three levels below its own, <Git>/mingw64/libexec/git-core.
  execute_process(COMMAND git --exec-path OUTPUT_VARIABLE _git ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
  file(TO_CMAKE_PATH "${_git}" _git)
  cmake_path(APPEND _git ../../..)
  cmake_path(NORMAL_PATH _git)
  foreach(_name du df find stat test)
    set(SCFA_PROGRAM_${_name} "${_git}/usr/bin/${_name}.exe")
  endforeach()
  # The shells of its bin folder give a script the programs of usr/bin on PATH; those in usr/bin do not.
  foreach(_name bash sh)
    set(SCFA_PROGRAM_${_name} "${_git}/bin/${_name}.exe")
  endforeach()
  # Prints for each file that follows its disk and its number there, its blocks and how many names it has.
  set(SCFA_FILE_STATUS "${SCFA_PROGRAM_stat}" -c "%d-%i %b %h")
endif()
endmacro()

# Sets <out> to the command that installs <program>. winget is part of Windows 10 and 11.
function(scfa_install_command program out)
  set(id_git Git.Git)
  set(id_bash Git.Git)
  set(id_du Git.Git)
  set(id_ninja Ninja-build.Ninja)
  set(id_ccache Ccache.Ccache)
  set(id_node OpenJS.NodeJS.LTS)
  set(id_cargo Rustlang.Rustup)
  set(id_lldb LLVM.LLVM)
  scfa_tool_of(python ALL python RELEASE)
  string(REGEX MATCH "^[0-9]+[.][0-9]+" python "${python}") # winget has a program for each
  set(id_python Python.Python.${python})
  set(id_pwsh Microsoft.PowerShell)
  set(id_python3 Python.Python.${python})
  set(id_uv astral-sh.uv)
  if(program MATCHES "^(numpy|pillow)$")
    set(${out} "python -m pip install --upgrade ${program}" PARENT_SCOPE)
  elseif(DEFINED id_${program})
    set(${out} "winget install --exact --id ${id_${program}}" PARENT_SCOPE)
  else()
    set(${out} "winget search ${program}" PARENT_SCOPE)
  endif()
endfunction()

# Sets <out> to the command that runs the rest on a terminal of its own.
function(scfa_own_terminal out)
  set(${out} ${ARGN} --own-window PARENT_SCOPE)
endfunction()

# Sets <out> to a program that runs from <folder>, or that builds or tests in it, and to "" when there is none. Windows
# keeps the files of a running program, so deleting would stop halfway. It tells nobody in which folder a program works,
# but keeps that folder too: not even its own name can be given to it. Ninja and ctest work in the build folder. A
# configure does not, but has its log open there.
function(scfa_program_in folder out)
  set(${out} "" PARENT_SCOPE)
  if("${folder}" STREQUAL "${SCFA_ROOT}/${SCFA_WSL_BUILD}")
    scfa_wsl_program_in("${SCFA_WSL_BUILD}" text)
    if(text)
      set(${out} "${text}" PARENT_SCOPE)
      return()
    endif()
  endif()
  set(ENV{SCFA_FOLDER} "${folder}")
  set(script [=[$ErrorActionPreference = 'Stop'
$folder = [IO.Path]::GetFullPath($env:SCFA_FOLDER).TrimEnd('\') + '\'
foreach ($process in Get-CimInstance Win32_Process) {
  if ($process.ExecutablePath -and $process.ExecutablePath.StartsWith($folder, 'OrdinalIgnoreCase')) {
    $process.Name + ' (process ' + $process.ProcessId + ')'
    exit 0
  }
}
$log = $folder + 'CMakeFiles\CMakeConfigureLog.yaml'
if (Test-Path -LiteralPath $log) {
  try { [IO.File]::Open($log, 'Open', 'Read', 'None').Close() }
  catch { 'a configure' }
}]=])
  execute_process(COMMAND powershell -NoProfile -NonInteractive -Command "${script}"
    RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE why OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT status EQUAL 0)
    string(REGEX MATCH "[^\r\n]+" why "${why}")
    set(text "nobody can tell which program: PowerShell fails (${status}). ${why}")
  elseif(text STREQUAL "" AND IS_DIRECTORY "${folder}")
    # The names stand in variables with their quotes, which cmd reads last: they may hold any character.
    file(TO_NATIVE_PATH "${folder}" path)
    cmake_path(GET folder FILENAME name)
    set(ENV{SCFA_FROM} "\"${path}\"")
    set(ENV{SCFA_TO} "\"${name}\"")
    execute_process(COMMAND cmd /d /v:on /c ren !SCFA_FROM! !SCFA_TO! RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
    if(NOT status EQUAL 0)
      set(text "a program that works in it")
    endif()
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# ---- This machine ----

# Sets <threads_out>, <memory_mib_out> and <cores_out> to the hardware threads, the memory and the cores of this
# machine. CMake counts only the processor group it runs in, which has 64 threads at most; the registry has a key for
# each thread. The cores of more than one group stay unknown, "".
# https://learn.microsoft.com/en-us/windows/win32/procthread/processor-groups
function(scfa_machine_limits threads_out memory_mib_out cores_out)
  cmake_host_system_information(RESULT memory QUERY TOTAL_PHYSICAL_MEMORY)
  cmake_host_system_information(RESULT threads QUERY NUMBER_OF_LOGICAL_CORES)
  cmake_host_system_information(RESULT cores QUERY NUMBER_OF_PHYSICAL_CORES)
  cmake_host_system_information(RESULT keys QUERY WINDOWS_REGISTRY
    "HKLM/HARDWARE/DESCRIPTION/System/CentralProcessor" SUBKEYS ERROR_VARIABLE none)
  list(LENGTH keys count)
  if(count GREATER threads)
    set(threads "${count}")
    set(cores "")
  endif()
  set(${threads_out} "${threads}" PARENT_SCOPE)
  set(${memory_mib_out} "${memory}" PARENT_SCOPE)
  set(${cores_out} "${cores}" PARENT_SCOPE)
endfunction()

# What `health` reports only here. The toolchain file, which `health` runs, looks for Visual Studio's tools, the Windows
# SDK and LLVM.
function(scfa_system_health)
  if(NOT SCFA_HOST STREQUAL "windows-x64")
    scfa_report(ERROR "the Windows build is for x86-64 processors, and this machine is ${SCFA_HOST}")
  endif()
  if(NOT EXISTS "${SCFA_LLVM}/bin/clang-cl.exe")
    include("${SCFA_ROOT}/cmake/ScfaTools.cmake")
    scfa_tool_of(version WINDOWS llvm RELEASE)
    scfa_report(note "the compiler comes with LLVM ${version}"
      "winget install --exact --id LLVM.LLVM --version ${version}")
  endif()
  execute_process(COMMAND python -c "import sys; print(sys.maxsize)" OUTPUT_VARIABLE largest ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(largest STREQUAL "2147483647")
    scfa_install_command(python install)
    scfa_report(warning "python is a 32-bit one: `perf` needs one of 64 bits" "${install}")
  endif()
  scfa_wsl_lacks(lacks _)
  if(lacks)
    scfa_report(note "no `test races` here: ${lacks}")
  else()
    scfa_report(ok "`test races` runs in WSL")
  endif()
  # It loads the Python that this LLVM was built with, and says nothing at all when that is missing.
  find_program(lldb lldb NO_CACHE)
  execute_process(COMMAND lldb --version RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
  string(STRIP "${status}" status)
  if(lldb AND NOT status EQUAL 0)
    scfa_report(warning "lldb does not start (${status}): needed by `debug`"
      "It comes with LLVM and needs the Python release that LLVM was built with")
  endif()
  cmake_host_system_information(RESULT long QUERY WINDOWS_REGISTRY
    "HKLM/SYSTEM/CurrentControlSet/Control/FileSystem" VALUE LongPathsEnabled ERROR_VARIABLE none)
  if(NOT long EQUAL 1)
    scfa_report(note "Windows refuses paths of more than 260 characters: keep the checkout's own path short")
  endif()
  # LLVM reads a % in the name of a temporary file as a place for a random letter, so llvm-rc looks in a folder that is
  # not there: "Unable to create temp file".
  if("$ENV{TEMP}$ENV{TMP}" MATCHES "%")
    scfa_report(ERROR "the compiler cannot use a folder with a % for its temporary files: $ENV{TEMP}"
      "Set TEMP and TMP to a folder without one, such as C:\\Temp")
  endif()
  # CMake's own trials of the compiler take about 130 characters below the checkout, whatever Windows allows.
  string(LENGTH "${SCFA_ROOT}" length)
  if(length GREATER 125)
    scfa_report(warning "this checkout's path has ${length} characters: a build fails from about 125 on" "Move it")
  endif()
endfunction()

# ---- path ----

# Two small programs of `path`: scfa.cmd for cmd and PowerShell, and beside it scfa, the script of macOS and Linux
# (posix-path.cmake), for Git Bash, which knows no .cmd. PATH gets their folder, never the checkout's: the root has other
# scripts in it, and they would run everywhere too. Both find the checkout around the current folder, else that of `path`.
# scfa.cmd reads it from the user's variable SCFA_CHECKOUT, because cmd reads a file in the console's code page, which
# lacks letters that a path can have.
include("${CMAKE_CURRENT_LIST_DIR}/../posix-path.cmake")
unset(SCFA_NO_PATH) # Windows has no HOME of its own
file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/scfa-re/bin" SCFA_LINK_FOLDER)
set(SCFA_LINK "${SCFA_LINK_FOLDER}/${SCFA_COMMAND_NAME}")
if("$ENV{LOCALAPPDATA}" STREQUAL "")
  set(SCFA_NO_PATH "LOCALAPPDATA does not name a folder of yours, so nothing can be put there.")
endif()
set(SCFA_PATH_CMD [[
@echo off
rem Made by `scfa path`; `scfa path --remove` deletes it. It works on the checkout around the current folder, and
rem outside of every checkout on the one of `path`, which your variable SCFA_CHECKOUT names.
setlocal DisableDelayedExpansion
if not defined SCFA_COMMAND set "SCFA_COMMAND=scfa"
set "scfa_folder=%CD%"
:up
if exist "%scfa_folder%\cmake\launch\scfa.cmake" if exist "%scfa_folder%\scfa.cmd" goto found
for %%F in ("%scfa_folder%\..") do set "scfa_parent=%%~fF"
if /i "%scfa_parent%"=="%scfa_folder%" goto outside
set "scfa_folder=%scfa_parent%"
goto up
:outside
set "scfa_folder=%SCFA_CHECKOUT%"
if not exist "%scfa_folder%\cmake\launch\scfa.cmake" goto gone
if not exist "%scfa_folder%\scfa.cmd" goto gone
echo No checkout around the current folder: working in "%scfa_folder%".>&2
rem Not with `call`, which would double every ^ of the arguments: this file ends here.
:found
"%scfa_folder%\scfa.cmd" %*
:gone
echo scfa: its checkout is gone, or has another name now: "%scfa_folder%">&2
echo Go into another checkout and run: .\scfa path>&2
echo If you have none, delete the folder of this file: "%~dp0">&2
exit /b 1
]])

# Runs <script> in PowerShell, which every Windows has: it gets the checkout in $folder, the folder of the programs in
# $bin, whether PATH has it in $there, the other entries in $others and the checkout of the last `path` in $was. It sets
# $new, the entries, and $checkout, or ends with 3 when there is nothing to do.
# reg.exe would lose the letters of a path that the console's code page lacks, and setx cuts PATH at 1024 characters.
# The value keeps its type and its %variables%. The last line tells the running programs, so that a new terminal has it.
function(scfa_change_path script)
  file(TO_NATIVE_PATH "${SCFA_ROOT}" folder)
  file(TO_NATIVE_PATH "${SCFA_LINK_FOLDER}" bin)
  set(ENV{SCFA_PATH_FOLDER} "${folder}")
  set(ENV{SCFA_PATH_BIN} "${bin}")
  set(script "$ErrorActionPreference = 'Stop'
$folder = $env:SCFA_PATH_FOLDER
$bin = $env:SCFA_PATH_BIN
$key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Environment')
$kind = [Microsoft.Win32.RegistryValueKind]::ExpandString
if ($key.GetValueNames() -contains 'Path') { $kind = $key.GetValueKind('Path') }
$old = [string]$key.GetValue('Path', '', 'DoNotExpandEnvironmentNames')
$was = [string]$key.GetValue('SCFA_CHECKOUT', '')
$entries = @($old.Split([char]59) | Where-Object { $_ })
$there = @($entries | Where-Object { $_.TrimEnd('\\') -eq $bin }).Count -gt 0
$others = @($entries | Where-Object { $_.TrimEnd('\\') -ne $bin })
${script}
$key.SetValue('Path', ($new -join [char]59), $kind)
if ($checkout) { $key.SetValue('SCFA_CHECKOUT', $checkout) } else { $key.DeleteValue('SCFA_CHECKOUT', $false) }
[Environment]::SetEnvironmentVariable('SCFA_PATH_FOLDER', $null, 'User')
")
  execute_process(COMMAND powershell -NoProfile -NonInteractive -Command "${script}" RESULT_VARIABLE status)
  if(NOT status MATCHES "^[03]$")
    message("PowerShell could not change your PATH (${status}); the reason is above.")
    scfa_exit(1)
  endif()
  set(status "${status}" PARENT_SCOPE)
endfunction()

# Sets <why> to "" or to why one of the two files is not one of `path`.
function(scfa_foreign_program why)
  set(${why} "" PARENT_SCOPE)
  foreach(file IN ITEMS "${SCFA_LINK}" "${SCFA_LINK}.cmd")
    scfa_why_it_stays(stays "${SCFA_LINK_FOLDER}" "${file}")
    if(stays)
      set(${why} "${file} stays: ${stays}" PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

# The folder goes last, where it changes the meaning of no other command.
function(scfa_path_add)
  if(SCFA_DRY_RUN)
    scfa_print("Would put ${SCFA_LINK_FOLDER} into your PATH, with a `scfa` that works on ${SCFA_ROOT}.")
    return()
  endif()
  scfa_foreign_program(why)
  if(why)
    message("${why}. Nothing was changed.")
    scfa_exit(1)
  endif()
  file(CONFIGURE OUTPUT "${SCFA_LINK}.cmd" NEWLINE_STYLE CRLF @ONLY CONTENT "${SCFA_PATH_CMD}")
  string(REPLACE "'" "'\\''" checkout "${SCFA_ROOT}")
  string(REPLACE "@checkout@" "'${checkout}'" script "${SCFA_PATH_SCRIPT}")
  file(CONFIGURE OUTPUT "${SCFA_LINK}" NEWLINE_STYLE LF @ONLY CONTENT "${script}")
  scfa_remove_old_programs()
  # An earlier `path` put the folder launch of a checkout there, when the commands were in it.
  scfa_change_path("$others = @($others | Where-Object {
  $entry = [Environment]::ExpandEnvironmentVariables($_).TrimEnd('\\')
  -not ($entry -like '*\\launch' -and (Test-Path -LiteralPath ($entry + '\\..\\cmake\\launch\\scfa.cmake'))) })
$new = $others + $bin
$checkout = $folder
if ($was -eq $folder -and ($new -join [char]59) -eq ($entries -join [char]59)) { exit 3 }")
  string(REPLACE "\\" "/" now "$ENV{PATH};")
  string(FIND "${now}" "${SCFA_LINK_FOLDER};" found)
  if(found EQUAL -1)
    scfa_print("Open a new terminal, whether cmd, PowerShell or Git Bash: `scfa` works there in every folder.")
  else()
    scfa_print("`scfa` works in this terminal, in every folder.")
  endif()
  scfa_print("Outside of every checkout it works on ${SCFA_ROOT}. To undo it: scfa path --remove")
endfunction()

function(scfa_path_remove)
  if(SCFA_DRY_RUN)
    scfa_print("Would take ${SCFA_LINK_FOLDER} out of your PATH, and delete its `scfa`.")
    return()
  endif()
  scfa_foreign_program(why)
  if(why)
    message("${why}. Nothing was changed.")
    scfa_exit(1)
  endif()
  scfa_remove_old_programs()
  scfa_change_path("if (-not $there -and -not $was) { exit 3 }\n$new = $others\n$checkout = ''")
  if(status EQUAL 3)
    scfa_print("Your PATH does not have ${SCFA_LINK_FOLDER}.")
  else()
    scfa_print("Your PATH has ${SCFA_LINK_FOLDER} no longer. A new terminal shows it.")
  endif()
  scfa_delete(kept "${SCFA_LINK_FOLDER}" "${SCFA_LINK}" "${SCFA_LINK}.cmd")
  if(kept)
    message("${kept}")
    scfa_exit(1)
  endif()
endfunction()
