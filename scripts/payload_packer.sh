#!/usr/bin/env bash
# HyOS990: builds the payload.bin generator for virtual A/B OTA (update_engine).
# By At30c, GPL-3.0-or-later.
#
# Source: rhythmcache/payload_packer (Rust, Apache-2.0, author rhythmcache), fetched at the commit
# pinned in scripts/dependencies.sh. HyOS990 changes in
# patches/ota/payload_packer/0001-hyos990-groups-vabc-signing.patch: device dynamic partition
# group, optional VABC, optional partial update, payload signing with openssl and ZERO operations
# for all-zero chunks of full payloads (sparse); 0002 mixed delta, 0003 postinstall, 0004 shift-aware
# deltas (source blocks at any offset), 0005 partly matched chunks split into copies and BSDF2
# brotli patches (18/12/2026). The crate
# versions are pinned by patches/ota/payload_packer/Cargo.lock (cargo --locked).
#
# Everything stays in out/tools/ota/: the checkout, CARGO_HOME (crate downloads), the build tree
# and the installed binary with its receipt.
#
# Usage: bash scripts/payload_packer.sh [--jobs N]
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
jobs=4
while (( $# )); do
    case $1 in
        --jobs) (( $# >= 2 )) || { echo 'Error: missing value for --jobs.' >&2; exit 2; }; jobs=$2; shift 2 ;;
        --help|-h) echo 'Usage: bash scripts/payload_packer.sh [--jobs N]'; exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || { echo 'Error: invalid --jobs.' >&2; exit 2; }
hyos_check_dependencies ota-payload

base="$HYOS_TOOLS_DIR/ota"
src="$base/payload_packer-src"
patches="$root/patches/ota/payload_packer"
bin="$base/bin/payload_packer"
receipt="$bin.receipt"
mkdir -p "$base/bin"
exec 9> "$base/.build.lock"
flock -n 9 || { echo 'Error: payload_packer build in progress.' >&2; exit 1; }

# The receipt ties the binary to the commit, the patch and the lock file.
want=$(printf '%s\n' "$HYOS_PAYLOAD_PACKER_COMMIT" \
    "$(sha256sum "$patches"/*.patch "$patches/Cargo.lock" | cut -d' ' -f1)" | sha256sum | cut -d' ' -f1)
if [[ -x $bin && -f $receipt && $(< "$receipt") == "$want" ]]; then
    echo "payload_packer up to date: $bin"
    exit 0
fi

# 1. Pinned checkout, reset to the commit and patched again on every build.
if [[ ! -d $src/.git ]]; then
    rm -rf -- "$src.tmp"
    git clone -q "$HYOS_PAYLOAD_PACKER_URL" "$src.tmp"
    mv -- "$src.tmp" "$src"
fi
[[ $(git -C "$src" remote get-url origin) == "$HYOS_PAYLOAD_PACKER_URL" ]] ||
    { echo "Error: $src has another origin; remove it." >&2; exit 1; }
git -C "$src" fetch -q origin "$HYOS_PAYLOAD_PACKER_COMMIT" 2>/dev/null || true
git -C "$src" checkout -q --force "$HYOS_PAYLOAD_PACKER_COMMIT"
git -C "$src" clean -q -fdx
for p in "$patches"/*.patch; do
    git -C "$src" apply --whitespace=nowarn "$p"
done
cp -- "$patches/Cargo.lock" "$src/Cargo.lock"

# 2. Build with the pinned crates.
export CARGO_HOME="$base/cargo" CARGO_TARGET_DIR="$base/target"
( cd -- "$src" && cargo build --release --locked -j "$jobs" )
install -m 0755 "$CARGO_TARGET_DIR/release/payload_packer" "$bin.tmp"
mv -- "$bin.tmp" "$bin"
printf '%s\n' "$want" > "$receipt"
echo "payload_packer installed: $bin"
