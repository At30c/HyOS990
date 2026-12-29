#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: HyperOS TeleService fixes for the Samsung RIL (Exynos 990).
#
# 1. Voicemail notification re-posted on every subscription change (mwi.pl): NotificationMgr.updateMwi
#    with isRefresh=true now returns when the notification is already visible for that subscription.
#    A SIM whose registration is denied changes its carrier name every ~2 minutes, the SIM CPHS flag
#    says a voice message is waiting, and each re-post woke the HyperOS AOD edge glow ("phantom
#    notifications"). Real MWI changes (isRefresh=false) still post or cancel it.
#
# 2. "Enable eSIM" switch:
# The HyperOS TeleService (QcMiuiEsimManager$QcAidlEsimInner) reads and writes the eSIM/tray
# choice in the Qualcomm modem NV item uim_hw_config through the qcrilmsgtunnel OEM hook, which
# has no qcril behind it on the Exynos modem (RADIO_NOT_AVAILABLE). getCurrentSimType() and
# setEsimStateEx() now go to com.android.phone.HyosEsimSamsung when ril.simslottype2 is set
# (Samsung RIL): current type from ril.simslottype2; a different state is requested from the vendor
# service through persist.radio.hyos.esim_switch (hyos_esim --to-esim/--to-psim, vendor/eSIM on
# slot 2) and confirmed on ril.simslottype2 (since 29/12/2026; before, only the state the modem
# already used was accepted). is_enable_esim_for_user is updated, so the Xiaomi LPA lists the
# profiles and the subscription becomes embedded. Source: java/ (smali/ generated from it with the
# stubs in stubs/ through javac -target 8, android-d8 and apktool); edits in hooks.pl. HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/system/priv-app/TeleService/TeleService.apk"
[[ -f $src ]] || fail "port TeleService.apk missing: $src"
work="$HYOS_BUILD_DIR/teleservice"
out="$HYOS_BUILD_DIR/TeleService.apk"
mkdir -p -- "$HYOS_BUILD_DIR"
rm -rf -- "$work"

printf -- '- Decompiling TeleService.apk for the eSIM switch...\n' >&2
apktool d -q -f -r -o "$work" "$src" >&2
before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
[[ -z $(find "$work" -path '*/com/android/phone/HyosEsimSamsung.smali') ]] || \
    fail 'HyosEsimSamsung already exists in the input TeleService.apk.'
inner=$(find "$work" -path '*/com/android/phone/QcMiuiEsimManager$QcAidlEsimInner.smali')
[[ -n $inner && $(wc -l <<< "$inner") == 1 ]] || fail 'QcMiuiEsimManager$QcAidlEsimInner.smali missing or repeated.'
perl "$HYOS_MODULE_DIR/hooks.pl" < "$inner" > "$inner.new" || fail 'QcAidlEsimInner edit failed.'
mv -- "$inner.new" "$inner"
cp -- "$HYOS_MODULE_DIR/smali/HyosEsimSamsung.smali" "$(dirname -- "$inner")/"
mgr=$(find "$work" -path "*/com/android/phone/NotificationMgr.smali")
[[ -n $mgr && $(wc -l <<< "$mgr") == 1 ]] || fail "NotificationMgr.smali missing or repeated."
perl "$HYOS_MODULE_DIR/mwi.pl" < "$mgr" > "$mgr.new" || fail "NotificationMgr edit failed."
mv -- "$mgr.new" "$mgr"

printf -- '- Rebuilding TeleService.apk...\n' >&2
apktool b -q --copy-original -o "$out" "$work" >&2
after=$("$ROOT/scripts/dex_info.sh" "$out" --classes)
(( after == before + 1 )) || fail "Rebuild: expected $((before + 1)) classes, got $after."

mkdir -p -- "$HYOS_OUTPUT_DIR/system/system/priv-app/TeleService"
cp -- "$out" "$HYOS_OUTPUT_DIR/system/system/priv-app/TeleService/TeleService.apk"
printf -- '- TeleService: eSIM switch from ril.simslottype2; voicemail notification not re-posted on refreshes.\n' >&2
