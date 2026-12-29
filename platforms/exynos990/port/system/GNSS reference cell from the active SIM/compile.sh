#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: GNSS reference cell without the SIM slot that has no service (29/12/2026).
#
# When the Broadcom GNSS engine asks for a reference cell (the location ID of its network assistance),
# GnssLocationProvider.requestRefLocation takes the registered cells of every phone and prefers GSM, then UMTS, then
# LTE. On the S20+ the slot of a SIM that is powered down (system/Physical SIM toggle) keeps reporting a registered
# UMTS cell with MCC and MNC 000 (Samsung RIL: GET_CELL_INFO_LIST [PHONE0], alpha "000000", -113 dBm), so that cell won
# over the LTE cell of the active SIM and the chip got an all-zero reference. getCidFromCellIdentity now returns -1,
# its existing "no usable cell" value, for a cell without a valid country.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/system/framework/services.jar"
[[ -f $src ]] || fail "port services.jar missing: $src"
work="$HYOS_BUILD_DIR/services"
out_jar="$HYOS_BUILD_DIR/services.jar"

printf -- '- Decompiling services.jar for the GNSS reference cell...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
smali_count=$(find "$work" -path "$work/smali*" -name '*.smali' | wc -l)
(( smali_count == classes_before )) || \
    fail "Decompilation lost classes: $classes_before in the dex, $smali_count in smali."
[[ -n $(find "$work" -path '*/com/android/server/pm/HyosPlatformSignature.smali') ]] || \
    fail 'Earlier signature patch missing from services.jar; invalid module order.'

gnss=$(find "$work" -path '*/com/android/server/location/gnss/GnssLocationProvider.smali')
[[ -n $gnss && $(wc -l <<< "$gnss") == 1 ]] || fail 'GnssLocationProvider.smali not found or repeated.'
perl -0777 -e '
    local $/; my $s = <STDIN>;
    my $sig = ".method private static getCidFromCellIdentity(Landroid/telephony/CellIdentity;)J";
    my $start = index($s, $sig); $start >= 0 or die "getCidFromCellIdentity not found\n";
    index($s, $sig, $start + 1) < 0 or die "getCidFromCellIdentity repeated\n";
    my $end = index($s, ".end method", $start); my $m = substr($s, $start, $end - $start);
    $m =~ /CellIdentity;->getMccString\(\)/ and die "getCidFromCellIdentity already checks the country (applied twice?)\n";
    $m =~ /^    \.locals 4$/m or die "getCidFromCellIdentity: unexpected .locals (v2 and v3 are reused)\n";
    $m =~ /^    if-nez p0, :cond_0$/m or die "getCidFromCellIdentity: null check not found\n";
    my $n = () = $m =~ /^    :cond_0$/mg; $n == 1 or die "getCidFromCellIdentity: :cond_0 appears $n times\n";
    my $code = "    :cond_0\n"
        . "    # HYOS990-GNSS-CELL: no cell without a valid country (a SIM slot without service reports MCC 000)\n"
        . "    invoke-virtual {p0}, Landroid/telephony/CellIdentity;->getMccString()Ljava/lang/String;\n\n"
        . "    move-result-object v2\n\n"
        . "    if-eqz v2, :hyos_no_cell\n\n"
        . "    const-string v3, \"000\"\n\n"
        . "    invoke-virtual {v3, v2}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z\n\n"
        . "    move-result v3\n\n"
        . "    if-eqz v3, :hyos_cell_ok\n\n"
        . "    :hyos_no_cell\n"
        . "    const-wide/16 v0, -0x1\n\n"
        . "    return-wide v0\n\n"
        . "    :hyos_cell_ok\n";
    $m =~ s/^    :cond_0\n/$code/m;
    substr($s, $start, $end - $start) = $m;
    print $s;
' < "$gnss" > "$gnss.new" || fail 'GNSS reference cell edit failed.'
mv -- "$gnss.new" "$gnss"
grep -q 'HYOS990-GNSS-CELL' "$gnss" || fail 'GNSS reference cell edit missing after the patch.'

printf -- '- Rebuilding services.jar with the GNSS reference cell check...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'services.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || fail "Rebuild: expected $classes_before classes, got $classes_after."
unzip -Z1 "$out_jar" | grep -x 'META-INF/MANIFEST.MF' >/dev/null || \
    fail 'rebuilt services.jar without META-INF/MANIFEST.MF.'

mkdir -p -- "$HYOS_OUTPUT_DIR/system/system/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system/system/framework/services.jar"
printf -- '- GNSS: reference cell skips cells without a valid country.\n' >&2
