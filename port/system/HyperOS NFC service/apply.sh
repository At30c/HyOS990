#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: the HyperOS NFC service in system/app (03/12/2026).
#
# nezha ships its NFC service (Nfc_st.apk: com.android.nfc, sharedUserId android.uid.nfc,
# persistent) in the product/pangu layer, which mi_ext overlays on /system; the port leaves the
# pangu layers out (vendor/HyperOS partitions on LineageOS), so no NFC service ran: no "nfc" system
# service, NfcAdapter null in Settings and Google Wallet, while the NFC HAL was up. Android 17 has
# no NFC APEX on this ROM. The app bundles its JNI stack (libstnfc_nci_jni.so, the ST variant of
# libnfc-nci), which reaches the HAL through the standard android.hardware.nfc INfc (AIDL, HIDL
# 1.0-1.2 fallback), so it can drive the Samsung S.LSI HAL; its required libraries
# (com.st.android.nfc_extensions_16, com.xiaomi.nfc) are already in system_ext. It must stay a
# preloaded app with the Xiaomi platform signature: a non-preload platform app may not join
# android.uid.nfc (pm install is refused), so SIGN=false keeps the original signature.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
src="$HYOS_PORT_DIR/product/pangu/system/app/Nfc_st/Nfc_st.apk"
[[ -f $src ]] || fail "Nfc_st.apk missing from the pangu layer: $src"
dst="$HYOS_PARTITION_DIR/system/app/Nfc_st"
[[ ! -e $dst ]] || fail 'system/app/Nfc_st already exists.'
for lib in com.st.android.nfc_extensions_16 com.xiaomi.nfc; do
    [[ -f $HYOS_PORT_DIR/system_ext/etc/permissions/$lib.xml ]] || fail "required library $lib not declared in system_ext."
done
mkdir -p "$dst"
install -m 0644 "$src" "$dst/Nfc_st.apk"
printf -- '- NFC: HyperOS NFC service (Nfc_st) in system/app.\n' >&2
