#!/usr/bin/env bash
# Copyright (c) 2025 Salvo Giangreco
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Derived from external/make.sh from UN1CA (https://github.com/salvogiangri/UN1CA),
# in the version used by the fork At30c/ShitStockModOrSomething. This file keeps the
# author and license of the original. HyOS990 adaptations (2026):
#   - only the android-tools build (lpunpack, lpmake, lpdump);
#   - source pinned by commit, taken from the local UN1CA fork or from the network;
#   - commands in functions and arrays, without eval;
#   - installation in out/tools/android-tools/bin with a receipt of the commit and targets;
#   - HyOS990 messages;
#   - the script declares its own dependencies (pinned origin and apt build packages)
#     and installs the missing build packages through apt.
#
# Usage: scripts/android_tools.sh [--check-tools | --build-deps]
#   (no option)    builds and installs, if not installed yet
#   --check-tools  returns 0 if the executables and the receipt are up to date
#   --build-deps   lists the apt packages needed to build

set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"

# [ android-tools dependencies (declared here, in its own script)
# Source: UN1CA/external_android-tools (nmeum/android-tools CMake with AOSP pinned
# in submodules), the same one used by the user's UN1CA fork.
ANDROID_TOOLS_URL=https://github.com/UN1CA/external_android-tools.git
ANDROID_TOOLS_COMMIT=f9bef94306f93be88b0cf98f9eeb0e24fc7b6aa8
ANDROID_TOOLS_TARGETS=(lpunpack lpmake lpdump)
# The user's local UN1CA fork, next to this repository in the Git directory. When it
# has the pinned commits, it is used as an offline source; otherwise the clone comes from the network.
UN1CA_DIR=${HYOS_UN1CA_DIR:-"$(cd -- "$ROOT/.." && pwd)/ShitStockModOrSomething"}
# apt packages needed only to build (android-tools README and CMake; libbz2-dev: vendor/CMakeLists.txt
# find_package(BZip2), missing on a clean runner, 06/12/2026).
BUILD_APT=(git cmake ninja-build clang pkgconf golang-go perl
    libpcre2-dev libgtest-dev libprotobuf-dev protobuf-compiler libbrotli-dev
    libzstd-dev liblz4-dev zlib1g-dev libbz2-dev)
# ]

BASE="$HYOS_TOOLS_DIR/android-tools"
SRC_DIR="$BASE/src"
BIN_DIR="$BASE/bin"
RECEIPT="$ANDROID_TOOLS_COMMIT ${ANDROID_TOOLS_TARGETS[*]}"

LOG() { printf '%s\n' "$*"; }

# [ Logic from the original make.sh
# Runs the steps in DIR; on failure, shows the step and the captured output.
BUILD() {
    local name=$1 dir=$2 step output
    shift 2
    LOG "- Building $name..."
    for step in "$@"; do
        if ! output=$(cd -- "$dir" && "$step" 2>&1); then
            printf '\033[1;31mBUILD FAILED!\033[0m\n\n\033[0;31m%s\033[0m\n\n\033[0;33m%s\033[0m\n' \
                "$step" "$output" >&2
            exit 1
        fi
    done
}

# True when all executables are already installed.
CHECK_TOOLS() {
    local tool
    for tool in "$@"; do [[ -f $BIN_DIR/$tool ]] || return 1; done
}

GET_CMAKE_FLAGS() {
    CMAKE_FLAGS=(
        -DCMAKE_SYSTEM_NAME="$(uname -s)"
        -DCMAKE_SYSTEM_PROCESSOR="$(uname -m)"
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_C_COMPILER=clang
        -DCMAKE_CXX_COMPILER=clang++
    )
    if command -v ccache >/dev/null; then
        CMAKE_FLAGS+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
    fi
}

# android-tools steps, in the original order.
step_abort_patches() {
    # An interrupted configuration may leave a "git am" half done.
    git submodule --quiet foreach --recursive 'git am --abort >/dev/null 2>&1 || true'
}
step_configure() {
    # CMake runs "git submodule update" and reapplies the patches with git am, which
    # requires a commit identity; that is why it runs inside the source tree.
    GET_CMAKE_FLAGS
    env GIT_AUTHOR_NAME=HyOS990 GIT_AUTHOR_EMAIL=build@localhost \
        GIT_COMMITTER_NAME=HyOS990 GIT_COMMITTER_EMAIL=build@localhost \
        cmake -B build -G Ninja "${CMAKE_FLAGS[@]}" \
        -DANDROID_TOOLS_USE_BUNDLED_FMT=ON -DANDROID_TOOLS_USE_BUNDLED_LIBUSB=ON
}
step_compile() {
    # The original builds all targets; here only the ones used by the project.
    ninja -C build -j"$(nproc)" "${ANDROID_TOOLS_TARGETS[@]}"
}
step_install() {
    local target
    mkdir -p -- "$BIN_DIR"
    for target in "${ANDROID_TOOLS_TARGETS[@]}"; do
        install -m 0755 -- "build/vendor/$target" "$BIN_DIR/$target"
    done
}
# ]

# [ HyOS990 adaptations: fetching the source pinned by commit.
# Shallow clone from the local UN1CA fork, without network, when it contains the pinned
# commit and the commits of all submodules. file:// allows --depth 1.
clone_local() {
    local local_src="$UN1CA_DIR/external/android-tools" path commit
    [[ -d $local_src ]] || return 1
    git -C "$local_src" cat-file -e "$ANDROID_TOOLS_COMMIT^{commit}" 2>/dev/null || return 1
    while read -r _ _ commit path; do
        git -C "$local_src/$path" cat-file -e "$commit^{commit}" 2>/dev/null || return 1
    done < <(git -C "$local_src" ls-tree "$ANDROID_TOOLS_COMMIT" vendor/ | awk '$2 == "commit"')
    LOG "- Cloning android-tools from the local UN1CA fork: $local_src"
    rm -rf -- "$SRC_DIR"
    git clone -q --no-checkout "file://$local_src" "$SRC_DIR" &&
        git -C "$SRC_DIR" checkout -q "$ANDROID_TOOLS_COMMIT" &&
        git -C "$SRC_DIR" submodule init -q || return 1
    while read -r _ path; do
        git -C "$SRC_DIR" config "submodule.$path.url" "file://$local_src/$path"
    done < <(git -C "$SRC_DIR" config -f .gitmodules --get-regexp 'submodule\..*\.path')
    git -C "$SRC_DIR" -c protocol.file.allow=always submodule update --depth 1 --jobs 8 -q
}

clone_network() {
    LOG '- Cloning android-tools from the network (GitHub and AOSP)...'
    rm -rf -- "$SRC_DIR"
    git clone -q --filter=blob:none --no-checkout "$ANDROID_TOOLS_URL" "$SRC_DIR"
    git -C "$SRC_DIR" checkout -q "$ANDROID_TOOLS_COMMIT"
    # The submodules stay on the AOSP commits recorded in the pinned commit.
    git -C "$SRC_DIR" submodule update --init --depth 1 --jobs 8 -q
}

# Installs the missing build packages through apt (central catalog helpers).
install_build_deps() {
    local package missing=()
    hyos_apt_available || return 0
    for package in "${BUILD_APT[@]}"; do
        dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || missing+=("$package")
    done
    hyos_install_apt "${missing[@]}"
}

fetch_source() {
    if [[ -d $SRC_DIR/.git && $(git -C "$SRC_DIR" rev-parse HEAD 2>/dev/null) == "$ANDROID_TOOLS_COMMIT" ]]; then
        return 0
    fi
    mkdir -p -- "$BASE"
    clone_local || clone_network
    # Before the patches, every submodule must be on the commit recorded in the pinned one.
    if git -C "$SRC_DIR" submodule status | grep -qv '^ '; then
        printf 'Error: android-tools submodules are not on the pinned commits.\n' >&2
        exit 1
    fi
}
# ]

if [[ ${1:-} == --check-tools ]]; then
    CHECK_TOOLS "${ANDROID_TOOLS_TARGETS[@]}" && [[ -f $BIN_DIR/.receipt && $(< "$BIN_DIR/.receipt") == "$RECEIPT" ]]
    exit
elif [[ ${1:-} == --build-deps ]]; then
    printf '%s\n' "${BUILD_APT[@]}"
    exit 0
elif [[ $# -gt 0 ]]; then
    printf 'Usage: %s [--check-tools | --build-deps]\nThis script accepts no other arguments.\n' "${0##*/}" >&2
    exit 1
fi

if CHECK_TOOLS "${ANDROID_TOOLS_TARGETS[@]}" && [[ -f $BIN_DIR/.receipt && $(< "$BIN_DIR/.receipt") == "$RECEIPT" ]]; then
    LOG "[OK] android-tools already built (${ANDROID_TOOLS_COMMIT:0:12})"
    exit 0
fi
LOG "Building android-tools ${ANDROID_TOOLS_COMMIT:0:12}: ${ANDROID_TOOLS_TARGETS[*]}"
install_build_deps
fetch_source
[[ $(git -C "$SRC_DIR" rev-parse HEAD) == "$ANDROID_TOOLS_COMMIT" ]] || {
    printf 'Error: android-tools commit mismatch.\n' >&2
    exit 1
}
BUILD android-tools "$SRC_DIR" step_abort_patches step_configure step_compile step_install
printf '%s\n' "$RECEIPT" > "$BIN_DIR/.receipt"
LOG "android-tools installed in $BIN_DIR"
