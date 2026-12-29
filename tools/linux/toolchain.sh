#!/bin/bash
# Installs the Linux toolchain: clang, lld, libc++ and the profile and sanitizer runtimes of LLVM from apt.llvm.org, and
# CMake and Ninja of their own releases. Every Linux build uses it: the CI jobs (in the container of LINUX image),
# tools/linux/Dockerfile and anyone building by hand, on any Debian or Ubuntu that apt.llvm.org knows. The versions are
# those of cmake/settings/tools.cmake. What is here already and new enough (RELEASE there) stays, and no other LLVM is
# replaced: each has a folder of its own.
#
#   tools/linux/toolchain.sh            the toolchain
#   tools/linux/toolchain.sh --client   plus the headers SDL3 builds its X11, Wayland and audio
#                                       backends against (SCFA_LINUX_CLIENT), the packaging tools and ccache
#   tools/linux/toolchain.sh --cache    plus ccache alone, for a build that takes compiled code (SCFA_COMPILER_CACHE)
#
# Why that old a system: cmake/settings/tools.cmake, at LINUX image. Its own archive has no new enough clang, so there LLVM
# comes from its release, whose digest is checked, and only what a build uses is unpacked. Another system gets the packages
# of apt.llvm.org; the archive key's fingerprint is checked before it is trusted.
set -euo pipefail
shopt -s inherit_errexit

# Prints what stands behind a word in the row of a tool: tool LINUX llvm RELEASE, tool ALL ninja "SHA256 linux-x64".
# There is no CMake yet that could read the file. In a checkout of Git for Windows, which WSL works in, its lines end with
# a carriage return.
tools=$(cd "$(dirname "$0")/../.." && pwd)/cmake/settings/tools.cmake
tool() {
  awk -v row="scfa_tool($1 $2 " -v key="$3 " '
    { sub(/\r$/, ""); sub(/ +#[^"]*$/, "") }
    /^scfa_[a-z_]+\(/ { inside = index($0, row) == 1; $0 = substr($0, length(row) + 1) }
    inside {
      sub(/^ +/, "")
      if (index($0, key) == 1) { value = substr($0, length(key) + 1); sub(/\)$/, "", value); print value; found = 1; exit }
    }
    END { exit !found }' "$tools" || {
    echo "toolchain.sh: $tools has no $3 for $1 $2" >&2
    return 1
  }
}
# The processor as the rows name it, and as each project names it in its archives.
case "$(uname -m)" in
  x86_64) computer=linux-x64 llvm_name=X64 gnu_name=x86_64 ninja_name=ninja-linux ;;
  aarch64) computer=linux-arm64 llvm_name=ARM64 gnu_name=aarch64 ninja_name=ninja-linux-aarch64 ;;
  *)
    echo "toolchain.sh: there is no build for the processor $(uname -m)" >&2
    exit 1
    ;;
esac
llvm_release=$(tool LINUX llvm RELEASE)
llvm_sha256=$(tool LINUX llvm "SHA256 zst-$computer")
llvm_key=$(tool LINUX llvm SIGNED)
llvm=${llvm_release%%.*}
image=$(tool LINUX image RELEASE)
ubuntu=${image#ubuntu:}
ubuntu=${ubuntu%%@*}
cmake=$(tool ALL cmake RELEASE)
cmake_sha256=$(tool ALL cmake "SHA256 $computer")
ninja=$(tool ALL ninja RELEASE)
ninja_sha256=$(tool ALL ninja "SHA256 $computer")
CCACHE_VERSION=$(tool ALL ccache RELEASE)
CCACHE_SHA256=$(tool ALL ccache "SHA256 $computer")

client=0
cache=0
for arg in "$@"; do
  case "$arg" in
    --client) client=1 cache=1 ;;
    --cache) cache=1 ;;
    *) echo "toolchain.sh: unknown option $arg" >&2; exit 2 ;;
  esac
done

. /etc/os-release
if ! command -v apt-get > /dev/null; then
  echo "toolchain.sh: ${PRETTY_NAME:?} has no apt. Install LLVM ${llvm_release%%.*} with libc++, CMake, Ninja and Python 3 from" \
    "its own packages: a build takes them when they are new enough, and scfa health says so" >&2
  exit 1
fi
sudo=""
[ "$(id -u)" = 0 ] || sudo=sudo
export DEBIAN_FRONTEND=noninteractive
# GUARDED(safety): what is downloaded and then installed by root lies in a folder that only this user can write to.
#   Why: anyone may make a file or a folder in /tmp first, under a name that is always the same, and change it between
#     the check of its digest and the installation. That program then runs as root.
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/LinuxRules.cpp fails for a name in /tmp.
downloads=$(mktemp -d)
trap 'rm -rf "$downloads"' EXIT

# What a former run has set up for LLVM goes before apt is called: its key ring can hold more keys than the one below, and apt
# would believe them.
ring=/usr/share/keyrings/apt-llvm.gpg
for list in /etc/apt/sources.list.d/llvm-*.list; do
  if grep -qsF "signed-by=$ring]" "$list"; then
    $sudo rm -f "$list"
  fi
done
$sudo rm -f "$ring"

# fetch <file> <url>: a server that refuses for the moment, or a connection that breaks, is asked again.
fetch() {
  curl --retry 5 --retry-all-errors --speed-limit 1 --speed-time 300 -fsSL -o "$1" "$2"
}

$sudo apt-get update
$sudo apt-get install -y --no-install-recommends \
  ca-certificates curl gnupg git make python3 binutils file xz-utils zstd

# The image gets one named release, so that each game is made with the same. Another system gets the newest build of that
# LLVM which its archive has.
if [ "${ID:?}" == ubuntu ] && [ "${VERSION_ID:?}" == "$ubuntu" ]; then
  $sudo apt-get install -y --no-install-recommends libc6-dev libstdc++-11-dev
  # shellcheck disable=SC2312 # without a clang there is no version, and sed has nothing to fail at
  installed=$("/usr/lib/llvm-$llvm/bin/clang" --version 2> /dev/null |
    sed -n '1s/^clang version \([0-9.]*\).*/\1/p' || true)
  if ! dpkg --compare-versions "${installed:-0}" ge "$llvm_release"; then
    archive="LLVM-$llvm_release-Linux-$llvm_name.tar.zst"
    fetch "$downloads/$archive" \
      "https://github.com/llvm/llvm-project/releases/download/llvmorg-$llvm_release/$archive"
    echo "$llvm_sha256  $downloads/$archive" | sha256sum -c -
    wanted=()
    for program in clang clang++ "clang-$llvm" lld ld.lld wasm-ld llvm-ar llvm-ranlib llvm-nm llvm-objcopy llvm-strip \
      llvm-objdump llvm-readobj llvm-readelf llvm-profdata llvm-cov llvm-symbolizer llvm-addr2line llvm-cxxfilt \
      llvm-dis llvm-bcanalyzer; do
      wanted+=("*/bin/$program")
    done
    mkdir "$downloads/llvm"
    # --long: it is packed with a window that zstd asks for by name
    tar --use-compress-program="zstd --long=31" -xf "$downloads/$archive" -C "$downloads/llvm" --strip-components=1 \
      --wildcards --no-wildcards-match-slash "${wanted[@]}" '*/lib/clang' "*/lib/$gnu_name-unknown-linux-gnu" \
      '*/include/c++' "*/include/$gnu_name-unknown-linux-gnu"
    rm "$downloads/$archive"
    # It gets its name last, when it is whole and root's: the next run takes what has that name as it is, and with another
    # owner any program of this user could change the compiler.
    $sudo rm -rf "/usr/lib/llvm-$llvm.new"
    $sudo mv "$downloads/llvm" "/usr/lib/llvm-$llvm.new"
    $sudo chown -R root:root "/usr/lib/llvm-$llvm.new"
    $sudo chmod -R a+rX,go-w "/usr/lib/llvm-$llvm.new"
    $sudo rm -rf "/usr/lib/llvm-$llvm"
    $sudo mv "/usr/lib/llvm-$llvm.new" "/usr/lib/llvm-$llvm"
  fi
else
  fetch "$downloads/llvm.asc" https://apt.llvm.org/llvm-snapshot.gpg.key
  keys=$(gpg --batch --with-colons --show-keys --with-fingerprint "$downloads/llvm.asc")
  if ! grep -q "^fpr:::::::::${llvm_key}:" <<< "$keys"; then
    echo "toolchain.sh: apt.llvm.org's key is not the expected one (${llvm_key})" >&2
    exit 1
  fi
  # Only that key: the file may hold others, and apt would believe each of them.
  mkdir -m 700 "$downloads/keys"
  gpg --homedir "$downloads/keys" --batch --quiet --import "$downloads/llvm.asc"
  gpg --homedir "$downloads/keys" --batch --export "$llvm_key" > "$downloads/apt-llvm.gpg"
  $sudo install -m 0644 "$downloads/apt-llvm.gpg" "$ring"
  echo "deb [signed-by=$ring] http://apt.llvm.org/${VERSION_CODENAME:?}/ llvm-toolchain-${VERSION_CODENAME:?}-$llvm main" |
    $sudo tee "/etc/apt/sources.list.d/llvm-$llvm.list" > /dev/null
  $sudo apt-get update
  $sudo apt-get install -y --no-install-recommends \
    "clang-$llvm" "lld-$llvm" "llvm-$llvm" "libclang-rt-$llvm-dev" \
    "libc++-$llvm-dev" "libc++abi-$llvm-dev" "libunwind-$llvm-dev" \
    "libclang-common-$llvm-dev" "libclang-cpp$llvm" "libllvm$llvm" # the C++ library itself comes with its -dev
fi

# shellcheck disable=SC2312 # without a CMake there is no version, and sed has nothing to fail at
installed=$(cmake --version 2> /dev/null | sed -n '1s/^cmake version \([0-9.]*\).*/\1/p' || true)
if ! dpkg --compare-versions "${installed:-0}" ge "$cmake"; then
  fetch "$downloads/cmake.tar.gz" \
    "https://github.com/Kitware/CMake/releases/download/v${cmake}/cmake-${cmake}-linux-${gnu_name}.tar.gz"
  echo "${cmake_sha256}  $downloads/cmake.tar.gz" | sha256sum -c -
  $sudo tar -xzf "$downloads/cmake.tar.gz" -C /opt
  for tool in cmake ctest cpack; do
    $sudo ln -sf "/opt/cmake-${cmake}-linux-${gnu_name}/bin/$tool" "/usr/local/bin/$tool"
  done
fi

installed=$(ninja --version 2> /dev/null || true)
if ! dpkg --compare-versions "${installed:-0}" ge "$ninja"; then
  fetch "$downloads/ninja.zip" "https://github.com/ninja-build/ninja/releases/download/v${ninja}/${ninja_name}.zip"
  echo "${ninja_sha256}  $downloads/ninja.zip" | sha256sum -c -
  (cd "$downloads" && cmake -E tar xf ninja.zip)
  $sudo install -m 0755 "$downloads/ninja" /usr/local/bin/ninja
fi

if [ "$client" = 1 ]; then
  $sudo apt-get install -y --no-install-recommends \
    pkg-config patchelf libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev \
    libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev libgl-dev \
    libdrm-dev libgbm-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev
fi
if [ "$cache" == 1 ]; then
  # shellcheck disable=SC2312 # without a ccache there is no version, and sed has nothing to fail at
  installed=$(ccache --version 2> /dev/null | sed -n '1s/^ccache version \([0-9.]*\).*/\1/p' || true)
  if ! dpkg --compare-versions "${installed:-0}" ge "$CCACHE_VERSION"; then
    ccache="ccache-${CCACHE_VERSION}-linux-${gnu_name}-musl-static"
    fetch "$downloads/ccache.tar.xz" \
      "https://github.com/ccache/ccache/releases/download/v${CCACHE_VERSION}/$ccache.tar.xz"
    echo "${CCACHE_SHA256}  $downloads/ccache.tar.xz" | sha256sum -c -
    tar -xJf "$downloads/ccache.tar.xz" -C "$downloads" "$ccache/ccache"
    $sudo install -m 0755 "$downloads/$ccache/ccache" /usr/local/bin/ccache
  fi
fi

# A job builds with the versions of the file, and stops when it would not. A computer of your own may have older ones.
if [ "${GITHUB_ACTIONS:-}" == true ]; then
  used="cmake ninja"
  [ "$cache" == 0 ] || used="$used ccache"
  cmake "-DUSED=$used" -P "${tools%/settings/tools.cmake}/ScfaJobTools.cmake"
fi
"/usr/lib/llvm-$llvm/bin/clang" --version | head -n 1
getconf GNU_LIBC_VERSION
cmake --version | head -n 1
