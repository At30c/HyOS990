#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: Xiaomi eSIM LPA (MIUIEsimLPA) taken from the nezha global ROM.
#
# The CN ROM does not ship the LPA; without it the telephony EuiccController has nobody to
# delegate to and the eSIM cannot be downloaded, activated or switched from Settings. Analysis in
# docs/ims-esim.md ("Global ROM LPA"): same platform certificate as CN (the APK keeps the
# original signature, SIGN=false), no sharedUserId, no native libraries, framework
# dependencies present in CN. Card access via telephony APDU, which reaches the Samsung
# IRadio.
#
# - product/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk, a blob of blobs/nezha_global (mi_ext of the global
#   ROM; port.sh puts it in place before this script, SHA-256 checked; before 29/12/2026,
#   scripts/lpa_global.sh prepare);
# - product/etc/permissions/privapp-permissions-hyos-euicc.xml: union of the com.miui.euicc
#   permissions from CN (system/etc/permissions/privapp-permissions-miui-system.xml) and from
#   global (privapp-permissions-miext.xml); an app in product requires the list in product;
# - product/etc/permissions/android.hardware.telephony.euicc.xml: the feature the nezha declares
#   in the Qualcomm vendor and the Samsung vendor does not.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
blobs=$(bash "$ROOT/scripts/blobs.sh" path nezha_global 2>/dev/null) ||
    fail 'blobs of nezha_global not in place (scripts/blobs.sh fetch nezha_global --local).'
lpa="$blobs/mi_ext/product/priv-app/MIUIEsimLPA"
global_perm="$blobs/mi_ext/product/etc/permissions/privapp-permissions-miext.xml"
[[ -f $lpa/MIUIEsimLPA.apk && -f $global_perm ]] || fail 'LPA files missing from blobs/nezha_global.'
p=$HYOS_PARTITION_DIR
cn="$HYOS_PORT_DIR/system/system/etc/permissions/privapp-permissions-miui-system.xml"
[[ -f $cn ]] || fail "CN permission list missing: $cn"
[[ ! -e $p/priv-app/MIUIEsimLPA ]] || fail 'product/priv-app/MIUIEsimLPA already exists.'
mkdir -p "$p/priv-app/MIUIEsimLPA" "$p/etc/permissions"
install -m 0644 "$lpa/MIUIEsimLPA.apk" "$p/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk"

block() { # prints the <permission> names of the com.miui.euicc block
    awk '/<privapp-permissions package="com\.miui\.euicc">/ { inside = 1; next }
         inside && /<\/privapp-permissions>/ { exit }
         inside { if (match($0, /<permission name="[^"]+"/)) print substr($0, RSTART + 18, RLENGTH - 19) }' "$1"
}
names=$( { block "$cn"; block "$global_perm"; } | LC_ALL=C sort -u)
[[ -n $names ]] || fail 'no com.miui.euicc permission found.'
grep -qx 'android.permission.WRITE_EMBEDDED_SUBSCRIPTIONS' <<< "$names" &&
    grep -qx 'android.permission.BIND_EUICC_SERVICE' <<< "$names" || fail 'essential LPA permissions missing.'
{
    printf '<?xml version="1.0" encoding="utf-8"?>\n'
    printf '<!-- HyOS990: com.miui.euicc (MIUIEsimLPA from the global ROM), union of the CN and global lists. -->\n'
    printf '<permissions>\n    <privapp-permissions package="com.miui.euicc">\n'
    while IFS= read -r n; do printf '        <permission name="%s"/>\n' "$n"; done <<< "$names"
    printf '    </privapp-permissions>\n</permissions>\n'
} > "$p/etc/permissions/privapp-permissions-hyos-euicc.xml"
cat > "$p/etc/permissions/android.hardware.telephony.euicc.xml" <<'XML'
<?xml version="1.0" encoding="utf-8"?>
<!-- HyOS990: S20+ eSIM (eUICC); the nezha declares this feature in the Qualcomm vendor. -->
<permissions>
    <feature name="android.hardware.telephony.euicc" />
</permissions>
XML
printf -- '- Xiaomi eSIM LPA: %s permissions, source %s\n' "$(wc -l <<< "$names")" "blobs/nezha_global" >&2
