#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# ServicetrackerQcom (miui-services.jar) reports every service start, bind, unbind, destroy and
# process kill to the Qualcomm servicetracker HAL (AIDL servicetrackeraidl or HIDL
# servicetracker@1.0). The HAL does not exist on Exynos: each call looked it up again, and the
# HIDL lookup by system_server was denied ~5 times per second (2,665 denials in 8 minutes on
# 29/11/2026). Every public entry point already returns early when the class field
# isLowRamDevice is true (read from ro.config.low_ram, which must stay false for the rest of the
# system), so only that field is forced to true in the class initializer. HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/framework/miui-services.jar"
[[ -f $src ]] || fail "port miui-services.jar missing: $src"
work="$HYOS_BUILD_DIR/miui-services"
out_jar="$HYOS_BUILD_DIR/miui-services.jar"

printf -- '- Decompiling miui-services.jar for the Qualcomm servicetracker...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
tracker=$(find "$work" -path '*/com/android/server/am/ServicetrackerQcom.smali')
[[ -n $tracker && $(wc -l <<< "$tracker") == 1 ]] || fail 'ServicetrackerQcom missing or repeated.'

perl -0 -e '
    local $/; my $s = <STDIN>;
    my $n = ($s =~ s{(    const-string/jumbo v1, "ro\.config\.low_ram"\n\n    invoke-static \{v1, v0\}, Landroid/os/SystemProperties;->getBoolean\(Ljava/lang/String;Z\)Z\n\n    move-result v1\n)}{$1\n    # HyOS990: no Qualcomm servicetracker HAL on Exynos; skip every report.\n    const/4 v1, 0x1\n}s);
    $n == 1 or die "unexpected ServicetrackerQcom.<clinit> ($n)\n";
    # Each public entry point must still start with the isLowRamDevice check.
    my $g = () = $s =~ m{sget-boolean v0, Lcom/android/server/am/ServicetrackerQcom;->isLowRamDevice:Z\n\n    if-nez v0, }g;
    $g >= 5 or die "isLowRamDevice guards: $g, expected at least 5\n";
    print $s;
' < "$tracker" > "$tracker.new" || fail 'ServicetrackerQcom edit failed.'
mv -- "$tracker.new" "$tracker"

printf -- '- Rebuilding miui-services.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'miui-services.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || \
    fail "Rebuild: expected $classes_before classes, got $classes_after."

mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system_ext/framework/miui-services.jar"
printf -- '- Qualcomm servicetracker: ServicetrackerQcom reports turned off.\n' >&2
