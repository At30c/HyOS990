#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: mi_nfc service context for the HyperOS NFC service on the Samsung chip (03/12/2026).
#
# Nfc_st registers its Xiaomi extension as the "mi_nfc" service (NfcService$MiNfcAdapterService).
# The nezha vendor declares it in vendor_service_contexts as nfc_service; the LineageOS vendor does
# not, so servicemanager denied the add (default_android_service) and NfcApplication.onCreate threw
# "SELinux denied for service", crashing com.android.nfc in a loop. nfc_service is the platform type
# the nfc domain already adds (the AOSP "nfc" service). The rc in files/ adds the /dev/st21nfc link.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sc="$HYOS_PARTITION_DIR/etc/selinux/vendor_service_contexts"
[[ -f $sc ]] || fail "vendor_service_contexts missing: $sc"
grep -q '^mi_nfc[[:space:]]' "$sc" && fail 'mi_nfc service context already present.'
printf 'mi_nfc                u:object_r:nfc_service:s0\n' >> "$sc"
[[ -f $HYOS_PARTITION_DIR/etc/init/hyos_nfc.rc ]] || fail 'hyos_nfc.rc was not copied.'
printf -- '- NFC: mi_nfc service context and the /dev/st21nfc link for the HyperOS NFC service.\n' >&2
