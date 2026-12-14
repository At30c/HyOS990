#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail
export HYOS_DEPS_FORCE=1 HYOS_LOG_DISABLE=1
# The mocked transfer is curl; the aria2c path (Xiaomi mirrors) is not exercised here.
export HYOS_DOWNLOAD_ARIA2=0
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
SCRIPT="$ROOT/scripts/downloader.sh"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export HYOS_TOOLS_DIR="$work/tools"
mkdir -p "$work/bin"
export TEST_DOWNLOAD_LOG="$work/curl.log"
cat > "$work/bin/curl" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
printf '%s\n' "$@" >> "$TEST_DOWNLOAD_LOG"
output=''
resume=false
while [[ $# -gt 0 ]]; do
    case $1 in
        --output) output=$2; shift 2 ;;
        --continue-at) [[ $2 == - ]]; resume=true; shift 2 ;;
        *) shift ;;
    esac
done
[[ $resume == true && -n $output ]]
case ${TEST_TRANSFER:-good} in
    good)
        if [[ -f $output ]]; then
            [[ $(cat "$output") == 'complete ' ]]
            printf ROM >> "$output"
        else
            printf 'complete ROM' > "$output"
        fi ;;
    bad) printf corrupted > "$output" ;;
    interrupt) printf 'complete ' > "$output"; exit 18 ;;
esac
MOCK
chmod +x "$work/bin/"*
export PATH="$work/bin:$ROOT/out/tools/hyperos/bin:$PATH"
md5=$(printf 'complete ROM' | md5sum | cut -d ' ' -f 1)
jq -n --arg md5 "$md5" '[{codename:"donor_global", name:"Donor Global", version:"OS1.0.1.0.TESTMIXM", android:"14.0", branch:"Stable", method:"Recovery", date:"2026-01-01", size:"12 B", link:"https://example.com/rom.zip", md5:$md5}]' > "$work/catalog.json"
base=(hyperos download --device donor --region MIXM --method Recovery --latest --catalog "$work/catalog.json" --output "$work/out")
expect_fail() {
    if "$@" > "$work/failure.log" 2>&1; then
        echo "FAILED: command should have failed: $*" >&2
        exit 1
    fi
}
jq '. + [.[0], (.[0] | .version="V14.0.TESTMIXM"), (.[0] | .version="OS1.0.TESTCNXM"), (.[0] | .branch="Stable Beta")]' "$work/catalog.json" > "$work/filter.json"
listing=$("$SCRIPT" hyperos list --device donor --region MIXM --catalog "$work/filter.json")
[[ $(printf '%s\n' "$listing" | wc -l) -eq 1 && $listing == *OS1.0.1.0.TESTMIXM* ]]
echo 'OK: filters and deduplication'
expect_fail env TEST_TRANSFER=interrupt "$SCRIPT" "${base[@]}"
[[ -f $work/out/hyperos/donor_global/rom.zip.part && ! -f $work/out/hyperos/donor_global/rom.zip ]]
"$SCRIPT" "${base[@]}"
[[ $(cat "$work/out/hyperos/donor_global/rom.zip") == 'complete ROM' ]]
jq -e --arg md5 "$md5" '.verified_md5 == $md5 and .file == "rom.zip"' "$work/out/hyperos/donor_global/rom.zip.json" >/dev/null
[[ ! -e $work/out/hyperos/donor_global/rom.zip.part ]]
echo 'OK: interruption, resume and manifest'
before=$(wc -l < "$TEST_DOWNLOAD_LOG")
"$SCRIPT" "${base[@]}"
[[ $(wc -l < "$TEST_DOWNLOAD_LOG") -eq $before ]]
echo 'OK: reuse of a verified package'
expect_fail env TEST_TRANSFER=bad "$SCRIPT" "${base[@]}" --output "$work/bad"
[[ -f $work/bad/hyperos/donor_global/rom.zip.part && ! -e $work/bad/hyperos/donor_global/rom.zip ]]
echo 'OK: wrong checksum does not publish the package'
jq '. + [.[0] | .codename="donor_other" | .link="https://example.com/other.zip"]' "$work/catalog.json" > "$work/ambiguous.json"
expect_fail "$SCRIPT" "${base[@]}" --catalog "$work/ambiguous.json"
grep -q 'Ambiguous selection' "$work/failure.log"
echo 'OK: ambiguous selection refused'
mkdir -p "$work/mismatch/hyperos/donor_global"
printf partial > "$work/mismatch/hyperos/donor_global/rom.zip.part"
printf '{}' > "$work/mismatch/hyperos/donor_global/rom.zip.part.json"
expect_fail "$SCRIPT" "${base[@]}" --output "$work/mismatch"
grep -q 'another package' "$work/failure.log"
echo 'OK: partial file identity checked'
expect_fail "$SCRIPT" "${base[@]}" --version OS1
expect_fail "$SCRIPT" samsung list
grep -q 'only hyperos' "$work/failure.log"
expect_fail "$SCRIPT" hyperos list --device donor --csc DBT
echo 'OK: argument validation'

# Isolated PATH: confirms that every missing tool is reported in a single run.
# The summary and tag checks match only the numbers and layout of the dependencies.sh output.
mkdir -p "$work/empty-bin"
expect_fail env PATH="$work/empty-bin" /bin/bash "$SCRIPT" --check-deps
summary() { grep -Eq "(^|: )$1 [^0-9,]+, $2 [^0-9,]+, $3 [^0-9,.]+\\." "$work/${4:-failure.log}"; }
summary 10 10 0
[[ $(grep -E '^  \[[^]]+\] ' "$work/failure.log" | grep -vc '\[OK\]') -eq 10 ]]
echo 'OK: complete count of missing dependencies'

# A present but incompatible yq is counted separately from missing dependencies.
cat > "$work/empty-bin/yq" <<'MOCK'
#!/bin/bash
printf 'yq 3.0 (Python)\n'
MOCK
chmod +x "$work/empty-bin/yq"
expect_fail env PATH="$work/empty-bin" /bin/bash "$SCRIPT" --check-deps
summary 10 9 1
echo 'OK: incompatible dependency identified'

# The mocks use /usr/bin/env bash, so Bash is made available in the isolated PATH.
ln -s /bin/bash "$work/empty-bin/bash"

# Prerequisite failure happens before querying the catalog or creating the destination.
expect_fail env PATH="$work/empty-bin" /bin/bash "$SCRIPT" hyperos download --device donor --region MIXM --method Recovery --latest --output "$work/not-created"
summary 10 9 1
[[ ! -e $work/not-created ]]
echo 'OK: operation stopped before the download starts'

printf 'DEVICE=nezha\nMETHOD=Fastboot\nDEVICE=other\n' > "$work/duplicate.conf"
expect_fail "$SCRIPT" hyperos list --config "$work/duplicate.conf"
grep -q 'Repeated key' "$work/failure.log"
printf 'DEVICE=nezha\n' > "$work/incomplete.conf"
expect_fail "$SCRIPT" hyperos list --config "$work/incomplete.conf"
grep -q 'must contain' "$work/failure.log"
printf 'DEVICE=nezha\nMETHOD=Fastboot\nVERSION=$(touch %s)\n' "$work/executed" > "$work/untrusted.conf"
expect_fail "$SCRIPT" hyperos list --config "$work/untrusted.conf"
[[ ! -e $work/executed ]]
expect_fail "$SCRIPT" hyperos list --config "$work/missing.conf"
echo 'OK: invalid configuration refused without executing its content'

# Real project configuration: nezha, China and Fastboot.
jq '[.[0] | .codename="nezha" | .name="Donor China" | .version="OS1.0.1.0.TESTCNXM" | .method="Fastboot"]
    | . + [(.[0] | .method="Recovery" | .link="https://example.com/recovery.zip"),
            (.[0] | .codename="nezha_global" | .version="OS1.0.1.0.TESTMIXM" | .link="https://example.com/global.tgz")]
' "$work/catalog.json" > "$work/nezha.json"
listing=$("$SCRIPT" hyperos list --config "$ROOT/configs/hyperos.conf" --catalog "$work/nezha.json")
[[ $(printf '%s\n' "$listing" | wc -l) -eq 1 && $listing == *nezha* && $listing == *CNXM* && $listing == *Fastboot* ]]
# Without VERSION, the download still requires an explicit selection.
grep -v '^VERSION=' "$ROOT/configs/hyperos.conf" > "$work/hyperos-noversion.conf"
expect_fail "$SCRIPT" hyperos download --config "$work/hyperos-noversion.conf" --catalog "$work/nezha.json"
grep -q 'Select --version or --latest' "$work/failure.log"
# The real configuration uses VERSION=latest: downloads the latest without --latest.
grep -qx 'VERSION=latest' "$ROOT/configs/hyperos.conf"
"$SCRIPT" hyperos download --config "$ROOT/configs/hyperos.conf" --catalog "$work/nezha.json" --output "$work/nezha"
[[ -f $work/nezha/hyperos/nezha/rom.zip ]]
# An explicit --version takes precedence over VERSION=latest; a missing version is refused.
expect_fail "$SCRIPT" hyperos download --config "$ROOT/configs/hyperos.conf" --version OS9.9.9.9.NONECNXM --catalog "$work/nezha.json" --output "$work/nezha2"
grep -q 'No HyperOS ROM found' "$work/failure.log"
# Explicit parameters replace the configured filters.
listing=$("$SCRIPT" hyperos list --region MIXM --config "$ROOT/configs/hyperos.conf" --catalog "$work/nezha.json")
[[ $listing == *nezha_global* && $listing == *MIXM* ]]
printf 'MODEL=SM-G986B\nCSC=DBT\n' > "$work/samsung-keys.conf"
expect_fail "$SCRIPT" hyperos list --config "$work/samsung-keys.conf" --catalog "$work/nezha.json"
grep -q 'Unknown key' "$work/failure.log"
echo 'OK: HyperOS nezha/CNXM/Fastboot configuration, explicit version and precedence'
# Default destination: everything under out/ (HYOS_OUT_DIR), nothing written outside that root.
HYOS_OUT_DIR="$work/outroot" "$SCRIPT" hyperos download --config "$ROOT/configs/hyperos.conf" --catalog "$work/nezha.json"
[[ -f $work/outroot/downloads/hyperos/nezha/rom.zip ]]
grep -q 'default: out/downloads/' <("$SCRIPT" --help)
echo 'OK: default download destination in out/downloads'
