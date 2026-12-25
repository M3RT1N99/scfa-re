# Each workflow of a pull request has its file here, and the guards of that rule work.
scfa_check_run(cmake -P cmake/launch/check-files.cmake)
scfa_check_run(cmake -DPROVE=ON -P cmake/launch/check-files.cmake)
scfa_check_run(node .github/scripts/pr-guards.js)
scfa_check_run(node .github/scripts/scam-comments.js)
# The rules of tests/launch. On another system they are part of `test`.
scfa_check_setup("apt-get install" "tools/linux/toolchain.sh")
scfa_check_needs(SYSTEM linux TOOLCHAIN)
scfa_check_configure(linux-clang-x64-release-plain)
scfa_check_build(linux-clang-x64-release-plain --target scfa_launch_tests)
scfa_check_run(ctest --test-dir "${SCFA_CHECK_BUILD}" --output-on-failure --no-tests=error -R "^launch$")
