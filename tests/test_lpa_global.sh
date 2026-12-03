#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of the port/product/Xiaomi eSIM LPA module and of the scripts/lpa_global.sh check, with
# synthetic files (without the global ROM).
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
export HYOS_ROOT_DIR=$ROOT  # module scripts find the repository with it (docs/porting.md)
work=$(mktemp -d "$ROOT/out/.test-lpa.XXXXXX"); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
M="$ROOT/port/product/Xiaomi eSIM LPA"
export HYOS_OUT_DIR="$work/out" HYOS_TOOLS_DIR="$ROOT/out/tools"
lpa="$HYOS_OUT_DIR/extract/lpa-global/OS3.0.337.0.XPAMIXM"
fs="$work/fs"; mkdir -p "$lpa" "$fs/system/system/etc/permissions" "$fs/product"

# Without a prepared LPA: refused.
if HYOS_MODULE_DIR=$M HYOS_PARTITION_DIR=$fs/product HYOS_PORT_DIR=$fs bash "$M/apply.sh" 2>/dev/null; then failed 'accepted without LPA'; fi

printf 'fake-apk' > "$lpa/MIUIEsimLPA.apk"
cat > "$lpa/privapp-permissions-miext.xml" <<'XML'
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
(cd "$lpa" && sha256sum MIUIEsimLPA.apk privapp-permissions-miext.xml > SHA256SUMS)
cat > "$fs/system/system/etc/permissions/privapp-permissions-miui-system.xml" <<'XML'
<permissions>
    <privapp-permissions package="com.miui.euicc">
        <permission name="android.permission.WRITE_EMBEDDED_SUBSCRIPTIONS"/>
        <permission name="android.permission.BIND_EUICC_SERVICE"/>
    </privapp-permissions>
</permissions>
XML
[[ $(bash "$ROOT/scripts/lpa_global.sh" check 2>/dev/null) == "$lpa" ]] || failed 'check did not find the LPA'
HYOS_MODULE_DIR=$M HYOS_PARTITION_DIR=$fs/product HYOS_PORT_DIR=$fs bash "$M/apply.sh" 2>/dev/null
cmp -s "$fs/product/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk" "$lpa/MIUIEsimLPA.apk" || failed 'APK not copied'
x="$fs/product/etc/permissions/privapp-permissions-hyos-euicc.xml"
[[ $(grep -c '<permission ' "$x") == 3 ]] || failed 'permission union (3 expected)'
grep -q 'START_FOREGROUND_SERVICES_FROM_BACKGROUND' "$x" && grep -q 'BIND_EUICC_SERVICE' "$x" || failed 'permissions from both lists'
grep -q 'MUST_NOT_ENTER' "$x" && failed 'permission of another package entered'
grep -q 'android.hardware.telephony.euicc' "$fs/product/etc/permissions/android.hardware.telephony.euicc.xml" || failed 'euicc feature'
# Reapplication refused; changed APK rejected by check.
if HYOS_MODULE_DIR=$M HYOS_PARTITION_DIR=$fs/product HYOS_PORT_DIR=$fs bash "$M/apply.sh" 2>/dev/null; then failed 'reapplication accepted'; fi
printf 'x' >> "$lpa/MIUIEsimLPA.apk"
if bash "$ROOT/scripts/lpa_global.sh" check >/dev/null 2>&1; then failed 'wrong hash accepted'; fi
echo 'test_lpa_global: ok'
