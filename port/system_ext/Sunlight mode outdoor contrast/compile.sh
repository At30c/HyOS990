#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: sunlight mode with the Samsung mDNIe outdoor contrast table (01/01/2027).
#
# HyperOS sunlight mode (miui-services SunlightController, "Luz do sol" in Settings, manual
# brightness only) raises the brightness when the light sensor reads more than 12000 lux for 5 s,
# through DisplayPowerControllerImpl.notifySunlightStateChange(boolean); nothing else changes on
# the panel. The Samsung mDNIe of the S20+ and the M21s has an outdoor table (LOCAL_CE on the M21s
# ea8076), turned on when its lux node gets 40000 or more, as One UI does in direct sun.
# notifySunlightStateChange now also sends DisplayFeatureManager.setScreenEffect(SCREEN_SUNLIGHT
# 8, active, 0); the HyOS990 DisplayFeature HAL writes the mDNIe lux node (40000 / 0).
# Runs after system_ext/No Qualcomm servicetracker, which rebuilds the same jar. HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps
src="$HYOS_PARTITION_DIR/framework/miui-services.jar"
[[ -f $src ]] || fail "port miui-services.jar missing: $src"
work="$HYOS_BUILD_DIR/miui-services"
out_jar="$HYOS_BUILD_DIR/miui-services.jar"
printf -- '- Decompiling miui-services.jar for the sunlight mode...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
impl=$(find "$work" -path '*/com/android/server/display/DisplayPowerControllerImpl.smali')
[[ -n $impl && $(wc -l <<< "$impl") == 1 ]] || fail 'DisplayPowerControllerImpl missing or repeated.'
perl -0 -e '
    local $/; my $s = <STDIN>;
    my $call = join "", map { "    $_\n" } (
        "# HyOS990: SCREEN_SUNLIGHT to the DisplayFeature HAL (Samsung mDNIe outdoor table).",
        "invoke-static {}, Lmiui/hardware/display/DisplayFeatureManager;->getInstance()Lmiui/hardware/display/DisplayFeatureManager;",
        "move-result-object v0",
        "const/16 v1, 0x8",
        "const/4 v2, 0x0",
        "invoke-virtual {v0, v1, p1, v2}, Lmiui/hardware/display/DisplayFeatureManager;->setScreenEffect(III)V",
        "",
    );
    my $n = ($s =~ s{(\.method public notifySunlightStateChange\(Z\)V\n)    \.locals 2\n((?:(?!\.end method).)*?    iput-boolean p1, p0, Lcom/android/server/display/DisplayPowerControllerImpl;->mSunlightModeActive:Z\n)}{$1    .locals 3\n$2\n$call}s);
    $n == 1 or die "unexpected DisplayPowerControllerImpl.notifySunlightStateChange ($n)\n";
    print $s;
' < "$impl" > "$impl.new" || fail 'DisplayPowerControllerImpl edit failed.'
mv -- "$impl.new" "$impl"
printf -- '- Rebuilding miui-services.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'miui-services.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || fail "Rebuild: expected $classes_before classes, got $classes_after."
mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system_ext/framework/miui-services.jar"
printf -- '- Sunlight mode: SCREEN_SUNLIGHT sent to the DisplayFeature HAL.\n' >&2
