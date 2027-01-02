#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail
export HYOS_DEPS_FORCE=1 HYOS_LOG_DISABLE=1
export HYOS_DOWNLOAD_ARIA2=0  # the mocked transfer is curl (hyos_download prefers aria2c)
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/bin"
export HYOS_TOOLS_DIR="$work/tools"
"$ROOT/scripts/dependencies.sh" list > "$work/groups"
grep -q 'Group 1' "$work/groups"
grep -q 'Group 3' "$work/groups"
grep -q 'Group 4' "$work/groups"
grep -q 'Group 5' "$work/groups"
grep -q 'lz4 (apt:lz4)' "$work/groups"
grep -q 'xz (apt:xz-utils)' "$work/groups"
grep -q 'bzip2 (apt:bzip2)' "$work/groups"
grep -q 'lpunpack (source:android-tools)' "$work/groups"
echo 'OK: catalog by groups'

# A deliberately corrupted transfer must be rejected before installing.
cat > "$work/bin/curl" <<'MOCK'
#!/bin/bash
while [[ $# -gt 0 ]]; do
    if [[ $1 == --output ]]; then
        printf corrupted > "$2"
        exit 0
    fi
    shift
done
exit 1
MOCK
chmod +x "$work/bin/curl"
if PATH="$work/bin:$PATH" "$ROOT/scripts/dependencies.sh" install hyperos > "$work/log" 2>&1; then
    echo 'FAILED: corrupted file accepted' >&2
    exit 1
fi
grep -q 'Wrong SHA-256' "$work/log"
[[ ! -e $HYOS_TOOLS_DIR/hyperos/bin/jq ]]
# Temporary install directory removed even on failure.
shopt -s nullglob
leftovers=("$HYOS_TOOLS_DIR"/.install.*)
# .install.lock is persistent; it is not a staging directory.
for entry in "${leftovers[@]}"; do [[ ! -d $entry ]]; done
echo 'OK: wrong checksum rejected and temporaries removed'

# Without apt, the missing packages are listed for manual installation.
mkdir -p "$work/empty-bin"
if PATH="$work/empty-bin" /bin/bash "$ROOT/scripts/dependencies.sh" install > "$work/log" 2>&1; then
    echo 'FAILED: missing prerequisites ignored' >&2
    exit 1
fi
grep -q 'Install manually' "$work/log"
grep -q 'curl (package curl)' "$work/log"
grep -q 'mkdir (package coreutils)' "$work/log"
echo 'OK: without apt, missing packages listed before any download'
# Default tools root: out/tools; HYOS_OUT_DIR and HYOS_TOOLS_DIR override it.
[[ $(env -u HYOS_TOOLS_DIR -u HYOS_OUT_DIR bash -c 'source "$1"; printf %s "$HYOS_TOOLS_DIR"' _ "$ROOT/scripts/dependencies.sh") == "$ROOT/out/tools" ]]
[[ $(env -u HYOS_TOOLS_DIR HYOS_OUT_DIR=/x bash -c 'source "$1"; printf %s "$HYOS_TOOLS_DIR"' _ "$ROOT/scripts/dependencies.sh") == /x/tools ]]
[[ $(HYOS_OUT_DIR=/x HYOS_TOOLS_DIR=/y bash -c 'source "$1"; printf %s "$HYOS_TOOLS_DIR"' _ "$ROOT/scripts/dependencies.sh") == /y ]]
echo 'OK: tools in out/tools by default'

# With apt: missing tools become apt packages installed through sudo (mocked).
mkdir -p "$work/apt-bin"
for tool in bash env grep tar gzip head tail stat pgrep readlink sleep od simg2img lpunpack dump.erofs printf sha256sum mktemp \
    fuse2fs erofsfuse fusermount3 mountpoint getfattr find df du awk sort sed cut id tr perl xz bzip2 nproc; do
    real=$(command -v "$tool" 2>/dev/null) && ln -s "$real" "$work/apt-bin/$tool"
done
# lpunpack comes from out/tools (android-tools), outside PATH: a stand-in keeps the extract group
# short of lz4 and erofs-utils only, as the checks below expect.
if [[ ! -e $work/apt-bin/lpunpack ]]; then
    printf '#!/bin/bash\nexit 0\n' > "$work/apt-bin/lpunpack"
    chmod +x "$work/apt-bin/lpunpack"
fi
export TEST_APT_LOG="$work/apt.log"
cat > "$work/apt-bin/apt-get" <<'MOCK'
#!/bin/bash
printf 'apt-get %s\n' "$*" >> "$TEST_APT_LOG"
MOCK
cat > "$work/apt-bin/dpkg-query" <<'MOCK'
#!/bin/bash
exit 1
MOCK
cat > "$work/apt-bin/sudo" <<'MOCK'
#!/bin/bash
printf 'sudo\n' >> "$TEST_APT_LOG"
exec "$@"
MOCK
chmod +x "$work/apt-bin/apt-get" "$work/apt-bin/dpkg-query" "$work/apt-bin/sudo"
PATH="$work/apt-bin" /bin/bash "$ROOT/scripts/dependencies.sh" plan extract > "$work/plan.log"
grep -q 'apt packages to install: lz4 erofs-utils' "$work/plan.log"
[[ ! -e $TEST_APT_LOG ]]
echo 'OK: plan lists apt packages without installing'
if PATH="$work/apt-bin" /bin/bash "$ROOT/scripts/dependencies.sh" install extract > "$work/log" 2>&1; then
    echo 'FAILED: tools still missing after the mocked apt were accepted' >&2
    exit 1
fi
if (( EUID != 0 )); then grep -qx sudo "$TEST_APT_LOG"; fi
grep -q 'apt-get update' "$TEST_APT_LOG"
grep -q 'apt-get install -y --no-install-recommends lz4 erofs-utils' "$TEST_APT_LOG"
grep -q '\[MISSING\] lz4' "$work/log"
echo 'OK: installation preferring apt, with sudo and final check'

# Without lpunpack: the plan includes android-tools and the build packages that
# scripts/android_tools.sh itself declares (--build-deps).
rm -f "$work/apt-bin/lpunpack"
[[ $("$ROOT/scripts/android_tools.sh" --build-deps | head -n 1) == git ]]
PATH="$work/apt-bin" HYOS_TOOLS_DIR="$work/empty-tools" /bin/bash "$ROOT/scripts/dependencies.sh" plan extract > "$work/plan2.log"
grep -q 'Projects to build: android-tools' "$work/plan2.log"
grep -q 'apt packages to install: lz4 erofs-utils git cmake ninja-build clang' "$work/plan2.log"
grep -q 'zlib1g-dev' "$work/plan2.log"
echo 'OK: android-tools declares its own build dependencies'

# Android Clang is a package of its own; the system clang does not replace it.
grep -q 'android-clang (local:kernel)' "$work/groups"
if HYOS_TOOLS_DIR="$work/no-clang" bash -c 'source "$1"; hyos_tool_ok android-clang' _ "$ROOT/scripts/dependencies.sh"; then
    echo 'FAILED: system Clang accepted as the Android package' >&2; exit 1
fi
if PATH="$work/bin:$PATH" HYOS_TOOLS_DIR="$work/clang-corrupted" "$ROOT/scripts/dependencies.sh" install kernel > "$work/clang.log" 2>&1; then
    echo 'FAILED: corrupted Clang package accepted' >&2; exit 1
fi
grep -q 'Corrupted android-clang download' "$work/clang.log"
[[ ! -e $work/clang-corrupted/kernel/bin/android-clang ]]
echo 'OK: original Clang required and corrupted package rejected before extracting/running'
