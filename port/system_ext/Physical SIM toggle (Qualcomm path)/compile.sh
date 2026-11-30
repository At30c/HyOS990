#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# QtiSubscriptionManagerService.setUiccApplicationsEnabled only takes the AOSP path on IRadio
# 1.5+; below that it calls the Qualcomm QtiUiccCardProvisioner (activate/deactivateUiccCard),
# which has no backend on the Exynos modem, so the SIM toggle did nothing. The HAL check is
# forced to true so the toggle always reaches SubscriptionManagerService, where the hook of
# system/Physical SIM toggle handles IRadio 1.4. HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/framework/qti-telephony-common.jar"
[[ -f $src ]] || fail "port qti-telephony-common.jar missing: $src"
work="$HYOS_BUILD_DIR/qti-telephony-common"
out_jar="$HYOS_BUILD_DIR/qti-telephony-common.jar"

printf -- '- Decompiling qti-telephony-common.jar for the SIM toggle...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
service=$(find "$work" -path '*/com/qualcomm/qti/internal/telephony/QtiSubscriptionManagerService.smali')
[[ -n $service && $(wc -l <<< "$service") == 1 ]] || fail 'QtiSubscriptionManagerService missing or repeated.'

perl -0 -e '
    local $/; my $s = <STDIN>;
    my $n = ($s =~ s{(\.method public setUiccApplicationsEnabled\(ZI\)V\n.*?    invoke-virtual \{v1, v2\}, Lcom/android/internal/telephony/HalVersion;->greaterOrEqual\(Lcom/android/internal/telephony/HalVersion;\)Z\n\n    move-result v1\n)}{$1\n    # HyOS990: no Qualcomm UICC provisioner on Exynos; always use the AOSP path.\n    const/4 v1, 0x1\n}s);
    $n == 1 or die "unexpected QtiSubscriptionManagerService.setUiccApplicationsEnabled ($n)\n";
    print $s;
' < "$service" > "$service.new" || fail 'QtiSubscriptionManagerService edit failed.'
mv -- "$service.new" "$service"

printf -- '- Rebuilding qti-telephony-common.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'qti-telephony-common.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || \
    fail "Rebuild: expected $classes_before classes, got $classes_after."

mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system_ext/framework/qti-telephony-common.jar"
printf -- '- SIM toggle: QtiSubscriptionManagerService sent to the AOSP path.\n' >&2
