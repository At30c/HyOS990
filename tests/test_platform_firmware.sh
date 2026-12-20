#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of the firmware per platform (HYPEROS_CONFIG and PORT_CONFIG in platform.conf): a second
# platform with its own HyperOS donor next to exynos990, with synthetic files.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
export HYOS_TOOLS_DIR=${HYOS_TOOLS_DIR:-"${HYOS_OUT_DIR:-"$ROOT/out"}/tools"}
export HYOS_OUT_DIR="$work/out"
repo="$work/repo"; mkdir -p "$repo"
cp -r -- "$ROOT/scripts" "$ROOT/configs" "$ROOT/devices" "$ROOT/platforms" "$ROOT/build.sh" "$repo/"
cp -r -- "$repo/platforms/exynos990" "$repo/platforms/testsoc"; rm -rf "$repo/platforms/testsoc/port"
printf 'PLATFORM=testsoc\nHYPEROS_CONFIG=platforms/testsoc/hyperos.conf\nPORT_CONFIG=platforms/testsoc/port.conf\n' >> "$repo/platforms/testsoc/platform.conf"
printf 'DEVICE=lite\nREGION=MIXM\nMETHOD=Fastboot\nVERSION=latest\n' > "$repo/platforms/testsoc/hyperos.conf"
sed '/^system_dlkm=/d; /^vendor_dlkm=/d' "$repo/scripts/port.conf" > "$repo/platforms/testsoc/port.conf"
mkdir -p "$repo/devices/testdev"
sed 's/^DEVICE=.*/DEVICE=testdev/; s/^PLATFORM=.*/PLATFORM=testsoc/' "$repo/devices/y2s/device.conf" > "$repo/devices/testdev/device.conf"
x="$HYOS_OUT_DIR/extract/hyperos"
mkdir -p "$x/nezha/OS4.0.5.0.XPACNXM/fs" "$x/rodin/OS4.0.4.0.XOJCNXM/fs" "$x/lite/OS4.0.1.0.XAACNXM/fs" "$x/lite_global/OS4.0.1.0.XAAMIXM/fs"
donor() { bash -c 'source "$1/scripts/device.sh"; hyos_load_device "$2" && hyos_donor_dir' _ "$repo" "$1" 2> "$work/err"; }

[[ $(donor y2slte) == "$x/nezha/OS4.0.5.0.XPACNXM" ]] || failed 'exynos990 must keep the default donor'
[[ $(donor testdev) == "$x/lite_global/OS4.0.1.0.XAAMIXM" ]] || failed 'the platform donor (region suffix) was not chosen'
# Two versions of the donor need a pinned VERSION.
mkdir -p "$x/lite_global/OS4.0.2.0.XAAMIXM/fs"
! donor testdev > /dev/null && grep -q 'found: 2' "$work/err" || failed 'two versions accepted without a pin'
sed -i 's/^VERSION=.*/VERSION=OS4.0.1.0.XAAMIXM/' "$repo/platforms/testsoc/hyperos.conf"
[[ $(donor testdev) == "$x/lite_global/OS4.0.1.0.XAAMIXM" ]] || failed 'the pinned version was not chosen'
# A wrong path is refused when the device loads.
cp "$repo/platforms/testsoc/platform.conf" "$work/platform.conf"
for bad in platforms/testsoc/none.conf ../outside.conf /etc/passwd; do
    printf 'HYPEROS_CONFIG=%s\n' "$bad" >> "$repo/platforms/testsoc/platform.conf"
    ! donor testdev > /dev/null && grep -q 'HYPEROS_CONFIG=' "$work/err" || failed "accepted $bad"
    cp "$work/platform.conf" "$repo/platforms/testsoc/platform.conf"
done
echo 'OK: each platform finds its own donor extraction'

# build.sh hands the platform files to every stage.
# The dependency check is not what this test is about.
sed -i '2i [[ $0 != "${BASH_SOURCE[0]}" ]] || exit 0' "$repo/scripts/dependencies.sh"
cat > "$repo/scripts/downloader.sh" <<'MOCK'
#!/usr/bin/env bash
printf 'download %s\n' "$*" >> "$CALLS"
MOCK
for s in extractor lineage_vendor port images; do printf '#!/usr/bin/env bash\nprintf "%s %%s\\n" "$*" >> "$CALLS"\n' "$s" > "$repo/scripts/$s.sh"; done
chmod +x "$repo/scripts/"*.sh; export CALLS="$work/calls"; : > "$CALLS"
"$repo/build.sh" testdev download extract base images > "$work/log" 2>&1 || { tail -5 "$work/log" >&2; failed 'build.sh with the second platform'; }
p="$repo/platforms/testsoc"
for want in "download hyperos download --config $p/hyperos.conf" "extractor hyperos extract --config $p/hyperos.conf" \
    "port base --device testdev --base $p/port.conf" "images build --base $p/port.conf"; do
    grep -qF -- "$want" "$CALLS" || { cat "$CALLS" >&2; failed "missing call: $want"; }
done
! "$repo/build.sh" testdev download --hyperos-config "$repo/configs/hyperos.conf" > "$work/log" 2>&1 &&
    grep -q 'is not the donor of platform testsoc' "$work/log" || failed 'another donor accepted in --hyperos-config'
echo 'OK: build.sh passes the platform donor and partition sources to the stages'

# The extractor only takes the package of the configuration.
cp -- "$ROOT/scripts/extractor.sh" "$repo/scripts/"
d="$HYOS_OUT_DIR/downloads/hyperos"; mkdir -p "$d/rodin"
r="$d/rodin/rodin_images_OS4.0.4.0.XOJCNXM_20261112.0000.00_17.0_cn_1.tgz"; : > "$r"; printf '{"verified_md5":"x"}' > "$r.json"
! "$repo/scripts/extractor.sh" hyperos extract --config "$repo/configs/hyperos.conf" > "$work/log" 2>&1 &&
    grep -q 'No hyperos package of nezha CNXM' "$work/log" || { cat "$work/log" >&2; failed 'another device package taken as the donor'; }
echo 'OK: the extractor ignores packages of other devices'
echo 'test_platform_firmware: ok'
