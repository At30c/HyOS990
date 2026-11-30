#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Lets the HyperOS SIM toggle disable/enable a physical SIM on the Samsung IRadio 1.4 RIL.
# The toggle ends in RIL.enableUiccApplications (IRadio 1.5 only); on older HALs the hooks
# below route it to HyosSimPower (setSimCardPower), answer areUiccApplicationsEnabled and
# canToggleUiccApplicationsEnablement, and report a card powered down by the user as a present
# card with UICC applications disabled. Source of the hook: java/HyosSimPower.java (the smali is
# generated from it with the stubs in stubs/; see the module README in port/README.md).
# HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/system/framework/telephony-common.jar"
[[ -f $src ]] || fail "port telephony-common.jar missing: $src"
work="$HYOS_BUILD_DIR/telephony-common"
out_jar="$HYOS_BUILD_DIR/telephony-common.jar"

printf -- '- Decompiling telephony-common.jar for the SIM toggle...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
[[ -z $(find "$work" -path '*/com/android/internal/telephony/HyosSimPower.smali') ]] || \
    fail 'HyosSimPower already exists in the input telephony-common.jar.'

ril=$(find "$work" -path '*/com/android/internal/telephony/RIL.smali')
response=$(find "$work" -path '*/com/android/internal/telephony/RadioResponse.smali')
[[ -n $ril && $(wc -l <<< "$ril") == 1 ]] || fail 'RIL.smali missing or repeated.'
[[ -n $response && $(wc -l <<< "$response") == 1 ]] || fail 'RadioResponse.smali missing or repeated.'

perl -0 -e '
    local $/; my $s = <STDIN>;
    my $h = "Lcom/android/internal/telephony/HyosSimPower;";
    my $ril = "Lcom/android/internal/telephony/RIL;";
    my $msg = "Landroid/os/Message;";
    my %hooks = (
        "enableUiccApplications(Z$msg)V" =>
            "    invoke-static {p0}, ${h}->handles(${ril})Z\n\n    move-result v0\n\n    if-eqz v0, :hyos_sim_power\n\n"
          . "    invoke-static {p0, p1, p2}, ${h}->enable(${ril}Z${msg})V\n\n    return-void\n\n    :hyos_sim_power\n",
        "areUiccApplicationsEnabled(${msg})V" =>
            "    invoke-static {p0}, ${h}->handles(${ril})Z\n\n    move-result v0\n\n    if-eqz v0, :hyos_sim_power\n\n"
          . "    invoke-static {p0, p1}, ${h}->areEnabled(${ril}${msg})V\n\n    return-void\n\n    :hyos_sim_power\n",
        "canToggleUiccApplicationsEnablement()Z" =>
            "    invoke-static {p0}, ${h}->handles(${ril})Z\n\n    move-result v0\n\n    if-eqz v0, :hyos_sim_power\n\n"
          . "    return v0\n\n    :hyos_sim_power\n",
    );
    for my $sig (sort keys %hooks) {
        my $n = ($s =~ s/(^\.method public [^\n]*\Q$sig\E\n    \.locals [1-9]\d*\n)/$1\n$hooks{$sig}/m);
        $n == 1 or die "unexpected RIL method $sig ($n)\n";
    }
    print $s;
' < "$ril" > "$ril.new" || fail 'RIL edit failed.'
mv -- "$ril.new" "$ril"

# IRadio 1.4 card status: adjusted right after the ICCID and EID are copied.
perl -0 -e '
    local $/; my $s = <STDIN>;
    my $n = ($s =~ s{(^\.method private [^\n]*responseIccCardStatus\(Landroid/hardware/radio/V1_0/RadioResponseInfo;Landroid/hardware/radio/V1_4/CardStatus;\)V\n.*?    iput-object p2, v1, Lcom/android/internal/telephony/uicc/IccCardStatus;->eid:Ljava/lang/String;\n)}{$1\n    iget-object v2, p0, Lcom/android/internal/telephony/RadioResponse;->mRil:Lcom/android/internal/telephony/RIL;\n\n    invoke-static {v2, v1}, Lcom/android/internal/telephony/HyosSimPower;->adjust(Lcom/android/internal/telephony/RIL;Lcom/android/internal/telephony/uicc/IccCardStatus;)V\n}ms);
    $n == 1 or die "unexpected IRadio 1.4 card status response ($n)\n";
    print $s;
' < "$response" > "$response.new" || fail 'RadioResponse edit failed.'
mv -- "$response.new" "$response"

dex_dir=$(dirname -- "$(dirname -- "$(dirname -- "$(dirname -- "$(dirname -- "$ril")")")")")
cp -- "$HYOS_MODULE_DIR"/smali/HyosSimPower*.smali "$dex_dir/com/android/internal/telephony/"

printf -- '- Rebuilding telephony-common.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'telephony-common.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before + 2 )) || \
    fail "Rebuild: expected $((classes_before + 2)) classes, got $classes_after."

mkdir -p -- "$HYOS_OUTPUT_DIR/system/system/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system/system/framework/telephony-common.jar"
printf -- '- SIM toggle: physical SIM powered down/up through setSimCardPower on IRadio < 1.5.\n' >&2
