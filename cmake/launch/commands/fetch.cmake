# fetch: brings the build tools and libraries that this checkout names
#
# Group:     Get the newest version
# For:       Being ready before you need it, such as before a journey without a
#            network. Each command that builds does the same by itself, and
#            `update` ends with it.
# Runs:      Fetches what is older here than its row in
#            cmake/settings/tools.cmake: CMake, Ninja, ccache, Python, LLVM,
#            and the libraries of the game. A newer tool of
#            yours stays in use. Nothing goes into the system, and no
#            administrator is asked: the tools are in the cache that all your
#            checkouts share (`health` shows it).
#            Xcode and Visual Studio have installers of their own. On Windows,
#            in a terminal, it offers to start the one of Visual Studio.
# Arguments: --dry-run says what it would fetch.
# Example:   scfa fetch
# Time:      A second when nothing is new; else the downloads, with a compiler of
#            440 MB (macOS), 900 MB (Windows) or 2000 MB (Linux);
#            with the program zstd 280 MB on Windows, 1200 MB on Linux.
# Results:   The folders of the tools, for a build with plain cmake.
# Exit:      0, or 1 when something could not be fetched.

include("${SCFA_ROOT}/cmake/launch/fetch.cmake")

function(scfa_fetch)
  if(ARGC)
    scfa_refuse(fetch "fetch takes no arguments, not ${ARGV0}.")
  endif()
  if(COMMAND scfa_system_fetch AND NOT SCFA_DRY_RUN AND NOT SCFA_SHORT)
    scfa_system_fetch()
  endif()
  scfa_run("" cmake -P cmake/ScfaDependencies.cmake)
  scfa_build_tools(tools)
  scfa_bring_tools(folders wrong ON "ALL cmake" ${tools})
  foreach(folder IN LISTS folders)
    scfa_print("${folder}")
  endforeach()
endfunction()
