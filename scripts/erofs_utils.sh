#!/usr/bin/env bash
# Copyright (c) 2025 Salvo Giangreco
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Derived from the EROFS_UTILS block of external/make.sh from UN1CA
# (https://github.com/salvogiangri/UN1CA), in the version used by the fork
# At30c/ShitStockModOrSomething. This file keeps the author and license of the original.
# The erofs-utils built is the one by sekaiacg (https://github.com/sekaiacg/erofs-utils,
# GPL-2.0+/Apache-2.0), with Android support: mkfs.erofs with --fs-config-file,
# needed to write the fs_config owner, mode and capabilities into the images.
# HyOS990 adaptations (2026):
#   - source pinned by commit, taken from the local fork or from the network;
#   - commands in functions, without eval; installation in out/tools/erofs-utils/bin with a receipt;
#   - HyOS990 messages; dependencies declared here.
#
# Usage: scripts/erofs_utils.sh [--check-tools | --build-deps]

set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"

# [ erofs-utils dependencies (declared here, in its own script)
EROFS_URL=https://github.com/sekaiacg/erofs-utils.git
EROFS_COMMIT=620bf019a3eb6a9a2d8fa807a3034e5cc2b38d8a
EROFS_TARGETS=(mkfs.erofs dump.erofs fsck.erofs)
UN1CA_DIR=${HYOS_UN1CA_DIR:-"$(cd -- "$ROOT/.." && pwd)/ShitStockModOrSomething"}
BUILD_APT=(git cmake make clang lld)  # lld: the build links with -fuse-ld=lld
# ]

BASE="$HYOS_TOOLS_DIR/erofs-utils"
SRC_DIR="$BASE/src"
BIN_DIR="$BASE/bin"
RECEIPT="$EROFS_COMMIT ${EROFS_TARGETS[*]}"
LOG() { printf '%s\n' "$*"; }

# [ Logic from the original make.sh (BUILD, CHECK_TOOLS, GET_CMAKE_FLAGS, steps)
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
step_configure() {
    GET_CMAKE_FLAGS
    # Same options as the original: no WSL, full LTO, blocks up to 4096 bytes.
    cmake -S build/cmake -B out "${CMAKE_FLAGS[@]}" -DRUN_ON_WSL=OFF -DENABLE_FULL_LTO=ON -DMAX_BLOCK_SIZE=4096
}
step_compile() { make -C out -j"$(nproc)"; }
step_install() {
    local target found
    mkdir -p -- "$BIN_DIR"
    for target in "${EROFS_TARGETS[@]}"; do
        found=$(find out -type f -name "$target" -perm -u+x | head -n1)
        [[ -n $found ]] || { printf 'Executable not generated: %s\n' "$target"; return 1; }
        install -m 0755 -- "$found" "$BIN_DIR/$target"
    done
}
# ]

# [ HyOS990 adaptations: source pinned by commit (local fork or network).
clone_local() {
    local local_src="$UN1CA_DIR/external/erofs-utils" path commit
    [[ -d $local_src ]] || return 1
    git -C "$local_src" cat-file -e "$EROFS_COMMIT^{commit}" 2>/dev/null || return 1
    while read -r _ _ commit path; do
        git -C "$local_src/$path" cat-file -e "$commit^{commit}" 2>/dev/null || return 1
    done < <(git -C "$local_src" ls-tree -r "$EROFS_COMMIT" | awk '$2 == "commit"')
    LOG "- Cloning erofs-utils from the local fork: $local_src"
    rm -rf -- "$SRC_DIR"
    git clone -q --no-checkout "file://$local_src" "$SRC_DIR" &&
        git -C "$SRC_DIR" checkout -q "$EROFS_COMMIT" &&
        git -C "$SRC_DIR" submodule init -q || return 1
    while read -r _ path; do
        git -C "$SRC_DIR" config "submodule.$path.url" "file://$local_src/$path"
    done < <(git -C "$SRC_DIR" config -f .gitmodules --get-regexp 'submodule\..*\.path')
    git -C "$SRC_DIR" -c protocol.file.allow=always submodule update --depth 1 --jobs 8 -q
}
clone_network() {
    LOG '- Cloning erofs-utils from the network (GitHub)...'
    rm -rf -- "$SRC_DIR"
    git clone -q --filter=blob:none --no-checkout "$EROFS_URL" "$SRC_DIR"
    git -C "$SRC_DIR" checkout -q "$EROFS_COMMIT"
    git -C "$SRC_DIR" submodule update --init --depth 1 --jobs 8 -q
}
install_build_deps() {
    local package missing=()
    hyos_apt_available || return 0
    for package in "${BUILD_APT[@]}"; do
        dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || missing+=("$package")
    done
    hyos_install_apt "${missing[@]}"
}
fetch_source() {
    if [[ -d $SRC_DIR/.git && $(git -C "$SRC_DIR" rev-parse HEAD 2>/dev/null) == "$EROFS_COMMIT" ]]; then
        return 0
    fi
    mkdir -p -- "$BASE"
    clone_local || clone_network
    if git -C "$SRC_DIR" submodule status | grep -qv '^ '; then
        printf 'Error: erofs-utils submodules are not on the pinned commits.\n' >&2
        exit 1
    fi
}
# ]

installed() { CHECK_TOOLS "${EROFS_TARGETS[@]}" && [[ -f $BIN_DIR/.receipt && $(< "$BIN_DIR/.receipt") == "$RECEIPT" ]]; }
case ${1:-} in
    --check-tools) installed; exit ;;
    --build-deps) printf '%s\n' "${BUILD_APT[@]}"; exit 0 ;;
    '') ;;
    *) printf 'Usage: %s [--check-tools | --build-deps]\n' "${0##*/}" >&2; exit 1 ;;
esac
if installed; then LOG "[OK] erofs-utils already built (${EROFS_COMMIT:0:12})"; exit 0; fi
LOG "Building erofs-utils ${EROFS_COMMIT:0:12}: ${EROFS_TARGETS[*]}"
install_build_deps
fetch_source
[[ $(git -C "$SRC_DIR" rev-parse HEAD) == "$EROFS_COMMIT" ]] || { printf 'Error: erofs-utils commit mismatch.\n' >&2; exit 1; }
BUILD erofs-utils "$SRC_DIR" step_configure step_compile step_install
"$BIN_DIR/mkfs.erofs" --help 2>&1 | grep -q -- '--fs-config-file' || { printf 'Error: mkfs.erofs without --fs-config-file.\n' >&2; exit 1; }
printf '%s\n' "$RECEIPT" > "$BIN_DIR/.receipt"
LOG "erofs-utils installed in $BIN_DIR"
