# The package for Linux: a .tar.gz, since a .zip would lose that the game is a program. With it the installer, and the
# tool that signs the list of a release's files.
set(SCFA_RELEASE_HOSTS linux)

function(scfa_release_pack package build folder version suffix)
  # It fails when a file needs a newer glibc than the oldest systems that players have (cmake/settings/tools.cmake, LINUX oldest-glibc).
  scfa_run("" bash tools/release/linux/package.sh "${build}" "${version}" "${SCFA_RELEASES}" "${suffix}")
  set(name "scfa-engine-${version}-linux-x64${suffix}.tar.gz")
  scfa_run("" cmake -E chdir "${folder}" cmake -E tar xf "../${name}")
  scfa_release_has_licences("${folder}/licenses" linux-x64)
  if(NOT SCFA_DRY_RUN AND NOT EXISTS "${SCFA_ROOT}/${folder}/scfa-ui.nx2")
    scfa_print("The package has no scfa-ui.nx2, the interface's textures: this machine has not all that draws them.")
  else()
    scfa_release_has_typeface("${folder}" scfa-ui.nx2)
  endif()
  scfa_release_made("${name}")
  if(suffix STREQUAL "") # both run on every computer
    scfa_run("" cmake -E copy "${build}/setup/scfa-re-setup" "${SCFA_RELEASES}/scfa-re-setup-linux")
    scfa_run("" cmake -P tools/release/Release.cmake glibc report "${SCFA_RELEASES}/scfa-re-setup-linux")
    scfa_run("" cmake -E copy "${build}/release-sign/scfa-release-sign" "${SCFA_RELEASES}/scfa-release-sign")
    scfa_release_made(scfa-re-setup-linux scfa-release-sign)
  endif()
endfunction()
