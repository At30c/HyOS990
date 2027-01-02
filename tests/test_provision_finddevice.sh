#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
export HYOS_ROOT_DIR=$ROOT  # module scripts find the repository with it (docs/porting.md)
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/device.sh"
module="$ROOT/port/system_ext/Skip Find Device"
# The HyperOS donor extraction the port uses (scripts/port.sh: hyos_donor_dir of the device).
hyos_load_device y2slte || { printf 'Error: device y2slte not found.\n' >&2; exit 1; }
donor=$(hyos_donor_dir) || exit 1
source_apk="$donor/fs/system_ext/priv-app/Provision/Provision.apk"
[[ -f $source_apk ]] || { printf 'Error: real Provision.apk missing: %s\n' "$source_apk" >&2; exit 1; }
hyos_check_dependencies apk check-deps >/dev/null 2>&1 || { printf 'Error: apk dependencies missing.\n' >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
base="$work/extract/fs/system_ext/priv-app/Provision"
mkdir -p -- "$base" "$work/build" "$work/output"
cp -- "$source_apk" "$base/Provision.apk"
hash_before=$(sha256sum -- "$base/Provision.apk" | awk '{print $1}')

run() {
    HYOS_MODULE_DIR="$module" HYOS_EXTRACT_HYPEROS="$work/extract" \
        HYOS_BUILD_DIR="$work/build" HYOS_OUTPUT_DIR="$work/output" \
        HYOS_DEVICE=y2slte bash "$module/compile.sh"
}

if ! run > "$work/compile.log" 2>&1; then
    cat -- "$work/compile.log" >&2
    exit 1
fi
output="$work/output/system_ext/priv-app/Provision/Provision.apk"
[[ -f $output ]] || { printf 'Error: output APK was not written.\n' >&2; exit 1; }

classes_before=$("$ROOT/scripts/dex_info.sh" "$source_apk" --classes)
classes_after=$("$ROOT/scripts/dex_info.sh" "$output" --classes)
[[ $classes_before == "$classes_after" ]] || { printf 'Error: classes changed: %s -> %s.\n' "$classes_before" "$classes_after" >&2; exit 1; }

apktool d -q -f -o "$work/check" "$output" >&2
target=$(find "$work/check" -path '*/com/android/provision/activities/DefaultActivity$FindDeviceState.smali')
[[ -n $target && $(wc -l <<< "$target") == 1 ]] || { printf 'Error: FindDeviceState class missing or repeated in the result.\n' >&2; exit 1; }
perl -0 -ne 'if (/(\.method public isAvailable\(Z\)Z.*?\.end method)/s) { print "$1\n" }' "$target" > "$work/method.log"
grep -q 'const/4 v0, 0x1' "$work/method.log" || { printf 'Error: isAvailable(Z) does not return available.\n' >&2; exit 1; }
if grep -q 'getLastSessionUserId\|lastSessionUserId\|finddevice\.provider' "$work/method.log"; then
    printf 'Error: isAvailable(Z) still queries the Find Device provider.\n' >&2
    exit 1
fi

target_run=$(find "$work/check" -path '*/com/android/provision/activities/DefaultActivity$StateMachine.smali')
[[ -n $target_run && $(wc -l <<< "$target_run") == 1 ]] || { printf 'Error: StateMachine class missing or repeated in the result.\n' >&2; exit 1; }
perl -0 -ne 'if (/(\.method public run\(I\)V.*?\.end method)/s) { print "$1\n" }' "$target_run" > "$work/run.log"
grep -Fq 'instance-of v0, v0, Lcom/android/provision/activities/DefaultActivity$FindDeviceState;' "$work/run.log" || { printf 'Error: run(I) does not recognize FindDeviceState.\n' >&2; exit 1; }
grep -Fq 'const/4 p1, -0x1' "$work/run.log" || { printf 'Error: run(I) does not force the next step.\n' >&2; exit 1; }
grep -Fq 'goto :goto_0' "$work/run.log" || { printf 'Error: run(I) does not branch to transitToNext.\n' >&2; exit 1; }
grep -Fq 'invoke-direct {p0}, Lcom/android/provision/activities/DefaultActivity$StateMachine;->transitToNext()V' "$work/run.log" || { printf 'Error: transitToNext was not preserved.\n' >&2; exit 1; }
# Validate the decision, not only the presence of the instructions: keep the original
# logic when the state is not FindDevice or the result is not zero.
perl -0 -e '
    local $/; my $s = <STDIN>;
    $s =~ /instance-of v0, v0, Lcom\/android\/provision\/activities\/DefaultActivity\$FindDeviceState;\s+if-eqz v0, (:\w+)\s+if-nez p1, \1\s+const\/4 p1, -0x1/s
        or die "FindDevice+0 branches inverted or diverging\n";
' < "$work/run.log" || { printf 'Error: run(I) does not limit the advance to the FindDeviceState result 0.\n' >&2; exit 1; }

hash_after=$(sha256sum -- "$base/Provision.apk" | awk '{print $1}')
[[ $hash_before == "$hash_after" ]] || { printf 'Error: the original APK was modified.\n' >&2; exit 1; }

rm -f -- "$base/Provision.apk"
if run > "$work/missing.log" 2>&1; then
    printf 'Error: the build accepted a missing APK.\n' >&2
    exit 1
fi
grep -q 'original Provision.apk missing' "$work/missing.log" || { printf 'Error: the missing-APK message did not appear.\n' >&2; exit 1; }

printf 'Provision: Find Device skipped, result 0 advances, classes preserved and source intact.\n'
