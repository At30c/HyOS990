#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of the port/product/Xiaomi eSIM LPA module (its files are blobs of blobs/nezha_global since
# 29/12/2026) and of the scripts/lpa_global.sh check, with synthetic files (without the global ROM).
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
export HYOS_ROOT_DIR=$ROOT  # module scripts find the repository with it (docs/porting.md)
work=$(mktemp -d "$ROOT/out/.test-lpa.XXXXXX"); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
M="$ROOT/port/product/Xiaomi eSIM LPA"
export HYOS_OUT_DIR="$work/out" HYOS_TOOLS_DIR="$ROOT/out/tools"
grep -qx 'BLOBS=nezha_global' "$M/module.conf" || failed 'the module does not declare BLOBS=nezha_global'
store="$HYOS_OUT_DIR/blobs/nezha_global"
apk="mi_ext/product/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk" perm="mi_ext/product/etc/permissions/privapp-permissions-miext.xml"
fs="$work/fs"; mkdir -p "$fs/system/system/etc/permissions" "$fs/product"
apply() { HYOS_MODULE_DIR=$M HYOS_PARTITION_DIR=$fs/product HYOS_PORT_DIR=$fs bash "$M/apply.sh" 2>/dev/null; }

# Without the nezha_global blobs in place: refused.
if apply; then failed 'accepted without the LPA blobs'; fi

# A synthetic store in place (current recipe in .ready, SHA256SUMS of the stored files).
mkdir -p "$store/${apk%/*}" "$store/${perm%/*}"
printf 'fake-apk' > "$store/$apk"
cat > "$store/$perm" <<'XML'
<permissions>
    <privapp-permissions package="com.other">
        <permission name="android.permission.MUST_NOT_ENTER"/>
    </privapp-permissions>
    <privapp-permissions package="com.miui.euicc">
        <permission name="android.permission.START_FOREGROUND_SERVICES_FROM_BACKGROUND"/>
        <permission name="android.permission.WRITE_EMBEDDED_SUBSCRIPTIONS" />
    </privapp-permissions>
</permissions>
XML
(cd "$store" && sha256sum -- "$apk" "$perm" > SHA256SUMS)
bash "$ROOT/scripts/blobs.sh" id nezha_global 2>/dev/null > "$store/.ready"
cat > "$fs/system/system/etc/permissions/privapp-permissions-miui-system.xml" <<'XML'
<permissions>
    <privapp-permissions package="com.miui.euicc">
        <permission name="android.permission.WRITE_EMBEDDED_SUBSCRIPTIONS"/>
        <permission name="android.permission.BIND_EUICC_SERVICE"/>
    </privapp-permissions>
</permissions>
XML
apply || failed 'apply with the LPA blobs in place'
cmp -s "$fs/product/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk" "$store/$apk" || failed 'APK not copied'
x="$fs/product/etc/permissions/privapp-permissions-hyos-euicc.xml"
[[ $(grep -c '<permission ' "$x") == 3 ]] || failed 'permission union (3 expected)'
grep -q 'START_FOREGROUND_SERVICES_FROM_BACKGROUND' "$x" && grep -q 'BIND_EUICC_SERVICE' "$x" || failed 'permissions from both lists'
grep -q 'MUST_NOT_ENTER' "$x" && failed 'permission of another package entered'
grep -q 'android.hardware.telephony.euicc' "$fs/product/etc/permissions/android.hardware.telephony.euicc.xml" || failed 'euicc feature'
# Reapplication refused; a changed stored file is no longer in place, so the module refuses it.
if apply; then failed 'reapplication accepted'; fi
rm -rf "$fs/product"; mkdir -p "$fs/product"
printf 'x' >> "$store/$apk"
if apply; then failed 'a changed LPA blob accepted'; fi

# scripts/lpa_global.sh check (kept as a manual tool): finds a prepared LPA, refuses a wrong hash.
lpa="$HYOS_OUT_DIR/extract/lpa-global/OS3.0.337.0.XPAMIXM"; mkdir -p "$lpa"
printf 'fake-apk' > "$lpa/MIUIEsimLPA.apk"; printf '<permissions/>\n' > "$lpa/privapp-permissions-miext.xml"
(cd "$lpa" && sha256sum MIUIEsimLPA.apk privapp-permissions-miext.xml > SHA256SUMS)
[[ $(bash "$ROOT/scripts/lpa_global.sh" check 2>/dev/null) == "$lpa" ]] || failed 'check did not find the LPA'
printf 'x' >> "$lpa/MIUIEsimLPA.apk"
if bash "$ROOT/scripts/lpa_global.sh" check >/dev/null 2>&1; then failed 'wrong hash accepted'; fi
echo 'test_lpa_global: ok'
