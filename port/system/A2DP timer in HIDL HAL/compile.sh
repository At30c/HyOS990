#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: cancels the A2DP start/suspend timer on the HIDL path (apps stage).
#
# In the HyperOS OS4.0.5.0 libbluetooth_jni.so (com.android.bt APEX),
# bluetooth::audio::a2dp::ack_stream_started (a2dp_encoding.cc:212) picks the path
# by GetHalTransport(): 1 = HIDL, 2 = AIDL. The AIDL branch calls
# btif_av_cancel_start_suspend_timer and then the AIDL ack; the HIDL branch only calls the
# HIDL ack. With the S20+ Bluetooth Audio HIDL 2.1 provider, the timer armed in
# StartRequest is never cancelled and, 15 s later, btif_av_start_suspend_timer_timeout
# disconnects the headset. Disassembly survey (llvm-objdump) in
# docs/bluetooth-a2dp.md.
#
# Patch (24 bytes, same size, checked by a unique pattern):
#   b.ne <AIDL branch>    -> b.ne <cmp w8, #2> (w8 already has the transport)
#   mov w0, w19           -> bl btif_av_cancel_start_suspend_timer
#   bl <ack HIDL>         -> mov w0, w19
#   b <end>               -> bl <ack HIDL>
#   bl GetHalTransport    -> b <end>
#   and w8, w0, #0xff     -> nop
# The targets are relative and only valid for this binary: the exact pattern count
# refuses another HyperOS version.
#
# The ext4 payload is edited in place (debugfs bmap), without mounting; AVB footer and
# apex_pubkey with the project key (scripts/avb.sh) and container signed by
# scripts/sign_apk.sh, as in the system/BPF on kernel 4.19 module.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf -- '%s\n' "$*" >&2; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apex check-deps 2>/dev/null || hyos_check_dependencies apex check-deps
AVB="$ROOT/scripts/avb.sh"
SIGN=${HYOS_SIGN_APK:-$ROOT/scripts/sign_apk.sh}

LIB=/lib64/libbluetooth_jni.so
OLD=81000054e003132a5123029424000014c27f0194081c0012
NEW=c1000054a606fb97e003132a50230294230000141f2003d5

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

info '- libbluetooth_jni.so: HIDL ack_stream_started cancels the start timer'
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
e2fsck -fn "$img" >/dev/null 2>&1 || fail 'Payload inconsistent after the patch (e2fsck).'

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
rm -rf -- "$w/zip" "$w/payload.img" "$w/lib.so"
