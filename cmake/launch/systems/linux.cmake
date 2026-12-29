# What the commands of scfa-re need to know about Linux. Its presets are linux-x64-<profile>.

# Finds the game, FAF's data folder and the vault as the Linux release does, and starts the engine on them.
set(SCFA_SYSTEM_TITLE "Linux") # in the guides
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
set(SCFA_GAME_SETTINGS "$ENV{XDG_DATA_HOME}")
if(SCFA_GAME_SETTINGS STREQUAL "")
  set(SCFA_GAME_SETTINGS "$ENV{HOME}/.local/share")
endif()
string(APPEND SCFA_GAME_SETTINGS "/Gas Powered Games/Supreme Commander Forged Alliance/Game.prefs")

# The debugger, with what stands between it and the program.
set(SCFA_DEBUGGER gdb --args)

# Starts a program and samples it until it ends; the report's name comes first.
set(SCFA_PROFILER sh tools/perf/perf.sh)

# Prints for each file that follows its disk and its number there, its blocks of 512 bytes and how many names it has.
set(SCFA_FILE_STATUS stat -c "%d-%i %b %h")
set(SCFA_FILE_BLOCK 512)

# `path`. A new terminal window starts a shell that is no login shell.
include("${SCFA_ROOT}/cmake/launch/posix-path.cmake")
include("${SCFA_ROOT}/cmake/ScfaTools.cmake")

# The rows of cmake/settings/tools.cmake that a command fetches here and not elsewhere.
set(SCFA_TOOLS_OF_SYSTEM "LINUX llvm")

# The programs no build can do without; make is for FFmpeg, python3 for the check of the simulation's math library, and
# pkg-config finds the window system's headers for SDL3.
set(SCFA_BUILD_NEEDS ninja git make python3 pkg-config)
set(SCFA_MORE_NEEDS perf)
set(SCFA_NEEDED_FOR_perf "needed by `perf`")

# Where a newer git is, for `with <pull requests>`: Ubuntu 22.04 has 2.34.
set(SCFA_NEWER_GIT " On Ubuntu, from git's own archive: sudo add-apt-repository ppa:git-core/ppa && sudo apt-get install git")

# Sets <out> to the command that installs <program> on Debian and Ubuntu.
function(scfa_install_command program out)
  if(program MATCHES "^(ninja|git|make|python3|pkg-config|ccache)$")
    set(${out} "bash tools/linux/toolchain.sh --client")
  elseif(program STREQUAL "python")
    # A newer Python than Ubuntu's own.
    set(${out} "uv python install --default (uv: https://docs.astral.sh/uv/)")
  elseif(program STREQUAL "uv")
    set(${out} "sudo apt-get install python3-pip") # Ubuntu has no uv, and pip does the same here
  elseif(program STREQUAL "perf")
    set(${out} "sudo apt-get install \"linux-tools-$(uname -r)\"")
  elseif(program MATCHES "^(numpy|pillow)$")
    # Those of Ubuntu 22.04, and the Pillow of 24.04, are older than those of cmake/settings/tools.cmake.
    set(${out} "python3 -m pip install --upgrade ${program} (python3-pip has it; where the system forbids it, in a virtual \
environment: https://docs.python.org/3/library/venv.html)")
  elseif(program STREQUAL "pwsh")
    set(${out} "sudo snap install powershell --classic")
  elseif(program STREQUAL "node")
    set(${out} "sudo apt-get install nodejs")
  elseif(program STREQUAL "java")
    scfa_tool_of(java ALL java RELEASE)
    set(${out} "sudo apt-get install openjdk-${java}-jdk-headless")
  elseif(program STREQUAL "go")
    # Ubuntu's own is too old for the modules here.
    set(${out} "sudo snap install go --classic")
  else()
    set(${out} "sudo apt-get install ${program}")
  endif()
  set(${out} "${${out}}" PARENT_SCOPE)
endfunction()

# Sets <out> to the version of LLVM that a build here would take, "" without one.
function(scfa_system_llvm out)
  include("${SCFA_ROOT}/cmake/toolchains/linux-clang-tools.cmake")
  scfa_find_linux_llvm(root)
  scfa_linux_clang(version "${root}")
  set(${out} "${version}" PARENT_SCOPE)
endfunction()

# Sets <out> to the command that runs the rest on a terminal of its own.
function(scfa_own_terminal out)
  set(${out} sh cmake/launch/systems/linux-terminal.sh ${ARGN} PARENT_SCOPE)
endfunction()

# Lowers <threads_out> and <memory_mib_out> to what the control group in <folder> and the groups around it, up to
# <root>, leave a process. A limit has one of two names: https://docs.kernel.org/admin-guide/cgroup-v2.html or
# https://docs.kernel.org/admin-guide/cgroup-v1/index.html
function(scfa_cgroup_limits root folder threads_out memory_mib_out)
  set(threads "${${threads_out}}")
  set(memory "${${memory_mib_out}}")
  while(TRUE)
    # "<quota> <period>" in microseconds. Part of a processor is a whole one here. Without a limit it is "max" or -1.
    set(line "")
    if(EXISTS "${folder}/cpu.max")
      file(STRINGS "${folder}/cpu.max" line)
    elseif(EXISTS "${folder}/cpu.cfs_quota_us")
      file(STRINGS "${folder}/cpu.cfs_quota_us" line)
      file(STRINGS "${folder}/cpu.cfs_period_us" period)
      string(APPEND line " ${period}")
    endif()
    if(line MATCHES "^([0-9]+) ([0-9]+)$")
      math(EXPR quota "(${CMAKE_MATCH_1} + ${CMAKE_MATCH_2} - 1) / ${CMAKE_MATCH_2}")
      if(quota LESS threads)
        set(threads "${quota}")
      endif()
    endif()
    # Bytes. Without a limit it is "max" or a number that no machine has.
    set(line "")
    if(EXISTS "${folder}/memory.max")
      file(STRINGS "${folder}/memory.max" line)
    elseif(EXISTS "${folder}/memory.limit_in_bytes")
      file(STRINGS "${folder}/memory.limit_in_bytes" line)
    endif()
    if(line MATCHES "^[0-9]+$")
      math(EXPR limit "${line} / 1048576")
      if(limit LESS memory)
        set(memory "${limit}")
      endif()
    endif()
    string(LENGTH "${folder}" length)
    string(LENGTH "${root}" shortest)
    if(NOT length GREATER shortest)
      break()
    endif()
    get_filename_component(folder "${folder}" DIRECTORY)
  endwhile()
  set(${threads_out} "${threads}" PARENT_SCOPE)
  set(${memory_mib_out} "${memory}" PARENT_SCOPE)
endfunction()

# Sets <threads_out> and <memory_mib_out> to the hardware threads and the memory that this process may use, and
# <cores_out> to its processor cores, or to "" when it may use only a part of the threads: which cores they are on is
# unknown then. CMake gives the whole machine's, also in a container.
function(scfa_machine_limits threads_out memory_mib_out cores_out)
  cmake_host_system_information(RESULT machine QUERY NUMBER_OF_LOGICAL_CORES)
  cmake_host_system_information(RESULT cores QUERY NUMBER_OF_PHYSICAL_CORES)
  set(threads "${machine}")
  cmake_host_system_information(RESULT memory QUERY TOTAL_PHYSICAL_MEMORY)
  # nproc counts the hardware threads that this process may run on, which a container or taskset can choose.
  execute_process(COMMAND nproc OUTPUT_VARIABLE allowed ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(allowed MATCHES "^[0-9]+$" AND allowed LESS threads)
    set(threads "${allowed}")
  endif()
  if(EXISTS /proc/self/cgroup)
    # "<number>:<controllers>:<group>". Version 2 names no controllers. Version 1 has a folder for each of them, and in
    # a container it names a group that is not there: its limits are in the folder itself.
    file(STRINGS /proc/self/cgroup groups REGEX "^[0-9]+:([^:]*,)?(cpu|memory|)(,[^:]*)?:/" ENCODING UTF-8)
    foreach(line IN LISTS groups)
      string(REGEX MATCH "^[0-9]+:([^:]*):(.*)$" line "${line}")
      set(group "${CMAKE_MATCH_2}")
      set(root /sys/fs/cgroup)
      if(CMAKE_MATCH_1 MATCHES "(^|,)(cpu|memory)(,|$)")
        string(APPEND root "/${CMAKE_MATCH_2}")
      endif()
      string(REGEX REPLACE "/$" "" group "${group}")
      scfa_cgroup_limits("${root}" "${root}${group}" threads memory)
    endforeach()
  endif()
  if(threads LESS machine)
    set(cores "")
  endif()
  set(${threads_out} "${threads}" PARENT_SCOPE)
  set(${memory_mib_out} "${memory}" PARENT_SCOPE)
  set(${cores_out} "${cores}" PARENT_SCOPE)
endfunction()

# Sets <out> to a program that runs from <folder>, or that builds or tests in it, and to "" when there is none: what the
# program still wants to read there would be gone. With BUILDS only what builds or tests there counts.
function(scfa_program_in folder out)
  file(REAL_PATH "${folder}" folder)
  execute_process(COMMAND sh cmake/launch/systems/linux-programs.sh "${folder}" "${ARGV2}"
    WORKING_DIRECTORY "${SCFA_ROOT}" RESULT_VARIABLE status OUTPUT_VARIABLE program OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT status EQUAL 0)
    set(program "a program that /proc does not name")
  endif()
  set(${out} "${program}" PARENT_SCOPE)
endfunction()

# What `health` reports only here.
function(scfa_system_health)
  if(NOT SCFA_HOST STREQUAL "linux-x64")
    scfa_report(ERROR "the commands build for x86-64 processors, and this machine is ${SCFA_HOST}"
      "ARM64 has the presets linux-clang-arm64-* for cmake")
  endif()
  # Above 2 only root and a perf with the capability CAP_PERFMON may sample even their own programs; Ubuntu sets 4.
  set(file /proc/sys/kernel/perf_event_paranoid)
  if(EXISTS "${file}")
    file(READ "${file}" level)
    if(level GREATER 2)
      string(STRIP "${level}" level)
      scfa_report(warning "`perf` may be forbidden to sample the game: ${file} is ${level}"
        "Until the next start: sudo sysctl kernel.perf_event_paranoid=2")
    endif()
  endif()
endfunction()

# Sets <out> to what the preset for Linux wants and this computer lacks, "" when it has all of it.
function(scfa_toolchain_lacks out)
  include("${SCFA_ROOT}/cmake/toolchains/linux-clang-tools.cmake")
  scfa_find_linux_llvm(root)
  scfa_linux_versions("${root}" clang glibc)
  scfa_too_old(lacks LINUX glibc "${glibc}" "a system with glibc" "a newer system, or a container of one")
  if(NOT lacks)
    scfa_too_old(lacks LINUX llvm "${clang}" "clang" "${SCFA_LINUX_INSTALLS}")
  endif()
  set(${out} "${lacks}" PARENT_SCOPE)
endfunction()
