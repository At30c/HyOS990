#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of scripts/blobs.sh with a synthetic recipe and a synthetic full extraction (no network, no
# ROM): recipe validation, fetch from the extraction, reuse, hash refusal, stale recipe, update,
# and the real blobs/rodin recipe parsing. By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d "$ROOT/out/.test-blobs.XXXXXX"); trap 'rm -rf -- "${work:?}"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
export HYOS_OUT_DIR="$work/out" HYOS_TOOLS_DIR="$ROOT/out/tools" HYOS_BLOBS_DIR="$work/blobs"
blobs() { bash "$ROOT/scripts/blobs.sh" "$@" 2>"$work/err"; }

# The real recipe parses and lists.
# (captured first: grep -q closing the pipe early made blobs.sh die of SIGPIPE under pipefail)
listing=$(HYOS_BLOBS_DIR="$ROOT/blobs" bash "$ROOT/scripts/blobs.sh" list 2>/dev/null)
grep -q '^rodin: .*CN OS4.0.4.0.XOJCNXM' <<< "$listing" || failed 'blobs/rodin does not list'
grep -q '^y2s: .*DBT G986BXXSNHYB1' <<< "$listing" || failed 'blobs/y2s (Samsung recipe) does not list'
[[ $(HYOS_BLOBS_DIR="$ROOT/blobs" bash "$ROOT/scripts/blobs.sh" id rodin 2>/dev/null) =~ ^[a-f0-9]{64}$ ]] || failed 'rodin id'

# Synthetic device and extraction.
d="$work/blobs/testdev"; mkdir -p "$d"
x="$HYOS_OUT_DIR/extract/hyperos/testdev/OS9.0.1.0.TESTCNXM/fs"
mkdir -p "$x/vendor/lib64" "$x/odm/etc/camera"
printf 'lib-a' > "$x/vendor/lib64/liba.so"
printf 'conf-b' > "$x/odm/etc/camera/b.json"
conf() {
    cat > "$d/device-blob.conf" <<EOF
# synthetic
DEVICE=testdev
NAME=Test Device
REGION=${1:-CN}
REGION_SUFFIX=CNXM
METHOD=Fastboot
HYPEROS=OS9.0.1.0.TESTCNXM
ANDROID=17
PACKAGE=testdev_images_OS9.0.1.0.TESTCNXM_20260101.0000.00_17.0_cn_0123456789.tgz
URL=https://example.invalid/testdev_images_OS9.0.1.0.TESTCNXM_20260101.0000.00_17.0_cn_0123456789.tgz
MD5=0123456789abcdef0123456789abcdef
TIMESTAMP=1700000000
PARTITIONS=vendor odm
EOF
}
conf Moon
printf 'vendor/lib64/liba.so\n' > "$d/proprietary-files.txt"
if blobs list; then failed 'REGION=Moon accepted'; fi
grep -q 'REGION must be CN or Global' "$work/err" || failed 'REGION message'
conf

# Paths without a hash: fetch refuses, update fills them.
printf '# list\nvendor/lib64/liba.so\nodm/etc/camera/b.json\n' > "$d/proprietary-files.txt"
if blobs fetch testdev; then failed 'fetch without hashes'; fi
blobs update testdev || failed "update: $(cat "$work/err")"
[[ $(grep -c '^[a-f0-9]\{64\}  ' "$d/proprietary-files.txt") == 2 ]] || failed 'update did not fill the hashes'
grep -q '^# list$' "$d/proprietary-files.txt" || failed 'update dropped the comment'

# fetch from the full extraction, then reuse.
if blobs path testdev; then failed 'path before fetch'; fi
blobs fetch testdev || failed "fetch: $(cat "$work/err")"
out="$HYOS_OUT_DIR/blobs/testdev"
[[ $(cat "$out/vendor/lib64/liba.so") == lib-a && $(cat "$out/odm/etc/camera/b.json") == conf-b ]] || failed 'files'
[[ -f $out/device-blob.conf && -f $out/ORIGIN.txt ]] || failed 'origin files'
grep -q 'local extraction' "$out/ORIGIN.txt" || failed 'origin text'
[[ $(blobs path testdev) == "$out" ]] || failed 'path'
blobs fetch testdev && grep -q 'already in place' "$work/err" || failed 'reuse'

# In place means the recipe and every stored file against the SHA256SUMS generated when they were
# stored: a changed file is fetched again; a store from before SHA256SUMS is checked once and gets one.
[[ -f $out/SHA256SUMS ]] && (cd "$out" && sha256sum --quiet -c SHA256SUMS) || failed 'generated SHA256SUMS'
printf 'changed' > "$out/vendor/lib64/liba.so"
if blobs path testdev; then failed 'a changed blob taken as in place'; fi
blobs fetch testdev && [[ $(cat "$out/vendor/lib64/liba.so") == lib-a ]] || failed 'a changed blob not fetched again'
rm -f "$out/SHA256SUMS"
[[ $(blobs path testdev) == "$out" && -f $out/SHA256SUMS ]] || failed 'old store without SHA256SUMS'

# A changed recipe makes the blobs stale; a wrong hash is refused and nothing is replaced.
printf 'lib-a2' > "$x/vendor/lib64/liba.so"
printf '# changed\n' >> "$d/proprietary-files.txt"
if blobs path testdev; then failed 'stale recipe accepted'; fi
if blobs fetch testdev; then failed 'wrong hash accepted'; fi
grep -q 'do not match' "$work/err" || failed 'hash message'
[[ $(cat "$out/vendor/lib64/liba.so") == lib-a ]] || failed 'old blobs replaced after a failure'

# A path outside PARTITIONS is refused.
printf '%s  system/bin/sh\n' "$(printf x | sha256sum | cut -c1-64)" >> "$d/proprietary-files.txt"
if blobs fetch testdev; then failed 'path outside PARTITIONS'; fi
grep -q 'outside PARTITIONS' "$work/err" || failed 'partition message'

# The archive identity follows device-blob.conf only, the recipe id follows the list too.
a1=$(blobs conf-id testdev) r1=$(blobs id testdev)
printf '# another line\n' >> "$d/proprietary-files.txt"
a2=$(blobs conf-id testdev) r2=$(blobs id testdev)
[[ $a1 =~ ^[a-f0-9]{64}$ && $a1 == "$a2" && $r1 != "$r2" ]] || failed 'conf-id / id'
sed -i '/# another line/d' "$d/proprietary-files.txt"

# --prune removes the extraction.
sed -i '/system\/bin\/sh/d; /# changed/d' "$d/proprietary-files.txt"
blobs update testdev && blobs fetch testdev --prune || failed "fetch --prune: $(cat "$work/err")"
[[ ! -d ${x%/fs} ]] || failed 'extraction not pruned'
[[ $(cat "$out/vendor/lib64/liba.so") == lib-a2 ]] || failed 'refetch'
echo 'All blobs tests passed.'
