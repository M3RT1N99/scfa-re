# The tools, libraries and images that the engine is built, checked, released and served with. A version stands here and
# nowhere else: the build, the commands, the workflows, the Android app and the scripts take it from this file.
# docs/development/TOOLCHAINS.md says who reads which row, and how a version is raised.
#
# The rows: tools first, then the libraries (scfa_library), then the images of the servers (scfa_image).
#
# scfa_tool(<system, or ALL> <name> RELEASE <what the workflows download and a release is built with>
#   NEWEST <where tool-updates.yml asks for the newest one each night: cmake/ScfaToolUpdates.cmake has the kinds>
#   NOTES <where its maker tells what each release brings, when that is not the page of releases on GitHub>
#   HELD "<why RELEASE is not the newest one, or why nobody asks>"
#   SHA256 <the platform, pypi-<platform> for a package of Python> <the digest of what is
#     downloaded>
#   SIGNED <the fingerprint of the key that signs what is downloaded, in place of a digest>
#   FREE "<why a raise cannot change what the simulation computes, nor what is read of the original game>"
#   PROOF "<what a raise has to show before a merge: that all still works with the original game>"
#     One of the two stands in each row. The condition, and what is behind it: docs/development/TOOLCHAINS.md
#   TAG <owner>/<name> <its tag, with <release>, <release-> for one with dashes, or <version> for the number in the name
#     of an image: where OSV finds the release, when neither URL nor SUBMODULE is the project itself>
#   UNASKED "<why nobody asks OSV about it>", in each row that has no question for it
#   JUDGED <id>[,<id>...] "<why these known vulnerabilities do not reach us>"
#   UNCHECKED "<why there is neither: what is it that nobody here can compare>")
#
# Each row has a digest (an image has it in RELEASE), SIGNED or UNCHECKED.
# scfa_workflow_writes, at the end, is for the tests alone.
#
# This form is also read as text, a line at a time: a workflow must not run the file of somebody's commit, and Gradle and
# a computer without CMake cannot. So RELEASE stands in the first line of a row, and each other word begins its own line.

# ---- What decides the simulation's bits ----
# A release has one for all players of a system. Raising it is a pull request of its own, with recorded games.

# LLVM's release of a version brings the files of each system on its own day, so Windows and Linux take the newest one that
# has both.
scfa_tool(WINDOWS llvm RELEASE 23.1.7
  PROOF "it compiles the simulation: recorded games on every system, bit for bit"
  NEWEST github:llvm/llvm-project
  HELD "23.1.8 came without a compiler for Windows x64"
  # The workflows, and who has the program zstd, take the small archive: CMake cannot unpack its window of 1 GB.
  URL windows-x64 https://github.com/llvm/llvm-project/releases/download/llvmorg-<release>/clang+llvm-<release>-x86_64-pc-windows-msvc.tar.xz
  URL zst-windows-x64 https://github.com/llvm/llvm-project/releases/download/llvmorg-<release>/clang+llvm-<release>-x86_64-pc-windows-msvc.tar.zst
  FOLDER windows-x64 clang+llvm-<release>-x86_64-pc-windows-msvc/bin
  SHA256 windows-x64 3e54d03209f260e806a303304766ce1c8451b931f846fbfb94938416c632eac0
  SHA256 zst-windows-x64 525654af41500b4ead89a02f1657d23fc1351ffb3950a936155fd19bf77c5322)

scfa_tool(LINUX llvm RELEASE 23.1.7
  PROOF "it compiles the simulation: recorded games on every system, bit for bit"
  NEWEST github:llvm/llvm-project
  HELD "23.1.8 came without a compiler for Windows x64, and both systems take the same release"
  # LLVM's own archive, as https://apt.llvm.org/jammy/ keeps only the newest build of a release.
  URL linux-x64 https://github.com/llvm/llvm-project/releases/download/llvmorg-<release>/LLVM-<release>-Linux-X64.tar.xz
  URL linux-arm64 https://github.com/llvm/llvm-project/releases/download/llvmorg-<release>/LLVM-<release>-Linux-ARM64.tar.xz
  URL zst-linux-x64 https://github.com/llvm/llvm-project/releases/download/llvmorg-<release>/LLVM-<release>-Linux-X64.tar.zst # as for Windows
  URL zst-linux-arm64 https://github.com/llvm/llvm-project/releases/download/llvmorg-<release>/LLVM-<release>-Linux-ARM64.tar.zst
  FOLDER linux-x64 LLVM-<release>-Linux-X64/bin
  FOLDER linux-arm64 LLVM-<release>-Linux-ARM64/bin
  SHA256 linux-x64 18d3b71c62d87d2593e10fb8043b2c7484f3467fd2628c0055ff4629bfe48d78
  SHA256 linux-arm64 66cef051e42dd9b131130495079886549a51c6c03766636a7ec3d505c04ff153
  SHA256 zst-linux-x64 bfee2ae6c504a25959214f4af7bfaa7e29b4aaef54f98f59daa3385449c5baf0
  SHA256 zst-linux-arm64 c857d14fc85529a275f37299592886b6e15054200c33694527a07f34fc216260
  # On another system: the packages of apt.llvm.org, only from an archive with this signature.
  SIGNED 6084F3CF814B57C1CF12EFD515CF4D18AF4F7421)

# A program starts only where the C library is at least as new as the functions that it takes from it. This is the oldest
# one that the released game starts with, that of RHEL 9; Ubuntu 22.04, Mint 21 and Debian 12 have newer ones
# (https://github.com/Draiget/scfa-re/issues/394). tools/release/Release.cmake stops a build and a package that
# need a newer one.
scfa_tool(LINUX oldest-glibc RELEASE 2.34
  FREE "the simulation takes its math from our own code, not from the system"
  HELD "the oldest system that the players' computers have decides it"
  UNASKED "a version that players have, not a program"
  UNCHECKED "a version that players have, not a program")
# The image that the game is built in brings a glibc that near to it.
scfa_tool(LINUX image RELEASE ubuntu:22.04@sha256:f8094bc50f643efc04935a4bc01e4050c7e117cfaefc6653c8215aa876f7762f
  FREE "the simulation takes its math from our own code, not from the system"
  HELD "the oldest system that the players' computers have decides it, not the newest image"
  UNASKED "an image of a whole system: OSV has its packages, not the image")
scfa_tool(LINUX glibc RELEASE 2.35
  FREE "the simulation takes its math from our own code, not from the system"
  HELD "the image brings it"
  UNASKED "Ubuntu's, with repairs of its own, which this number does not show"
  # no older one has built it yet
  UNCHECKED "it is a part of LINUX image, which has its digest")

scfa_tool(ANDROID ndk RELEASE 30.0.16248370
  PROOF "it compiles the simulation: recorded games on every system, bit for bit"
  NEWEST ndk
  NOTES https://github.com/android/ndk/wiki
  UNASKED "Google's, which OSV does not have. Its clang is LLVM's"
  # android-ndk-<release>-linux.zip, which .github/actions/android-build fetches
  SHA256 linux-x64 753611f410d002cfcd3f3dc2ef49aad532089d3180b436c060a90bf0fcb64df2)

# LLVM's, as on the other systems, and not Apple's clang, which comes with Xcode and has numbers of its own. Xcode gives
# the rest, the row below, and cmake/ScfaXcode.cmake finds one whose SDK is new enough.
scfa_tool(MACOS llvm RELEASE 23.1.7
  PROOF "it compiles the simulation: recorded games on every system, bit for bit"
  NEWEST github:llvm/llvm-project
  HELD "23.1.8 came without a compiler for Windows x64, and all systems take the same release"
  TAG llvm/llvm-project llvmorg-<release>
  # LLVM has no archive for macOS of each release, and none of this one, so it is Homebrew's, by its digest: nobody needs
  # Homebrew for it. The one for macOS 15 runs on the newer ones too. Two libraries that it loads come from the archives of
  # their own packages.
  URL macos-arm64 https://ghcr.io/v2/homebrew/core/llvm/blobs/sha256:<sha256>
  URL macos-arm64-zstd https://ghcr.io/v2/homebrew/core/zstd/blobs/sha256:<sha256>
  URL macos-arm64-z3 https://ghcr.io/v2/homebrew/core/z3/blobs/sha256:<sha256>
  FOLDER macos-arm64 llvm/<release>_1/bin
  SHA256 macos-arm64 797b440e00bcd040be72a7df7cc42c438e014740f2f89cef6ba385d149ebcfcc
  SHA256 macos-arm64-zstd 7c49194de54641895c5c965446472552d4619e30170eb8fd9d10eef223919730
  SHA256 macos-arm64-z3 9d81b4530fdd9a5c98cd0874f992f960fecc1408c2f367784b6ac513706d2326)
scfa_tool(MACOS sdk RELEASE 27.3
  FREE "Xcode gives the SDK, the linker and the signing. LLVM compiles"
  NEWEST macos-sdk
  NOTES https://developer.apple.com/documentation/xcode-release-notes
  UNASKED "Apple's, which OSV does not have"
  UNCHECKED "it comes with Xcode, which Apple signs; configure compares the version")

# ---- What only does the work ----
# Newer ones give the same game.

scfa_tool(ALL cmake RELEASE 4.5.2
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:Kitware/CMake
  URL linux-x64 https://github.com/Kitware/CMake/releases/download/v<release>/cmake-<release>-linux-x86_64.tar.gz
  URL linux-arm64 https://github.com/Kitware/CMake/releases/download/v<release>/cmake-<release>-linux-aarch64.tar.gz
  URL macos-arm64 https://github.com/Kitware/CMake/releases/download/v<release>/cmake-<release>-macos-universal.tar.gz
  URL windows-x64 https://github.com/Kitware/CMake/releases/download/v<release>/cmake-<release>-windows-x86_64.zip
  FOLDER linux-x64 cmake-<release>-linux-x86_64/bin
  FOLDER linux-arm64 cmake-<release>-linux-aarch64/bin
  FOLDER macos-arm64 cmake-<release>-macos-universal/CMake.app/Contents/bin
  FOLDER windows-x64 cmake-<release>-windows-x86_64/bin
  SHA256 linux-x64 0a00a79ae6bf9f829d9b88a9b1a770db7a5d6fc188cc18cdec698916ec9c257a
  SHA256 linux-arm64 293b43e1be5c99147cdbe5eac3b217991df9da70657f45f04bf017d809faf553
  SHA256 macos-arm64 55d0cc30ab949dfa074a84cce5b90b45554ed035e032cd6470bc8dae09e86778
  SHA256 windows-x64 146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d)
scfa_tool(ALL ninja RELEASE 1.13.2
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:ninja-build/ninja
  URL linux-x64 https://github.com/ninja-build/ninja/releases/download/v<release>/ninja-linux.zip
  URL linux-arm64 https://github.com/ninja-build/ninja/releases/download/v<release>/ninja-linux-aarch64.zip
  URL macos-arm64 https://github.com/ninja-build/ninja/releases/download/v<release>/ninja-mac.zip
  URL windows-x64 https://github.com/ninja-build/ninja/releases/download/v<release>/ninja-win.zip
  SHA256 linux-x64 5749cbc4e668273514150a80e387a957f933c6ed3f5f11e03fb30955e2bbead6
  SHA256 linux-arm64 fd2cacc8050a7f12a16a2e48f9e06fca5c14fc4c2bee2babb67b58be17a607fc
  SHA256 macos-arm64 c99048673aa765960a99cf10c6ddb9f1fad506099ff0a0e137ad8960a88f321b
  SHA256 windows-x64 07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65)
# An older ccache ignores a setting that it does not know, and says nothing. Before RELEASE is lowered, its source has to
# show that it knows all that cmake/ScfaCompilerCache.cmake, cmake/ScfaCompile.sh and cmake/ScfaCompile.h set.
scfa_tool(ALL ccache RELEASE 4.14.4
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:ccache/ccache
  URL linux-x64 https://github.com/ccache/ccache/releases/download/v<release>/ccache-<release>-linux-x86_64-musl-static.tar.xz
  URL linux-arm64 https://github.com/ccache/ccache/releases/download/v<release>/ccache-<release>-linux-aarch64-musl-static.tar.xz
  URL macos-arm64 https://github.com/ccache/ccache/releases/download/v<release>/ccache-<release>-darwin.tar.gz
  URL windows-x64 https://github.com/ccache/ccache/releases/download/v<release>/ccache-<release>-windows-x86_64.zip
  FOLDER linux-x64 ccache-<release>-linux-x86_64-musl-static
  FOLDER linux-arm64 ccache-<release>-linux-aarch64-musl-static
  FOLDER macos-arm64 ccache-<release>-darwin
  FOLDER windows-x64 ccache-<release>-windows-x86_64
  SHA256 linux-x64 fd8e69ccb112308b60e4d2af96dab4f862f92118d115a10510bd6bfd8f52285b
  SHA256 linux-arm64 d8b20d0a43eba8c22b83c6a22ab5f752493f9daf510fc5c1439231ec622b36fb
  SHA256 macos-arm64 de1429cbcd37d761c5b01153aa99f6f7df7b9a6796d0bd6661bea72782954c72
  SHA256 windows-x64 e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e)
scfa_tool(ALL python RELEASE 3.15.3
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST python-standalone
  NOTES https://docs.python.org/3/whatsnew/changelog.html
  TAG python/cpython v<release>
  JUDGED PSF-2026-54 "a second answer behind the first one: urllib.request, which our scripts call, closes after each"
  JUDGED PSF-2026-56 "in ssl.get_server_certificate, which nothing here calls"
  # The builds of Python that uv installs. The jobs take theirs with actions/setup-python, which compares no digest: it only
  # runs scripts there, and what draws the pictures is pillow and numpy, which have digests.
  URL linux-x64 https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-<release>+20261215-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz
  URL linux-arm64 https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-<release>+20261215-aarch64-unknown-linux-gnu-install_only_stripped.tar.gz
  URL macos-arm64 https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-<release>+20261215-aarch64-apple-darwin-install_only_stripped.tar.gz
  URL windows-x64 https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-<release>+20261215-x86_64-pc-windows-msvc-install_only_stripped.tar.gz
  FOLDER linux-x64 python/bin
  FOLDER linux-arm64 python/bin
  FOLDER macos-arm64 python/bin
  FOLDER windows-x64 python
  SHA256 linux-x64 8b24d2ebd7326059c68fabc9101526523421fc54b3a56e89e77b113111677da5
  SHA256 linux-arm64 f3cc37a6c2bc9e6e7b1dbae6c4b831a9c40721e06030b8421d0dc1669057e46d
  SHA256 macos-arm64 84b278fa787bc1df60ca98b94e717170ac663718e63e0babaa5777d152578646
  SHA256 windows-x64 54093039080d089b12c3f769ce81cbe7f5b1508de1b228acd9f336d5d41d01ae)
# Runs the checks of .github/scripts.
scfa_tool(ALL node RELEASE 26.15.1
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST node
  NOTES https://nodejs.org/en/blog/release
  TAG nodejs/node v<release>
  URL linux-x64 https://nodejs.org/dist/v<release>/node-v<release>-linux-x64.tar.xz
  FOLDER linux-x64 node-v<release>-linux-x64/bin
  SHA256 linux-x64 382e7f8a496c242fcfa2063d23d7904cb5b0629a6cb059e26548f047511e41ae)
# These two draw the pictures of the interface (tools/ui-textures), so they decide the bytes of scfa-ui.nx2.
scfa_tool(ALL pillow RELEASE 13.0.0
  FREE "draws the pictures of our own interface"
  NEWEST pypi:pillow
  JUDGED GHSA-rr9w-vmjp-9cg9 "in ImageMath, which nothing here calls"
  SHA256 pypi-linux-x64 8f36aa77f74b14a2103622b196402c71330e4e7cf4122ee45c854e9a01e0eecf
  SHA256 pypi-macos-arm64 04a63720f79e22fd54d897c233a68314c50ca0603360f54ce2bd5db8f0f43782
  SHA256 pypi-windows-x64 d4737f50d23ddd11d6685faacbb9252887dde0bc7997127757247983d74399d6)
scfa_tool(ALL numpy RELEASE 2.5.5
  FREE "draws the pictures of our own interface"
  NEWEST pypi:numpy
  SHA256 pypi-linux-x64 9c3e1ac3cd5d3329f4d38709ff4c21f0621bbe8779c094d6de8ec8347246fcdc
  SHA256 pypi-macos-arm64 d0c7c0dfabdcb7cde080b7c9ef301c7533e90110198b39965141a903c7dddcf8
  SHA256 pypi-windows-x64 ae9cfe4e985139c5f2db69d4310de7348bd0abc02cfdc06991c4419065f6fdca)
# Each release formats some lines in another way, so `scfa format` and the workflow take the same one.
scfa_tool(ALL clang-format RELEASE 23.1.8
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST pypi:clang-format
  SHA256 pypi-linux-x64 c19d177badee30701cdfc7d943102a806bf8455bd5061efda2082f68752ef843
  SHA256 pypi-macos-arm64 d2cf4a9b154dbd47f7524b534e2886a1e4b51f098257aac90a6e859155f08e83
  SHA256 pypi-windows-x64 3d78c191de383c77c5e43d7405e15a2851220a1e2b99fb8626033612556d35f7)
scfa_tool(ALL actionlint RELEASE 1.7.12
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:rhysd/actionlint
  TAG rhysd/actionlint v<release>
  SHA256 linux-arm64 325e971b6ba9bfa504672e29be93c24981eeb1c07576d730e9f7c8805afff0c6
  SHA256 linux-x64 8aca8db96f1b94770f1b0d72b6dddcb1ebb8123cb3712530b08cc387b349a3d8
  SHA256 macos-arm64 aba9ced2dee8d27fecca3dc7feb1a7f9a52caefa1eb46f3271ea66b6e0e6953f
  SHA256 windows-arm64 cadcf7ea4efe3a68728893813643cebe1185e5b1d4be5b96245f65c9a4d5ea41
  SHA256 windows-x64 6e7241b51e6817ea6a047693d8e6fed13b31819c9a0dd6c5a726e1592d22f6e9)
scfa_tool(ALL yamlfmt RELEASE 0.21.0
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:google/yamlfmt
  TAG google/yamlfmt v<release>
  SHA256 linux-arm64 5b2689c963b177271330c5ce8ca7396751107e5a826be46f03d2cb9b6f0c7784
  SHA256 linux-x64 1f300d9257b232bb3b541d7fb1b0e6b3c121bcbab381c86cd38cb8722be8a566
  SHA256 macos-arm64 4b417ecb94339d57e4c122ecc948c1a00fe328b5853266de9806e652a92858fa
  SHA256 windows-arm64 c1e64d1c72ca8986bc5b8c8edd4ec89f0627804e7e08f8de9f4b484cb5cad897
  SHA256 windows-x64 07f80ce5d741eb4b0a9380ac78a19c7cb5bd44e2a9a47a5a04839e3ba54dd463)
scfa_tool(ALL typescript RELEASE 7.1.2
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST npm:typescript
  URL linux-arm64 https://registry.npmjs.org/@typescript/typescript-linux-arm64/-/typescript-linux-arm64-<release>.tgz
  URL linux-x64 https://registry.npmjs.org/@typescript/typescript-linux-x64/-/typescript-linux-x64-<release>.tgz
  URL macos-arm64 https://registry.npmjs.org/@typescript/typescript-darwin-arm64/-/typescript-darwin-arm64-<release>.tgz
  URL windows-arm64 https://registry.npmjs.org/@typescript/typescript-win32-arm64/-/typescript-win32-arm64-<release>.tgz
  URL windows-x64 https://registry.npmjs.org/@typescript/typescript-win32-x64/-/typescript-win32-x64-<release>.tgz
  SHA256 linux-arm64 4a04ab4ee5df406b2de7fa09e8c32bdb6992d759cb7d646e176e19bbd8f2d7ea
  SHA256 linux-x64 aebf2043dea481bfe914e5c5243c3cd988ab3b390a412340de0f96583938e866
  SHA256 macos-arm64 2b7fe05be9042551561fe37c9e5e9056d2dd44682593e236246a99c45698e673
  SHA256 windows-arm64 48b913856b0a9dc61c41e755db47c19b41d32b39eb07200617aee8ee173b4646
  SHA256 windows-x64 8b337c0f12bdd65c6377bee8a9457e0f9ad5684d738601af0557de550f4b6b66)
scfa_tool(ALL PSScriptAnalyzer RELEASE 1.25.0
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:PowerShell/PSScriptAnalyzer
  TAG PowerShell/PSScriptAnalyzer <release>
  SHA256 any 14e634c828eb98efb9f40b2918ba90f139ed5eccdf663a2a747736d996995d60)
# For the tests of the game hosting, as the deployment has it.
scfa_tool(ALL redis RELEASE redis:7.4.12@sha256:19f8c410eb398a34e767a57c9fd37cb9fb6e8c7b34439db8e8b856d861c10669
  FREE "the servers beside the game, which reach no simulation"
  HELD "the servers run this major release"
  TAG redis/redis <version>)

# ---- The systems of the players, and what the Android app is made for ----

# For Gradle and what else is written in Java. The computers of GitHub have it.
scfa_tool(ALL java RELEASE 17
  FREE "builds or checks, and is in nothing that a player gets"
  HELD "the oldest one that the Android plugin of Gradle takes, and the level of the app's Java"
  UNASKED "the one that a computer brings, whose release nobody here knows"
  UNCHECKED "a computer brings its own, and nothing here downloads one")
# What the app is compiled with, and the newest Android whose changes of behaviour it takes (compileSdk and targetSdk).
scfa_tool(ANDROID sdk RELEASE 37.2
  FREE "the app around the game"
  NEWEST android-sdk
  NOTES https://developer.android.com/about/versions
  HELD "a newer target changes how the app behaves: raised alone, with the app looked at on a phone"
  UNASKED "a level of Android's functions, not a program"
  UNCHECKED "the SDK manager of Google fetches it and compares its own list of digests")
# Android 13: its Vulkan loader is the first at 1.3, which the renderer asks for (CreateInstance in DeviceVulkan.cpp).
scfa_tool(ANDROID oldest-android RELEASE 33
  FREE "which phones the app starts on, nothing that it computes"
  HELD "the oldest system that the players' phones have decides it"
  UNASKED "a version that players have, not a program"
  UNCHECKED "a version that players have, not a program")
# Android 8.0: the programs call no function of bionic that is newer. A higher level would let the code call the ones it
# goes without now (platform/posix/Backtrace.h, SystemPosix.cpp's thread affinity, remote/net/Handshake.cpp's random
# bytes).
scfa_tool(ANDROID oldest-bionic RELEASE 26
  FREE "which phones the app starts on, nothing that it computes"
  HELD "the oldest functions of the system that the code is written for decide it"
  UNASKED "a version that players have, not a program"
  UNCHECKED "a version that players have, not a program")
scfa_tool(MACOS oldest-macos RELEASE 14.0
  FREE "which systems the game starts on, nothing that it computes"
  HELD "the oldest libc++ of the system with all of C++23 that the engine uses (to_chars of floating point, format)"
  UNASKED "a version that players have, not a program"
  UNCHECKED "a version that players have, not a program")

# ---- The game whose replays the workflows play ----
# Inputs of a workflow cannot read a file, so the workflows write these too, and the tests compare them.

scfa_tool(ALL faf-game RELEASE 3841
  PROOF "its replays have to play with the original checksums"
  HELD "faf-game-version.yml asks each day"
  UNASKED "a number of recorded games, not a program"
  UNCHECKED "a number of recorded games, not a program")
# tests/replay_sets keeps the hashes of calls that games of this version made.
scfa_tool(ALL faf-game-of-call-hashes RELEASE 3835
  PROOF "hashes of the calls recorded anew with the newer game"
  HELD "the stored hashes were recorded with it"
  UNASKED "a number of recorded games, not a program"
  UNCHECKED "a number of recorded games, not a program")

# ---- The computers of GitHub that the workflows run on ----
# GitHub chooses the computer and its image before it reads any file, so a workflow writes these itself, as it does with
# LINUX image and ALL redis. The tests hold each such copy to the row here (tests/launch/ToolRules.cpp).

# The headers and static libraries of the release builds. A build of your own takes the toolset of its prompt.
# All three numbers: a package with the version of a release takes this very one, and is refused for each other.
scfa_tool(WINDOWS msvc RELEASE 14.44.35207
  PROOF "it compiles the simulation: recorded games on every system, bit for bit"
  HELD "a newer one compiles the simulation anew; the image of the row runner has this one too"
  UNASKED "Microsoft's, which OSV does not have"
  UNCHECKED "Microsoft's installer fetches it and compares its own digests")
scfa_tool(WINDOWS runner RELEASE windows-2025
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST runner:windows
  NOTES https://github.com/actions/runner-images/releases
  UNASKED "GitHub's own computer, which GitHub brings up to date"
  UNCHECKED "GitHub starts its own computer by this name")
scfa_tool(LINUX runner RELEASE ubuntu-26.04
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST runner:ubuntu
  NOTES https://github.com/actions/runner-images/releases
  UNASKED "GitHub's own computer, which GitHub brings up to date"
  UNCHECKED "GitHub starts its own computer by this name")
scfa_tool(LINUX runner-arm64 RELEASE ubuntu-26.04-arm
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST runner:ubuntu
  NOTES https://github.com/actions/runner-images/releases
  UNASKED "GitHub's own computer, which GitHub brings up to date"
  UNCHECKED "GitHub starts its own computer by this name")
# For what needs only git and a script. GitHub raises it by itself.
scfa_tool(LINUX runner-any RELEASE ubuntu-latest
  FREE "builds or checks, and is in nothing that a player gets"
  HELD "its name stays the same"
  UNASKED "GitHub's own computer, which GitHub brings up to date"
  UNCHECKED "GitHub starts its own computer by this name")
# GitHub names the machine with macOS 27 after its Xcode.
scfa_tool(MACOS runner RELEASE xcode-27
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST runner:macos
  NOTES https://github.com/actions/runner-images/releases
  UNASKED "GitHub's own computer, which GitHub brings up to date"
  UNCHECKED "GitHub starts its own computer by this name")

# ---- The libraries, and what else a build downloads ----
# scfa_library(<name> RELEASE <the release, or the commit where a project makes none>
#   NEWEST, HELD: as above. pin:<library>:<path> is the commit that this library's release names there
#   LICENSE "<its licence>"
#   TEXT <the systems whose package holds the library, with commas, or all> <the file with the licence, below dependencies/>
#   UNTOLD "<why no package holds such a file>", in place of TEXT
#   FOR "<what it does here>"
#   PATCH <a file of dependencies/patches, without .patch; in the order of the lines>
#   URL <address; <release> stands for the release, <short> for the first 8 digits of a commit>
#   MIRROR <another address of the same file>
#   FOLDER <the one that the archive has inside, without it none>
#   FILE <its name in the cache, without it the one in the address>
#   SHA256 any <digest>
#   SUBMODULE <its folder>   COMMIT <the one that git has for it>, in place of an address and a digest)
#
# cmake/ScfaDependencies.cmake puts each into dependencies/<name>. One that comes as several downloads has the folder's
# name as the first word of URL, FOLDER, FILE and SHA256. The last ones in the list have readers of their own.

scfa_library(SDL3 RELEASE 3.4.22
  FREE "the window, input and sound of the system, no file of the game"
  NEWEST github:libsdl-org/SDL
  LICENSE "zlib"
  TEXT all SDL3/LICENSE.txt
  FOR "the client's window, input, clipboard, dialogs and the renderer of the developer windows, on every system"
  PATCH sdl3_scfa_android_background
  PATCH sdl3_scfa_leave_own_mode
  URL https://github.com/libsdl-org/SDL/releases/download/release-<release>/SDL3-<release>.tar.gz
  FOLDER SDL3-<release>
  SHA256 any 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
scfa_library(imgui RELEASE 1.93.1-docking
  FREE "the windows of the editor and of the tools"
  NEWEST github:ocornut/imgui
  LICENSE "MIT"
  TEXT all imgui/LICENSE.txt
  FOR "the panels of the map editor and the developer windows. The docking branch"
  URL https://github.com/ocornut/imgui/archive/refs/tags/v<release>.tar.gz
  FOLDER imgui-<release>
  FILE imgui-v<release>.tar.gz
  SHA256 any 055a0b9023905e7ad9c0852706a7b19ca4cc8a34e56f4b25732edb9d8efda961)
scfa_library(zlib RELEASE 1.4
  PROOF "old and new unpack each entry of the archives of the game and of FAF to the same bytes: the simulation reads those alone, and the format (RFC 1951) fixes them. Packed bytes may differ, as nothing compares them"
  NEWEST github:madler/zlib
  LICENSE "zlib"
  TEXT all zlib/LICENSE
  FOR "the game's archives and packed data"
  SUBMODULE dependencies/zlib
  COMMIT 99623ef7097352da7993ba614161fd6a311e046e)
scfa_library(ffmpeg RELEASE 9.1
  PROOF "old and new decode each movie of the game to the same pictures and sound, or the difference is explained and each kind of movie looked at"
  NEWEST files:https://ffmpeg.org/releases/ffmpeg-
  NOTES https://github.com/FFmpeg/FFmpeg/blob/master/Changelog
  LICENSE "LGPL-2.1-or-later"
  TEXT all ffmpeg/LICENSE.md
  TEXT all ffmpeg/COPYING.LGPLv2.1
  FOR "the movies, in place of CRI Sofdec and ADX. docs/graphics/SCFA_SFD_COMPATIBILITY.md has its configuration"
  TAG FFmpeg/FFmpeg n<release>
  JUDGED CVE-2026-156392,CVE-2026-156393,CVE-2026-156394,CVE-2026-156395,CVE-2026-156396,CVE-2026-156397 "in libavfilter, which is not built"
  JUDGED CVE-2026-156398,CVE-2026-156401,CVE-2026-156402,CVE-2026-156403,CVE-2026-156404,CVE-2026-156405 "in libavfilter, which is not built"
  JUDGED CVE-2026-156406,CVE-2026-156408,CVE-2026-156411,CVE-2026-156412,CVE-2026-156416 "in libavfilter, which is not built"
  JUDGED CVE-2026-58049 "in the RASC decoder, which is not built"
  JUDGED CVE-2026-155675 "in the setts bitstream filter, which is not built"
  JUDGED CVE-2026-150646 "needs parameters for the scaler. FfmpegSfdDecoder.cpp gives none, and scales bilinear"
  JUDGED CVE-2026-137076 "needs one decoder for two viewers. FfmpegSfdDecoder.cpp opens one for each movie"
  URL https://ffmpeg.org/releases/ffmpeg-<release>.tar.xz
  FOLDER ffmpeg-<release>
  SHA256 any 1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
  # Of what cmake/deps/ffmpeg/generated was made from. Generate.cmake there writes it, and nobody by hand.
  SHA256 generated 1657fffeef2026d1137fc732c00d6e8aeb88881a1fb97ed42859a6a7e38a175c)
scfa_library(FX11 RELEASE bec3b8fcd8849fcfe0125fbd1a62927e2ada99cc
  FREE "drawing alone"
  HELD "the last commit: Microsoft has closed the project"
  LICENSE "MIT"
  TEXT windows FX11/LICENSE
  FOR "effects in Direct3D 11"
  SUBMODULE dependencies/FX11
  COMMIT bec3b8fcd8849fcfe0125fbd1a62927e2ada99cc)
scfa_library(vulkan RELEASE 1.4.372
  FREE "drawing alone"
  NEWEST tags:KhronosGroup/Vulkan-Headers:v
  LICENSE "Apache-2.0 or MIT"
  TEXT all vulkan/LICENSES/Apache-2.0.txt
  TEXT all vulkan/LICENSES/MIT.txt
  FOR "the headers of Vulkan"
  SUBMODULE dependencies/vulkan
  COMMIT b32b336a4e540ca06c830c48deee337b6f5bca20)
scfa_library(libplum RELEASE 0.6.0
  PROOF "a match between this release and the one before it: players of both have to connect"
  NEWEST github:paullouisageneau/libplum
  LICENSE "MPL-2.0"
  TEXT all libplum/LICENSE
  FOR "port mapping on the router (UPnP-IGD, NAT-PMP, PCP) for a game that the player hosts"
  PATCH libplum_scfa_permanent_lease
  URL https://github.com/paullouisageneau/libplum/archive/refs/tags/v<release>.tar.gz
  FOLDER libplum-<release>
  FILE libplum-<release>.tar.gz
  SHA256 any f8b2290f94b5b38ab26f5b07cb8204eb3af218adbf434a9f0a227e90d80a320c)
scfa_library(libjuice RELEASE 1.7.6
  PROOF "a match between this release and the one before it: players of both have to connect"
  NEWEST github:paullouisageneau/libjuice
  LICENSE "MPL-2.0"
  TEXT all libjuice/LICENSE
  FOR "the ICE agent of src/netlink, and that of libdatachannel"
  PATCH libjuice_scfa_turn_release
  PATCH libjuice_scfa_consent_requests
  PATCH libjuice_scfa_skip_private_relay_pairs
  URL https://github.com/paullouisageneau/libjuice/archive/refs/tags/v<release>.tar.gz
  FOLDER libjuice-<release>
  FILE libjuice-<release>.tar.gz
  SHA256 any eeff67ebd5c163e219d93dc1957ec0c60bf9d9e3df5fcf4e7560fdd71d4db062)
# It names libjuice too, and gets the row above: their public headers have to be the same.
scfa_library(libdatachannel RELEASE 0.25.0
  PROOF "a match between this release and the one before it: players of both have to connect"
  NEWEST github:paullouisageneau/libdatachannel
  LICENSE "MPL-2.0"
  TEXT all libdatachannel/LICENSE
  FOR "the data channels of WebRTC, without media and WebSocket"
  PATCH libdatachannel_scfa_algorithm_include
  URL https://github.com/paullouisageneau/libdatachannel/archive/refs/tags/v<release>.tar.gz
  FOLDER libdatachannel-<release>
  FILE libdatachannel-<release>.tar.gz
  SHA256 any 319a49bce81255bbac4ee28d1e3a8e12b1466030705319de4a4ed566541dc34a)
scfa_library(usrsctp RELEASE 6a768c4618ca2442cfda21064075f84ff94c1863
  PROOF "a match between this release and the one before it: players of both have to connect"
  NEWEST pin:libdatachannel:deps/usrsctp
  LICENSE "BSD-3-Clause"
  TEXT all usrsctp/LICENSE.md
  FOR "SCTP for libdatachannel, without sockets of its own"
  URL https://github.com/sctplab/usrsctp/archive/<release>.tar.gz
  FOLDER usrsctp-<release>
  FILE usrsctp-<short>.tar.gz
  SHA256 any ffa7076ee8b93d10a7048af9a45be38bf45f3b05cecfa4334c087120898be1ed)
scfa_library(plog RELEASE 94899e0b926ac1b0f4750bfbd495167b4a6ae9ef
  FREE "writes the log of libdatachannel"
  NEWEST pin:libdatachannel:deps/plog
  LICENSE "MIT"
  TEXT all plog/LICENSE
  FOR "the log of libdatachannel, headers only"
  URL https://github.com/SergiusTheBest/plog/archive/<release>.tar.gz
  FOLDER plog-<release>
  FILE plog-<short>.tar.gz
  SHA256 any 92a08bce559b5f28aa88d3fd9071567414b9f43a83fe2a05a6dd14f1da536072)
# 3.6 is the line with long support, and the one that libdatachannel is written for.
scfa_library(mbedtls RELEASE 3.6.8
  PROOF "a match between this release and the one before it: players of both have to connect"
  NEWEST github:Mbed-TLS/mbedtls@3.6
  LICENSE "Apache-2.0 or GPL-2.0-or-later, used under Apache-2.0"
  TEXT all mbedtls/LICENSE
  FOR "DTLS for libdatachannel, and TLS on Linux and Android"
  URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-<release>/mbedtls-<release>.tar.bz2
  FOLDER mbedtls-<release>
  SHA256 any bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
scfa_library(monocypher RELEASE 4.0.3
  PROOF "headless and the server link it. A match between this release and the one before it: players of both have to connect"
  NEWEST github:LoupVaillant/Monocypher
  LICENSE "BSD-2-Clause or CC0-1.0"
  TEXT all monocypher/LICENCE.md
  FOR "encrypts and signs the datagrams of the net channel (docs/network/NET_CHANNEL.md)"
  URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/<release>.tar.gz
  FOLDER Monocypher-<release>
  SHA256 any a7cbae546fbdc489bca632c3747e1ceb8ca3d4bd39e2706a0916f28ccd280e50)
# download.savannah.gnu.org does not always answer, so there are two more places.
scfa_library(freetype RELEASE 2.15.0
  FREE "draws the pictures of our own interface"
  NEWEST files:https://download.savannah.gnu.org/releases/freetype/freetype-
  NOTES https://freetype.org/index.html#news
  LICENSE "FTL"
  TEXT all freetype/LICENSE.TXT
  TEXT all freetype/docs/FTL.TXT
  FOR "reads the outlines of fonts, TrueType and CFF only"
  TAG freetype/freetype VER-<release->
  PATCH freetype_scfa_oom
  MIRROR https://download-mirror.savannah.gnu.org/releases/freetype/freetype-<release>.tar.gz
  MIRROR https://sourceforge.net/projects/freetype/files/freetype2/<release>/freetype-<release>.tar.gz/download
  URL https://download.savannah.gnu.org/releases/freetype/freetype-<release>.tar.gz
  FOLDER freetype-<release>
  SHA256 any 9186627467a616d9a9e3e574748ac0c45fa77398e6364edef3041a8ba8d92f64)
scfa_library(msdfgen RELEASE 1.13.1
  FREE "draws the pictures of our own interface"
  NEWEST github:Chlumsky/msdfgen
  LICENSE "MIT"
  TEXT all msdfgen/LICENSE.txt
  FOR "draws the glyphs of the text from these outlines"
  URL https://github.com/Chlumsky/msdfgen/archive/refs/tags/v<release>.tar.gz
  FOLDER msdfgen-<release>
  FILE msdfgen-<release>.tar.gz
  SHA256 any ad381b09ef61af235690ea96eefafd01fd35f5163bcb6ad73db7904997675b71)
scfa_library(lunasvg RELEASE 3.5.0
  FREE "draws the pictures of our own interface"
  NEWEST github:sammycage/lunasvg
  LICENSE "MIT, as the plutovg inside"
  TEXT all lunasvg/LICENSE
  TEXT all lunasvg/plutovg/LICENSE
  FOR "draws the vector pictures of the interface"
  PATCH lunasvg_scfa_blur
  URL https://github.com/sammycage/lunasvg/archive/refs/tags/v<release>.tar.gz
  FOLDER lunasvg-<release>
  FILE lunasvg-<release>.tar.gz
  SHA256 any 1abf1472ee6c4d19797916e8cc3c2e4b628e0d81178ffac60bdb0d457e32c690)
scfa_library(meshoptimizer RELEASE 1.3
  FREE "drawing alone"
  NEWEST github:zeux/meshoptimizer
  LICENSE "MIT"
  TEXT all meshoptimizer/LICENSE.md
  FOR "makes the coarser triangles of a model (ren_MeshAutoLod)"
  URL https://github.com/zeux/meshoptimizer/archive/refs/tags/v<release>.tar.gz
  FOLDER meshoptimizer-<release>
  FILE meshoptimizer-<release>.tar.gz
  SHA256 any ca4f47d451201593904b9e3067fa54b65db94bc34ab5173864950862b748a145)
scfa_library(exo2 RELEASE 182060cd38adf3cde0d22add3f8009d30bd48cde
  FREE "draws the pictures of our own interface"
  NEWEST commit:NDISCOVER/Exo-2.0
  LICENSE "OFL-1.1"
  TEXT all exo2/OFL.txt
  FOR "the face of the interface's labels and titles, packed with its OFL.txt into scfa-ui.nx2"
  URL https://github.com/NDISCOVER/Exo-2.0/archive/<release>.tar.gz
  FOLDER Exo-2.0-<release>
  FILE exo2-<short>.tar.gz
  SHA256 any d0204b85ea9d93f2cc382b79c9074dfe2d45091e74d893b3d8053a23dd2f63a5)
scfa_library(zstd RELEASE 1.6.0
  PROOF "headless and the server link it: the save of a player who comes back has to load between this release and the one before it"
  NEWEST github:facebook/zstd
  LICENSE "BSD-3-Clause"
  TEXT all zstd/LICENSE
  FOR "packs the save of a player who comes back"
  URL https://github.com/facebook/zstd/releases/download/v<release>/zstd-<release>.tar.gz
  FOLDER zstd-<release>
  SHA256 any 2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8)
scfa_library(libarchive RELEASE 3.8.12
  FREE "Android: unpacks what the app has downloaded by its digest"
  NEWEST github:libarchive/libarchive
  LICENSE "BSD-2-Clause"
  TEXT android libarchive/COPYING
  FOR "Android: reads the zip, RAR, 7z or tar that the player imports the game's files from"
  URL https://github.com/libarchive/libarchive/releases/download/v<release>/libarchive-<release>.tar.gz
  FOLDER libarchive-<release>
  SHA256 any 6f7a14d9988277aa115ef9b6c83a4aaae8e0ff0aa5861ed1e743dbd81f4d7454)
scfa_library(xz RELEASE 5.8.5
  FREE "setup and Android: unpacks what they have downloaded by its digest"
  NEWEST github:tukaani-project/xz
  LICENSE "0BSD"
  TEXT all xz/COPYING
  TEXT all xz/COPYING.0BSD
  FOR "unpacks the game's files from Steam; on Android also 7z and tar.xz, for libarchive"
  URL https://github.com/tukaani-project/xz/releases/download/v<release>/xz-<release>.tar.gz
  FOLDER xz-<release>
  SHA256 any 7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789)
# Gradle fetches it for the app (android/app/build.gradle.kts).
scfa_library(zxing RELEASE 3.6.0
  FREE "Android: reads a QR code on the setup page, no file of the game"
  NEWEST github:zxing/zxing
  TAG zxing/zxing zxing-<release>
  LICENSE "Apache-2.0"
  UNTOLD "the app holds the text of this licence already, as dxc-spirv-tools-LICENSE.txt"
  FOR "Android: the setup page's scanner of the code that a computer shows"
  URL https://repo1.maven.org/maven2/com/google/zxing/core/<release>/core-<release>.jar
  SHA256 any 79f35eddfe9d72b3a0c84324a712d6fd4c14263e34cff15cb2ab1f3fad6e5392)
scfa_library(DirectXTex RELEASE dec2026
  PROOF "each picture of the original game has to be read as before"
  NEWEST github:microsoft/DirectXTex
  LICENSE "MIT"
  TEXT all DirectXTex/LICENSE
  FOR "decodes textures where d3dx11_43.dll is missing, on the processor only"
  URL https://github.com/microsoft/DirectXTex/archive/refs/tags/<release>.tar.gz
  FOLDER DirectXTex-<release>
  FILE DirectXTex-<release>.tar.gz
  SHA256 any c51f62a75adbfa8df89c30b1a6d8c67deb8f960724195af17220bdb5a3050b10)
scfa_library(DirectXMath RELEASE jun2026
  PROOF "each picture of the original game has to be read as before"
  NEWEST github:microsoft/DirectXMath
  LICENSE "MIT"
  TEXT linux,macos,android DirectXMath/LICENSE
  FOR "the math of DirectXTex where there is no Windows SDK, headers only"
  URL https://github.com/microsoft/DirectXMath/archive/refs/tags/<release>.tar.gz
  FOLDER DirectXMath-<release>
  FILE DirectXMath-<release>.tar.gz
  SHA256 any cb46002679b16a25fd11d0a2a13f6a7c7bf9c51bf04258fb5485e5b839da8474)
scfa_library(DirectX-Headers RELEASE 1.621.0
  FREE "drawing alone"
  NEWEST github:microsoft/DirectX-Headers
  LICENSE "MIT"
  TEXT linux,macos,android DirectX-Headers/LICENSE
  FOR "the numbers of DXGI's formats and the reflection of shaders where there is no Windows SDK, headers only"
  URL https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v<release>.tar.gz
  FOLDER DirectX-Headers-<release>
  FILE DirectX-Headers-<release>.tar.gz
  SHA256 any fbf062d3ab260a94661bbeb1309701061bb1c0e6017f7708f91a1b9a0812980b)
scfa_library(stb RELEASE 21866938dc8288aec83f31bb02e655a0d3847cd7
  PROOF "each picture of the original game has to be read as before"
  NEWEST commit:nothings/stb
  LICENSE "MIT or public domain"
  TEXT linux,macos,android stb/LICENSE
  FOR "PNG, BMP and JPG where there is no WIC of Windows"
  URL https://github.com/nothings/stb/archive/<release>.tar.gz
  FOLDER stb-<release>
  FILE stb-<short>.tar.gz
  SHA256 any 53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c)
scfa_library(FAudio RELEASE 26.12
  PROOF "each sound bank of the original game has to play as before"
  NEWEST github:FNA-XNA/FAudio
  LICENSE "zlib"
  TEXT linux,macos,android FAudio/LICENSE
  FOR "XACT3 and X3DAudio, the game's sound, outside Windows"
  PATCH faudio_scfa_instance_count
  URL https://github.com/FNA-XNA/FAudio/archive/refs/tags/<release>.tar.gz
  FOLDER FAudio-<release>
  FILE FAudio-<release>.tar.gz
  SHA256 any 34686965d6bcf0199c96bff25a17b00513bb032d6340aaf9b81d74f12e4f14dc)
scfa_library(MoltenVK RELEASE 1.4.2
  FREE "drawing alone"
  NEWEST github:KhronosGroup/MoltenVK
  LICENSE "Apache-2.0"
  TEXT macos MoltenVK/LICENSE
  FOR "macOS: Vulkan over Metal, the project's own build"
  URL https://github.com/KhronosGroup/MoltenVK/releases/download/v<release>/MoltenVK-macos.tar
  FOLDER MoltenVK
  FILE MoltenVK-<release>-macos.tar
  SHA256 any f95765a6229cb7b915990a2890ce12ebe36a730b021545d3d52ae69ce4c4024e)
# All systems have the same release, so that a shader becomes the same SPIR-V. Windows and Linux on x64 take the builds of
# Microsoft; macOS, Android and Linux on ARM64 have none and compile the source, with the three commits below that this
# release names.
scfa_library(dxc RELEASE 1.10.2611
  FREE "drawing alone"
  NEWEST github:microsoft/DirectXShaderCompiler
  LICENSE "NCSA and MIT, Microsoft's own licence for its parts"
  TEXT windows dxc/LICENSE-LLVM.txt
  TEXT windows dxc/LICENCE-MIT.txt
  TEXT windows dxc/LICENSE-MS.txt
  TEXT linux-x64 dxc-linux/LICENSE-LLVM.txt
  TEXT linux-x64 dxc-linux/LICENSE-MS.txt
  TEXT macos,android,linux-arm64 dxc-source/LICENSE.TXT
  TEXT macos,android,linux-arm64 dxc-source/ThirdPartyNotices.txt
  FOR "compiles the shaders"
  URL dxc https://github.com/microsoft/DirectXShaderCompiler/releases/download/v<release>/dxc_2026_11_26.zip
  SHA256 dxc c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113
  URL dxc-linux https://github.com/microsoft/DirectXShaderCompiler/releases/download/v<release>/linux_dxc_2026_11_25.x86_x64.tar.gz
  SHA256 dxc-linux 71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005
  URL dxc-source https://github.com/microsoft/DirectXShaderCompiler/archive/refs/tags/v<release>.tar.gz
  FOLDER dxc-source DirectXShaderCompiler-<release>
  FILE dxc-source DirectXShaderCompiler-<release>.tar.gz
  SHA256 dxc-source 52fa48dad10bed4e995ff78d1336a6497501b5e8c219bf91e968207d65dbee99)
scfa_library(dxc-spirv-headers RELEASE fb1379425b16e58dcbdda7be0f8604a7f5cdce78
  FREE "drawing alone"
  NEWEST pin:dxc:external/SPIRV-Headers
  LICENSE "MIT"
  TEXT macos,android,linux-arm64 dxc-spirv-headers/LICENSE
  FOR "the headers of SPIR-V for dxc-source"
  URL https://github.com/KhronosGroup/SPIRV-Headers/archive/<release>.tar.gz
  FOLDER SPIRV-Headers-<release>
  FILE SPIRV-Headers-<short>.tar.gz
  SHA256 any 392a1bdee677e72186fa1bebca50231bc66a3c266ea3288a8aec5f2ff61e0074)
scfa_library(dxc-spirv-tools RELEASE 340b4c41f92610d914abbf3754ba2354856a580f
  FREE "drawing alone"
  NEWEST pin:dxc:external/SPIRV-Tools
  LICENSE "Apache-2.0"
  TEXT macos,android,linux-arm64 dxc-spirv-tools/LICENSE
  FOR "checks and optimizes SPIR-V for dxc-source"
  URL https://github.com/KhronosGroup/SPIRV-Tools/archive/<release>.tar.gz
  FOLDER SPIRV-Tools-<release>
  FILE SPIRV-Tools-<short>.tar.gz
  SHA256 any ce7f4ac10730bd3efe0df201dcb0a2c7b058aef5342f1cbce9b704833cc78859)
scfa_library(dxc-directx-headers RELEASE 980971e835876dc0cde415e8f9bc646e64667bf7
  FREE "drawing alone"
  NEWEST pin:dxc:external/DirectX-Headers
  LICENSE "MIT"
  TEXT macos,android,linux-arm64 dxc-directx-headers/LICENSE
  FOR "the headers of Direct3D for dxc-source"
  URL https://github.com/microsoft/DirectX-Headers/archive/<release>.tar.gz
  FOLDER DirectX-Headers-<release>
  FILE DirectX-Headers-<short>.tar.gz
  SHA256 any b5a4b6d8806ff7f29f19879f83d015dbe8740676d4ca0b48647a789cc7773c4e)
# An installed one is taken first. SHA256 contents: of the Include and Lib folders that come out of the installer.
scfa_library(dxsdk RELEASE jun10
  PROOF "each sound bank of the original game plays as before"
  HELD "the last one: Microsoft has ended it"
  LICENSE "Microsoft's, which forbids to pass it on. LEGAL.md has the permission to link it"
  UNTOLD "its headers and libraries bring none. LEGAL.md, which each package holds, names it"
  UNASKED "Microsoft's, which OSV does not have"
  FOR "Windows: D3DX9, XACT3 and X3DAudio"
  URL https://download.microsoft.com/download/A/E/7/AE743F1F-632B-4809-87A9-AA1BB3458E31/DXSDK_Jun10.exe
  SHA256 any 705271dc83bfee54d9b94e028426e288d5f070784b7446d164f48ecfbb2a02cb
  SHA256 contents f89eaea8edc4572e4caf3285f82ebc7f7fbe352d640eea0cb20ff9a9adb30e96)
scfa_library(googletest RELEASE 1.18.0
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:google/googletest
  LICENSE "BSD-3-Clause"
  UNTOLD "only the tests hold it"
  FOR "the tests, without gmock"
  URL https://github.com/google/googletest/archive/refs/tags/v<release>.tar.gz
  FOLDER googletest-<release>
  FILE googletest-<release>.tar.gz
  SHA256 any 6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5)
# Both parts speak the protocol of one release, so they go up together.
scfa_library(tracy RELEASE 0.15.1
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:wolfpld/tracy
  LICENSE "BSD-3-Clause"
  UNTOLD "only a profile build holds it, and nobody publishes one"
  FOR "SCFA_ENABLE_TRACY: tracy is the part in the game, tracy-profiler the Windows program that run_tracy.bat starts"
  URL tracy https://github.com/wolfpld/tracy/archive/refs/tags/v<release>.tar.gz
  FOLDER tracy tracy-<release>
  FILE tracy tracy-<release>.tar.gz
  SHA256 tracy a76f40ad734dcbf1f0fcb9b010b20be7aa61799ccd1f0cfd9204d741055625a4
  URL tracy-profiler https://github.com/wolfpld/tracy/releases/download/v<release>/windows-<release>.zip
  FILE tracy-profiler tracy-profiler-<release>.zip
  SHA256 tracy-profiler 1fd17683dc6b3abe9fab5c61fb9a65d1b752ba642eab4c47fa4096bac9ef6443)
# cmake/ScfaFafUidKey.cmake reads a key out of this program, at a place that belongs to this release.
scfa_library(faf-uid RELEASE 4.0.7
  FREE "signs in to FAF"
  NEWEST github:FAForever/uid
  LICENSE "GPL-3.0"
  UNTOLD "the game holds the key alone, no part of the program"
  FOR "FAF's public key for the sign-in"
  URL https://github.com/FAForever/uid/releases/download/v<release>/faf-uid.exe
  FILE faf-uid-v<release>.exe
  SHA256 any b9ceaa71dad26c0eb8472c63d4dd27ab7328ffd941407c78d7bfddd90933c337)
# The effect files that FAF's game brings, which our own changes are applied to when it starts. Tests do the same with
# these copies (tests/StockEffects.h), so a raise shows whether each change still fits.
scfa_library(faf-effects RELEASE 3841
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST github:FAForever/fa
  LICENSE "of the original game"
  UNTOLD "only the tests read them, and nothing of them is stored here"
  UNASKED "texts that the tests read, not a program"
  FOR "the tests of our changes to the game's effect files (cmake/ScfaStockEffects.cmake)"
  URL mesh.fx https://raw.githubusercontent.com/FAForever/fa/<release>/effects/mesh.fx
  FILE mesh.fx faf-<release>-mesh.fx
  SHA256 mesh.fx d9739a0941b4511fd186048076fff7369c3cd91d3d23c717b6547f7d6ddf8e54
  URL terrain.fx https://raw.githubusercontent.com/FAForever/fa/<release>/effects/terrain.fx
  FILE terrain.fx faf-<release>-terrain.fx
  SHA256 terrain.fx 047fccefa96e8a049829ef999dda2048aa193119adc409d7676426b24c99d2b5
  URL water2.fx https://raw.githubusercontent.com/FAForever/fa/<release>/effects/water2.fx
  FILE water2.fx faf-<release>-water2.fx
  SHA256 water2.fx 7262435ea3106c7031e659559f1715f1893eb993e8d793d70ae26cbc7315c2df
  URL particle.fx https://raw.githubusercontent.com/FAForever/fa/<release>/effects/particle.fx
  FILE particle.fx faf-<release>-particle.fx
  SHA256 particle.fx 0dd7cd7c0e418c7657063a3df1b0b997f2fcc127ac15efb21cb83665018a7c8f
  URL frame.fx https://raw.githubusercontent.com/FAForever/fa/<release>/effects/frame.fx
  FILE frame.fx faf-<release>-frame.fx
  SHA256 frame.fx 7e5f74b49498ba938cc726c112d5d0c87ea1ddb8c225e42a2138623a38358387)
# FAF's map generator is a Java program, and Android has no Java. MojoLauncher builds it for memory pages of
# 16 KB, and keeps the files in its repository. This release is OpenJDK 25.0.5; FoldCraftLauncher has 25.0.6, for pages
# of 4 KB alone.
scfa_library(map-java RELEASE faac2844d29d8d1419bf8bd9e291317641dbca47
  PROOF "the maps that it makes have to be the same for every player of a match"
  NEWEST commit:MojoLauncher/jre-download:components/jre-25
  LICENSE "GPL-2.0 with Classpath exception"
  UNTOLD "it brings its own notices, which android/map_java.py packs with it"
  FOR "Android: runs the map generator (android/map_java.py)"
  URL universal https://raw.githubusercontent.com/MojoLauncher/jre-download/<release>/components/jre-25/universal.tar.xz
  SHA256 universal b499d888d76a9c5d8fa16dad6515db3b3a706446c79d3bad5981f84cf09f3fab
  URL bin-arm64 https://raw.githubusercontent.com/MojoLauncher/jre-download/<release>/components/jre-25/bin-arm64.tar.xz
  SHA256 bin-arm64 d72f8a4a6d48b170ee26638aa3c31970518cbc2af809df1eed024c5882fb7e09
  URL bin-x86_64 https://raw.githubusercontent.com/MojoLauncher/jre-download/<release>/components/jre-25/bin-x86_64.tar.xz
  SHA256 bin-x86_64 36084873a2cecb700c396012c4d9aa92e83197668b8aef55b7d422e1859810f0)
# The browser of whoever reads the website fetches it (tools/docs/website.py).
scfa_library(mermaid RELEASE 13.0.0
  FREE "builds or checks, and is in nothing that a player gets"
  NEWEST npm:mermaid
  LICENSE "MIT"
  UNTOLD "only the website loads it"
  FOR "draws the diagrams of the documents on the website"
  URL https://cdn.jsdelivr.net/npm/mermaid@<release>/dist/mermaid.min.js
  SHA256 any bf855332d909c8a5ec994c173e012110dea009ff1fc5d562cd736a76d4971bc5)
# The jars of the client's own JavaFX, which the adapter's log needs (tools/netcompare/Dockerfile).
scfa_library(netlab-javafx RELEASE 25
  FREE "a trial of the network beside the game"
  HELD "the one that FAF's client brings"
  LICENSE "GPL-2.0 with Classpath exception"
  UNTOLD "only the network lab holds it"
  UNASKED "OSV has no id of JavaFX"
  FOR "the network lab: a part of FAF's ICE adapter"
  URL javafx-base https://repo1.maven.org/maven2/org/openjfx/javafx-base/<release>/javafx-base-<release>-linux.jar
  SHA256 javafx-base 32425946bb8b8db0717cfa2fb2e00e21cd489f35b9662b6faca18b615a4a9669
  URL javafx-graphics https://repo1.maven.org/maven2/org/openjfx/javafx-graphics/<release>/javafx-graphics-<release>-linux.jar
  SHA256 javafx-graphics 3e518bc17ee558559a2ac58a5f7fd452615108d9d5088f65b13bee9399c3722b
  URL javafx-controls https://repo1.maven.org/maven2/org/openjfx/javafx-controls/<release>/javafx-controls-<release>-linux.jar
  SHA256 javafx-controls 37355e4d91c67e88fd9815f601e6ac5b55ddde9f5e9b93fc8f4aa04577e691d3
  URL javafx-fxml https://repo1.maven.org/maven2/org/openjfx/javafx-fxml/<release>/javafx-fxml-<release>-linux.jar
  SHA256 javafx-fxml 394ae32f64c122c14fbd10ef49bdde7dbb05569b7ab8e7f9f170c81924b95a2b)

# ---- The images of the servers ----
# scfa_image(<name> RELEASE <image>:<tag>@<digest>
#   NEWEST, HELD: as above. tool-updates.yml also asks whether the tag has another digest by now, as after a cure of a hole
#   FOR "<what runs in it>")
#
# Docker, Compose and Kubernetes read no other file, so each FROM and `image:` in tools is a copy, which a test compares
# with the row (tests/launch/VersionRules.cpp).

# The `go` line of tools/go.mod is a copy too. A Go that is older fetches this one by itself.
scfa_image(go RELEASE golang:1.27.5-alpine@sha256:8a75a689dd0c842764e6df05ff6d8a06fd2c2824f3668352f747bef28e6b39fa
  FREE "the servers beside the game, which reach no simulation"
  NEWEST go
  NOTES https://go.dev/doc/devel/release
  UNASKED "OSV has Go's library as a package of Go, a form that this look does not ask in"
  FOR "builds the programs of tools/cmd")
scfa_image(distroless RELEASE gcr.io/distroless/static-debian13:nonroot@sha256:8ce6dd87e9823c5b48dcfb2c8604714ccb351ce59607327bcc4957448da279b5
  FREE "the servers beside the game, which reach no simulation"
  NEWEST debian
  NOTES https://www.debian.org/releases/
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "mpemu-server (tools/deploy): nothing but the program")
scfa_image(server RELEASE ubuntu:26.04@sha256:a8417def3fc37c2d8cf513fe69ef871d415a45a27847779fae461c5047710edd
  PROOF "the C library of this image plays the simulation: recorded games in it"
  NEWEST ubuntu-lts
  NOTES https://documentation.ubuntu.com/release-notes/
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "the dedicated server (tools/server-image)")
scfa_image(alpine RELEASE alpine:3.25.1@sha256:deacde40308b959536d03736c06b3d40e090189155a25fe244ec5c606cf9dc2e
  FREE "the servers beside the game, which reach no simulation"
  NEWEST docker:library/alpine
  NOTES https://alpinelinux.org/releases/
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "desync-diff in Kubernetes (tools/desync-server)")
scfa_image(otel-collector RELEASE otel/opentelemetry-collector-contrib:0.167.0@sha256:f563e1c93442c64c14b6922c9ec92ef611b74af509987e17014e685d64f2b8d0
  FREE "the servers beside the game, which reach no simulation"
  NEWEST github:open-telemetry/opentelemetry-collector-releases
  TAG open-telemetry/opentelemetry-collector-contrib v<version>
  FOR "receives the records of a desync (tools/desync-server)")
# Without a number behind 25 its tag follows the cures of that Java, which tool-updates.yml sees by the digest.
scfa_image(netlab-java RELEASE eclipse-temurin:25-jre-jammy@sha256:61902da0fe68cdaaf5f17c467b2caefad3fe5c82c8de7bc5a994b6d3cb32c9d0
  FREE "a trial of the network beside the game"
  HELD "the Java that FAF's ICE adapter is made for"
  UNASKED "an image of a system with Java in it, whose tag does not say the release"
  FOR "the network lab (tools/netcompare)")
# The Linuxes on which each package of a release is loaded, with LINUX image and IMAGE server
# (tools/release/linux). A tag that moves would change what stops a release, without a change here.
scfa_image(linux-check-debian RELEASE debian:12@sha256:b67460dbc208490b4a9bc304fbf64bdbba683ac535343686e2fe5639eeffd9e6
  FREE "checks the package, and is in nothing that a player gets"
  HELD "the oldest of its kind that players have"
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "the package of a release loads there")
scfa_image(linux-check-almalinux RELEASE almalinux:9@sha256:02df05719ef287ebd0df0a1eedb9172a00bd70703aed7b25660e426b8e0d6047
  FREE "checks the package, and is in nothing that a player gets"
  HELD "the oldest of its kind that players have"
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "the package of a release loads there: RHEL and its kin, the oldest glibc of all")
scfa_image(linux-check-fedora RELEASE fedora:latest@sha256:a7d72ba2745b100a3351087472e5ee7b2450af7cf331e7673007e3817612839c
  FREE "builds or checks, and is in nothing that a player gets"
  HELD "the tag stays: tool-updates.yml says when it has other bytes, and these images are raised together"
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "the package of a release loads there")
scfa_image(linux-check-arch RELEASE archlinux:latest@sha256:ff915a70e9b20e35d4bd0b596df4d5955ad252c3df03b9fcc8f71890ea5ae334
  FREE "builds or checks, and is in nothing that a player gets"
  HELD "the tag stays: tool-updates.yml says when it has other bytes, and these images are raised together"
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "the package of a release loads there: the base of SteamOS too")
scfa_image(linux-check-tumbleweed RELEASE opensuse/tumbleweed:latest@sha256:132a1a56a2023327a8bcaabf65a689b2d9d2062c4749d8be837889d26ce29619
  FREE "builds or checks, and is in nothing that a player gets"
  HELD "the tag stays: tool-updates.yml says when it has other bytes, and these images are raised together"
  UNASKED "an image of a whole system: OSV has its packages, not the image"
  FOR "the package of a release loads there")

# ---- What a workflow writes itself ----
# scfa_workflow_writes(<workflow, or ANY> "<the text in its line>" "<why it cannot come from here>")

scfa_workflow_writes(ANY "install -y --no-install-recommends git ca-certificates zstd"
  "a container has neither git for the checkout nor zstd for the caches, and before the checkout there is no file")
scfa_workflow_writes(ANY "apt-get install -y --no-install-recommends gdb"
  "it reads the stack of a test that crashed, on whichever system the job has, and nothing is built with it")
scfa_workflow_writes(command "brew install fish"
  "it types the command in this shell, whichever version people have, and nothing is built with it")
scfa_workflow_writes(command "apt-get install -y fish zsh"
  "it types the command in these shells, whichever version people have, and nothing is built with them")
scfa_workflow_writes(build-settings "apt-get install -y --no-install-recommends cmake"
  "it needs one that is older than the row, to see that scfa replaces it")
scfa_workflow_writes(asan "container: ubuntu:"
  "it seldom builds another commit than its own, and a job in front that reads the image would delay each run")
scfa_workflow_writes(replay-check "-DSCFA_CALL_HASH_BUILD=ON"
  "it also builds commits from before a preset that has it")
