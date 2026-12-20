#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_EXTRACT_HYPEROS/fs/system_ext/priv-app/Provision/Provision.apk"
[[ -f $src ]] || fail "original Provision.apk missing: $src"
work="$HYOS_BUILD_DIR/provision"
out="$HYOS_BUILD_DIR/Provision.apk"
mkdir -p -- "$HYOS_BUILD_DIR" "$HYOS_OUTPUT_DIR"
rm -rf -- "$work"
mkdir -p -- "$work"

printf -- '- Decompiling Provision.apk...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
smali_count=$(find "$work" -path "$work/smali*" -name '*.smali' | wc -l)
(( smali_count == classes_before )) || fail "Decompilation lost classes: $classes_before in the dex, $smali_count in smali."

target=$(find "$work" -path '*/com/android/provision/activities/DefaultActivity$FindDeviceState.smali')
[[ -n $target && $(wc -l <<< "$target") == 1 ]] || fail 'DefaultActivity$FindDeviceState.smali not found (or repeated).'
[[ $(grep -c '^\.method public isAvailable(Z)Z$' "$target") == 1 ]] || fail 'isAvailable(Z) not found (or repeated).'

perl -0 -e '
    local $/; my $s = <STDIN>;
    my $sig = q{.method public isAvailable(Z)Z};
    my $start = index($s, $sig);
    $start >= 0 or die "isAvailable(Z) not found\n";
    my $end = index($s, ".end method", $start);
    $end > $start or die "end of isAvailable(Z) not found\n";
    my $new = ".method public isAvailable(Z)Z\n    .locals 1\n\n    const/4 v0, 0x1\n\n    return v0\n";
    substr($s, $start, $end - $start) = $new;
    print $s;
' < "$target" > "$target.new" || fail 'isAvailable(Z) edit failed.'
mv -- "$target.new" "$target"

perl -0 -ne 'if (/(\.method public isAvailable\(Z\)Z.*?\.end method)/s) { print "$1\n" }' "$target" > "$HYOS_BUILD_DIR/isAvailable.log"
grep -q 'const/4 v0, 0x1' "$HYOS_BUILD_DIR/isAvailable.log" || fail 'isAvailable(Z) does not return available.'
if grep -q 'getLastSessionUserId\|lastSessionUserId\|finddevice\.provider' "$HYOS_BUILD_DIR/isAvailable.log"; then
    fail 'isAvailable(Z) still queries the Find Device provider.'
fi
cat -- "$HYOS_BUILD_DIR/isAvailable.log" >&2

target_run=$(find "$work" -path '*/com/android/provision/activities/DefaultActivity$StateMachine.smali')
[[ -n $target_run && $(wc -l <<< "$target_run") == 1 ]] || fail 'DefaultActivity$StateMachine.smali not found (or repeated).'
[[ $(grep -c '^\.method public run(I)V$' "$target_run") == 1 ]] || fail 'run(I) not found (or repeated).'

perl -0 -e '
    local $/; my $s = <STDIN>;
    my $sig = q{.method public run(I)V};
    my $start = index($s, $sig);
    $start >= 0 or die "run(I) not found\n";
    my $end = index($s, ".end method", $start);
    $end > $start or die "end of run(I) not found\n";
    my $chapter = substr($s, $start, $end - $start);
    # The line number changes between HyperOS builds (1473 on OS4.0.5.0 nezha, 1476 on OS4.0.7.0 mist).
    my $call = "    invoke-static {}, Lcom/android/provision/utils/PageIntercepHelper;->getInstance()Lcom/android/provision/utils/PageIntercepHelper;";
    my $new = "    iget-object v0, p0, Lcom/android/provision/activities/DefaultActivity\$StateMachine;->mCurrentState:Lcom/android/provision/activities/DefaultActivity\$State;\n\n    instance-of v0, v0, Lcom/android/provision/activities/DefaultActivity\$FindDeviceState;\n\n    if-eqz v0, :cond_hyos_keep\n\n    if-nez p1, :cond_hyos_keep\n\n    const/4 p1, -0x1\n\n    goto :cond_2\n\n    :cond_hyos_keep\n";
    my $count = ($chapter =~ s/(    \.line \d+\n\Q$call\E)/$new$1/);
    $count == 1 or die "insertion point in run(I) not found\n";
    substr($s, $start, $end - $start) = $chapter;
    print $s;
' < "$target_run" > "$target_run.new" || fail 'run(I) edit failed.'
mv -- "$target_run.new" "$target_run"

perl -0 -ne 'if (/(\.method public run\(I\)V.*?\.end method)/s) { print "$1\n" }' "$target_run" > "$HYOS_BUILD_DIR/run.log"
grep -q 'instance-of v0, v0, Lcom/android/provision/activities/DefaultActivity\$FindDeviceState;' "$HYOS_BUILD_DIR/run.log" || fail 'run(I) does not recognize FindDeviceState.'
grep -q 'const/4 p1, -0x1' "$HYOS_BUILD_DIR/run.log" || fail 'run(I) does not force the next step.'
grep -q 'goto :cond_2' "$HYOS_BUILD_DIR/run.log" || fail 'run(I) does not branch to transitToNext.'
cat -- "$HYOS_BUILD_DIR/run.log" >&2

printf -- '- Rebuilding Provision.apk...\n' >&2
apktool b -q -o "$out" "$work" >&2
classes_after=$("$ROOT/scripts/dex_info.sh" "$out" --classes)
(( classes_after == classes_before )) || fail "Rebuild changed classes: expected $classes_before, got $classes_after."

mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/priv-app/Provision"
cp -- "$out" "$HYOS_OUTPUT_DIR/system_ext/priv-app/Provision/Provision.apk"
printf -- '- Find Device skipped: isAvailable(Z) returns available and result 0 advances to the next step.\n' >&2
