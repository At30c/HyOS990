#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: Game Turbo Wi-Fi low latency on the Android low latency mode (01/01/2027).
#
# SecurityCenter's Game Turbo (j9/a.a, gated by support_wifi_low_latency_mode) calls
# MiuiWifiManager.setLatencyLevel(4) when a game starts and (1) when it ends. On a device that is
# neither MediaTek nor Xring, miui-wifi-service's WifiFeatureControl sends SET_LATENCY_LEVEL and
# GET_LATENCY_LEVEL to the Qualcomm supplicant extension; the AOSP supplicant of the LineageOS
# vendors refuses them ("Failed to excute cmd : GET_LATENCY_LEVEL ,by hal type: 1"), so the switch
# did nothing. The Android framework has its own low latency mode: WifiLockManager (in the same
# classloader as this jar) sets the Wi-Fi HAL latency mode to LOW and turns power save off, as the
# `cmd wifi force-low-latency-mode` shell command does. Changes:
# - WifiFeatureControl.enableQcomWifiLowLatency(I): level > 1 forces that mode, 1 releases it;
# - WifiFeatureControl.getQcomWifiLatencyLevel(): -1 (no level to sync) without asking the supplicant;
# - MiuiWifiService.getLatencyLevel(): the level WifiFeatureControl set (new hyosGetLatencyLevel()).
# HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps
src="$HYOS_PARTITION_DIR/framework/miui-wifi-service.jar"
[[ -f $src ]] || fail "port miui-wifi-service.jar missing: $src"
work="$HYOS_BUILD_DIR/miui-wifi-service"
out_jar="$HYOS_BUILD_DIR/miui-wifi-service.jar"
printf -- '- Decompiling miui-wifi-service.jar...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
one() { # one PATTERN: the single smali file of a class
    local f; f=$(find "$work" -path "*/$1.smali")
    [[ -n $f && $(wc -l <<< "$f") == 1 ]] || fail "$1 missing or repeated."
    printf '%s' "$f"
}
control=$(one 'com/android/server/wifi/WifiFeatureControl')
service=$(one 'com/android/server/wifi/MiuiWifiService')
grep -q '"SET_LATENCY_LEVEL "' "$control" || fail 'WifiFeatureControl has no SET_LATENCY_LEVEL command.'
perl -0 -e '
    local $/; my $s = <STDIN>;
    my $enable = <<'"'"'SMALI'"'"';
.method private enableQcomWifiLowLatency(I)Z
    .locals 3

    # HyOS990: the Android low latency mode instead of the Qualcomm SET_LATENCY_LEVEL command.
    const/4 v0, 0x1
    if-gt p1, v0, :hyos_on
    const/4 v0, 0x0
    :hyos_on
    invoke-static {}, Lcom/android/server/wifi/WifiInjector;->getInstance()Lcom/android/server/wifi/WifiInjector;
    move-result-object v1
    invoke-virtual {v1}, Lcom/android/server/wifi/WifiInjector;->getWifiLockManager()Lcom/android/server/wifi/WifiLockManager;
    move-result-object v1
    invoke-virtual {v1, v0}, Lcom/android/server/wifi/WifiLockManager;->forceLowLatencyMode(Z)Z
    move-result v1
    const-string v2, "WifiFeatureControl"
    if-eqz v0, :hyos_log_off
    const-string v0, "HyOS990: Android Wi-Fi low latency mode forced on"
    goto :hyos_log
    :hyos_log_off
    const-string v0, "HyOS990: Android Wi-Fi low latency mode released"
    :hyos_log
    invoke-static {v2, v0}, Landroid/util/Log;->d(Ljava/lang/String;Ljava/lang/String;)I
    if-nez v1, :hyos_done
    const-string v0, "HyOS990: WifiLockManager refused the low latency mode"
    invoke-static {v2, v0}, Landroid/util/Log;->e(Ljava/lang/String;Ljava/lang/String;)I
    :hyos_done
    return v1
.end method
SMALI
    my $get = <<'"'"'SMALI'"'"';
.method private getQcomWifiLatencyLevel()I
    .locals 1

    # HyOS990: no supplicant latency level to sync (the AOSP supplicant has no GET_LATENCY_LEVEL).
    const/4 v0, -0x1
    return v0
.end method

.method public hyosGetLatencyLevel()I
    .locals 1

    iget v0, p0, Lcom/android/server/wifi/WifiFeatureControl;->mLatencylevel:I
    return v0
.end method
SMALI
    my $n1 = ($s =~ s{\.method private enableQcomWifiLowLatency\(I\)Z\n(?:(?!\.end method).)*\.end method\n}{$enable}s);
    my $n2 = ($s =~ s{\.method private getQcomWifiLatencyLevel\(\)I\n(?:(?!\.end method).)*\.end method\n}{$get}s);
    $n1 == 1 && $n2 == 1 or die "unexpected WifiFeatureControl ($n1, $n2)\n";
    print $s;
' < "$control" > "$control.new" || fail 'WifiFeatureControl edit failed.'
mv -- "$control.new" "$control"
perl -0 -e '
    local $/; my $s = <STDIN>;
    my $ret = join "", map { "    $_\n" } (
        "# HyOS990: the level WifiFeatureControl set, not the Qualcomm supplicant GET_LATENCY_LEVEL.",
        "invoke-static {}, Lcom/android/server/wifi/WifiFeatureControl;->getInstance()Lcom/android/server/wifi/WifiFeatureControl;",
        "move-result-object v0",
        "invoke-virtual {v0}, Lcom/android/server/wifi/WifiFeatureControl;->hyosGetLatencyLevel()I",
        "move-result v0",
        "return v0",
        "",
    );
    my $n = ($s =~ s{(\.method public getLatencyLevel\(\)I\n(?:(?!\.end method).)*?)(    invoke-static \{\}, Lcom/android/server/wifi/MiuiWifiHalHandler;->getInstance\(\)Lcom/android/server/wifi/MiuiWifiHalHandler;\n(?:(?!\.end method).)*?"GET_LATENCY_LEVEL")}{$1$ret$2}s);
    $n == 1 or die "unexpected MiuiWifiService.getLatencyLevel ($n)\n";
    print $s;
' < "$service" > "$service.new" || fail 'MiuiWifiService edit failed.'
mv -- "$service.new" "$service"
printf -- '- Rebuilding miui-wifi-service.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'miui-wifi-service.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || fail "Rebuild: expected $classes_before classes, got $classes_after."
mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system_ext/framework/miui-wifi-service.jar"
printf -- '- Game Turbo Wi-Fi low latency: Android low latency mode instead of the Qualcomm supplicant command.\n' >&2
