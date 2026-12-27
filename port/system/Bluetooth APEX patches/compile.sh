#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: changes to the HyperOS Bluetooth APEX (com.android.bt), apps stage. Both edit the ext4 payload in
# place (debugfs bmap, same file sizes), without mounting; AVB footer and apex_pubkey with the project key
# (scripts/avb.sh) and container signed by scripts/sign_apk.sh, as in the system/BPF on kernel 4.19 module.
#
# 1. Exynos 990 only: the A2DP start/suspend timer on the HIDL path (07/12/2026, docs/bluetooth-a2dp.md).
#    In the HyperOS OS4.0.5.0 libbluetooth_jni.so, bluetooth::audio::a2dp::ack_stream_started
#    (a2dp_encoding.cc:212) picks the path by GetHalTransport(): 1 = HIDL, 2 = AIDL. The AIDL branch calls
#    btif_av_cancel_start_suspend_timer and then the AIDL ack; the HIDL branch only calls the HIDL ack. With
#    the S20+ Bluetooth Audio HIDL 2.1 provider, the timer armed in StartRequest is never cancelled and,
#    15 s later, btif_av_start_suspend_timer_timeout disconnects the headset. Disassembly survey
#    (llvm-objdump) in docs/bluetooth-a2dp.md. Patch (24 bytes, same size, checked by a unique pattern):
#      b.ne <AIDL branch>    -> b.ne <cmp w8, #2> (w8 already has the transport)
#      mov w0, w19           -> bl btif_av_cancel_start_suspend_timer
#      bl <ack HIDL>         -> mov w0, w19
#      b <end>               -> bl <ack HIDL>
#      bl GetHalTransport    -> b <end>
#      and w8, w0, #0xff     -> nop
#    The targets are relative and only valid for this binary: the exact pattern count refuses another
#    HyperOS version. The Exynos 9611 vendor uses the AIDL path, whose branch already cancels the timer.
#
# 2. All platforms: aptX HD without Qualcomm split A2DP (27/12/2026, owner's request). The Bluetooth app
#    takes the aptX HD priority only when the controller reports the Qualcomm split A2DP aptX HD feature,
#    so it stayed disabled (-1) although the stack has the AOSP aptX HD software encoder. aptxhd_patch.pl
#    forces that check to true in classes.dex (stored in the APK, so in place) and fixes the dex and zip
#    checksums; the APK keeps its signing block (preinstalled APKs on a verified partition are not
#    re-verified). Tested on the M21s with a bind mount: aptX HD 5001 in dumpsys, accepted by the native
#    codec init. LDAC stays off: the stack has no LDAC encoder.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf -- '%s\n' "$*" >&2; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apex check-deps 2>/dev/null || hyos_check_dependencies apex check-deps
AVB="$ROOT/scripts/avb.sh"
SIGN=${HYOS_SIGN_APK:-$ROOT/scripts/sign_apk.sh}
here=${HYOS_MODULE_DIR:?}

src="$HYOS_EXTRACT_HYPEROS/fs/system/system/apex/com.android.bt.apex"
[[ -f $src ]] || fail "Bluetooth APEX missing: $src"
w="$HYOS_BUILD_DIR/bt-apex"
rm -rf -- "$w"; mkdir -p -- "$w"

info '- Extracting the Bluetooth APEX'
unzip -Z1 "$src" > "$w/contents.txt"
if grep -qx original_apex "$w/contents.txt"; then unzip -p "$src" original_apex > "$w/original.apex"
else cp -- "$src" "$w/original.apex"; fi
unzip -p "$w/original.apex" apex_payload.img > "$w/payload.img"
avbroot avb unpack -q -i "$w/payload.img" --output-info "$w/payload.toml" --output-raw "$w/raw.img" \
    --log-level warn || fail 'APEX payload without a readable AVB footer.'
img="$w/raw.img"
dbg() { debugfs -R "$1" "$img" 2>/dev/null; }
[[ $(dbg stats | sed -n 's/^Block size: *//p') == 4096 ]] || fail 'APEX payload block size is not 4096.'

# Writes over FILE in the image the 4 KiB blocks where NEW differs from OLD (same size).
write_changed_blocks() {
    local file=$1 old=$2 new=$3 blk phys
    [[ $(stat -c %s "$old") == "$(stat -c %s "$new")" ]] || fail "$file: patched copy has another size."
    while read -r blk; do
        phys=$(dbg "bmap $file $blk" | tail -n1)
        [[ $phys =~ ^[1-9][0-9]*$ ]] || fail "bmap failed on $file block $blk."
        perl -e 'my ($img, $at, $new, $from, $o) = @ARGV;
            open(my $n, "<", $new) or die "$!\n"; binmode $n; seek($n, $from, 0); my $len = read($n, my $b, 4096);
            open(my $s, "<", $o) or die "$!\n"; binmode $s; seek($s, $from, 0); read($s, my $ob, $len);
            open(my $h, "+<", $img) or die "$!\n"; binmode $h; seek($h, $at, 0); read($h, my $cur, $len);
            $cur eq $ob or die "unexpected content in the image\n";
            seek($h, $at, 0); print $h $b; close($h) or die "$!\n";' \
            "$img" $(( phys * 4096 )) "$new" $(( blk * 4096 )) "$old" || fail "Write failed on $file."
    done < <(perl -e 'open(my $a, "<", $ARGV[0]) or die; open(my $b, "<", $ARGV[1]) or die; binmode $a; binmode $b;
        my $i = 0; while ((my $n = read($a, my $x, 4096)) > 0) { read($b, my $y, 4096); print "$i\n" if $x ne $y; $i++ }' "$old" "$new")
    rm -f -- "$w/check.bin"; dbg "dump $file $w/check.bin" >/dev/null
    cmp -s -- "$w/check.bin" "$new" || fail "$file: check after writing failed."
    rm -f -- "$w/check.bin"
}

if [[ ${HYOS_DEV_PLATFORM:-exynos990} == exynos990 ]]; then
    info '- libbluetooth_jni.so: HIDL ack_stream_started cancels the start timer'
    LIB=/lib64/libbluetooth_jni.so
    OLD=81000054e003132a5123029424000014c27f0194081c0012
    NEW=c1000054a606fb97e003132a50230294230000141f2003d5
    dbg "dump $LIB $w/lib.so" >/dev/null
    [[ -s $w/lib.so ]] || fail "$LIB missing in the payload."
    mapfile -t offs < <(perl -e 'binmode STDIN; local $/; my $d = <STDIN>; my $p = pack("H*", $ARGV[0]);
        my $i = 0; while (($i = index($d, $p, $i)) >= 0) { print "$i\n"; $i++ }' "$OLD" < "$w/lib.so")
    (( ${#offs[@]} == 1 )) || fail "Pattern found ${#offs[@]} time(s) in $LIB, expected 1 (different HyperOS version?)."
    off=${offs[0]} len=$(( ${#OLD} / 2 ))
    (( off / 4096 == (off + len - 1) / 4096 )) || fail 'Pattern crosses blocks; adjust the patch.'
    phys=$(dbg "bmap $LIB $(( off / 4096 ))" | tail -n1)
    [[ $phys =~ ^[1-9][0-9]*$ ]] || fail "bmap failed on $LIB."
    perl -e 'my ($f, $at, $o, $n) = @ARGV; open(my $h, "+<", $f) or die "$!\n"; binmode $h;
        seek($h, $at, 0); read($h, my $b, length(pack("H*", $o)));
        $b eq pack("H*", $o) or die "unexpected content in the image\n";
        seek($h, $at, 0); print $h pack("H*", $n); close($h) or die "$!\n";' \
        "$img" $(( phys * 4096 + off % 4096 )) "$OLD" "$NEW" || fail "Write failed on $LIB."
    rm -f -- "$w/lib.so"; dbg "dump $LIB $w/lib.so" >/dev/null
    perl -e 'binmode STDIN; local $/; my $d = <STDIN>; my ($o, $n) = (pack("H*", $ARGV[0]), pack("H*", $ARGV[1]));
        my $co = () = $d =~ /\Q$o\E/g; my $cn = () = $d =~ /\Q$n\E/g; exit(($co == 0 && $cn == 1) ? 0 : 1)' \
        "$OLD" "$NEW" < "$w/lib.so" || fail 'Check after writing failed.'
    rm -f -- "$w/lib.so"
fi

info '- Bluetooth.apk: aptX HD without Qualcomm split A2DP'
mapfile -t apks < <(dbg 'ls -p /app' | awk -F/ '$6 ~ /^Bluetooth@/ {print $6}')
(( ${#apks[@]} == 1 )) || fail "expected one /app/Bluetooth@* directory in the payload, found ${#apks[@]}."
APK="/app/${apks[0]}/Bluetooth.apk"
dbg "dump $APK $w/Bluetooth.apk" >/dev/null
[[ -s $w/Bluetooth.apk ]] || fail "$APK missing in the payload."
perl "$here/aptxhd_patch.pl" "$w/Bluetooth.apk" "$w/Bluetooth.new.apk" || fail 'aptX HD patch failed (different Bluetooth app?).'
unzip -tq "$w/Bluetooth.new.apk" >/dev/null || fail 'patched Bluetooth.apk fails the zip check.'
write_changed_blocks "$APK" "$w/Bluetooth.apk" "$w/Bluetooth.new.apk"
rm -f -- "$w/Bluetooth.apk" "$w/Bluetooth.new.apk"
e2fsck -fn "$img" >/dev/null 2>&1 || fail 'Payload inconsistent after the patches (e2fsck).'

info '- Signing the payload (AVB, project key) and the APEX container'
cp -- "$img" "$w/raw.pre"
"$AVB" sign "$img" '' "$w/payload.img" || fail 'Payload AVB signing failed.'
pub=$("$AVB" pubkey)
avbroot avb verify -i "$img" -p "$pub" --log-level error >/dev/null || fail 'Signed payload does not match the project AVB key.'
avbroot avb unpack -q -i "$img" --output-info "$w/check.toml" --output-raw "$w/check.raw" --log-level error ||
    fail 'Invalid payload hash tree.'
cmp -s -- "$w/check.raw" "$w/raw.pre" || fail 'Signed payload data differs from the edited data.'
rm -f -- "$w/check.raw" "$w/check.toml" "$w/raw.pre"
mkdir -p -- "$w/zip"
mv -- "$img" "$w/zip/apex_payload.img"
cp -- "$pub" "$w/zip/apex_pubkey"
cp -- "$w/original.apex" "$w/new.apex"
zip -q -d "$w/new.apex" apex_payload.img apex_pubkey
(cd -- "$w/zip" && zip -q -0 -X "$w/new.apex" apex_payload.img apex_pubkey)
"$SIGN" sign "$w/new.apex" >&2 || fail 'APEX container signing failed.'

out="$HYOS_OUTPUT_DIR/system/system/apex/com.android.bt.apex"
mkdir -p -- "$(dirname -- "$out")"
cp -- "$w/new.apex" "$out"
info "- APEX ready: $(du -h "$out" | cut -f1)"
rm -rf -- "$w/zip" "$w/payload.img"
