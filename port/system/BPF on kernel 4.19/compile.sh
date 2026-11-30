#!/usr/bin/env bash
# HyOS990: allows Android 17 (HyperOS) BPF on the S20+ 4.19 kernel (apps stage).
#
# EXPLICIT BASE: tethering_legacy module from the At30c/ShitStockModOrSomething fork
# (platform/exynos990/patches/tethering_legacy/customize.sh and patches 0001/0002 of
# service-connectivity.jar; author Ats0c_; UN1CA fork, GPL-3.0-or-later). From the
# original come the idea and the four fixes: disabling the kernel version locks
# of netbpfload and libnetd_updatable (unconditional branch to the normal
# continuation, without faking the kernel version, which picks the 4.19 variants of the
# programs), extending the maximum API of the 4.19 ingress/egress_stats variants in
# netd.o and disabling the two ringbuf consumers of service-connectivity.jar.
#
# Adaptations to HyperOS OS4.0.5.0 (Android 17, com.android.tethering APEX):
#   - the byte patterns were surveyed again in the HyperOS binaries
#     (disassembly with llvm-objdump; see docs/bpf-kernel-419.md), with an exact count
#     of occurrences instead of a fixed SHA-256;
#   - netbpfload: locks 25Q2 (5.4), 25Q4 (5.10) and also 26Q4 (5.15);
#   - the HyperOS netd.o comes in two objects (netd.o and netd@funcs.o): both edited;
#   - the smali edits are by pattern (the getLocalNetEventListener signature
#     changed in HyperOS), not by line patch;
#   - the ext4 payload is edited without mounting and without rebuilding: bytes in place
#     (debugfs bmap) for the binaries and jar swap with the original owner, mode and SELinux
#     label; AVB footer and apex_pubkey with the project AVB key (scripts/avb.sh);
#     container signed by scripts/sign_apk.sh (zipalign 4096).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf -- '%s\n' "$*" >&2; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apex check-deps 2>/dev/null || hyos_check_dependencies apex check-deps
AVB="$ROOT/scripts/avb.sh"
SIGN=${HYOS_SIGN_APK:-$ROOT/scripts/sign_apk.sh}

src="$HYOS_EXTRACT_HYPEROS/fs/system/system/apex/com.android.tethering.capex"
[[ -f $src ]] || fail "tethering APEX missing: $src"
w="$HYOS_BUILD_DIR/tethering"
rm -rf -- "$w"; mkdir -p -- "$w"

# --- Original APEX and payload without the AVB footer -------------------------------
info '- Extracting the tethering APEX'
# Consumes the whole listing: grep -q in a pipe could interrupt unzip with SIGPIPE.
unzip -Z1 "$src" > "$w/contents-capex.txt"
if grep -qx original_apex "$w/contents-capex.txt"; then unzip -p "$src" original_apex > "$w/original.apex"
else cp -- "$src" "$w/original.apex"; fi
unzip -p "$w/original.apex" apex_payload.img > "$w/payload.img"
avbroot avb unpack -q -i "$w/payload.img" --output-info "$w/payload.toml" --output-raw "$w/raw.img" \
    --log-level warn || fail 'APEX payload without a readable AVB footer.'
img="$w/raw.img"

dbg() { debugfs -R "$1" "$img" 2>/dev/null; }

# Swaps bytes of a file inside the ext4 image, in place (same size), checking
# the original content. The pattern must appear exactly COUNT times in the file.
patch_bytes() { # patch_bytes PATH OLD NEW COUNT DESCRIPTION
    local path=$1 old=$2 new=$3 count=$4 desc=$5 off pos end blk inblk n phys
    (( ${#old} == ${#new} )) || fail "Patterns of different sizes ($desc)."
    rm -f -- "$w/cur.bin"; dbg "dump $path $w/cur.bin" >/dev/null
    [[ -s $w/cur.bin ]] || fail "$path missing in the payload."
    local -a offs
    mapfile -t offs < <(perl -e 'binmode STDIN; local $/; my $d = <STDIN>; my $p = pack("H*", $ARGV[0]);
        my $i = 0; while (($i = index($d, $p, $i)) >= 0) { print "$i\n"; $i++ }' "$old" < "$w/cur.bin")
    (( ${#offs[@]} == count )) || fail "$desc: pattern found ${#offs[@]} time(s) in $path, expected $count (different HyperOS version?)."
    for off in "${offs[@]}"; do
        pos=$off; end=$(( off + ${#old} / 2 ))
        while (( pos < end )); do
            blk=$(( pos / 4096 )) inblk=$(( pos % 4096 ))
            n=$(( 4096 - inblk )); (( n > end - pos )) && n=$(( end - pos ))
            phys=$(dbg "bmap $path $blk" | tail -n1)
            [[ $phys =~ ^[1-9][0-9]*$ ]] || fail "bmap failed on $path (block $blk)."
            perl -e 'my ($f, $at, $o, $n) = @ARGV; open(my $h, "+<", $f) or die "$!\n"; binmode $h;
                seek($h, $at, 0); read($h, my $b, length(pack("H*", $o)));
                $b eq pack("H*", $o) or die "unexpected content in the image\n";
                seek($h, $at, 0); print $h pack("H*", $n); close($h) or die "$!\n";' \
                "$img" $(( phys * 4096 + inblk )) "${old:$(( (pos - off) * 2 )):$(( n * 2 ))}" \
                "${new:$(( (pos - off) * 2 )):$(( n * 2 ))}" || fail "Write failed on $path."
            pos=$(( pos + n ))
        done
    done
    rm -f -- "$w/cur.bin"; dbg "dump $path $w/cur.bin" >/dev/null
    perl -e 'binmode STDIN; local $/; my $d = <STDIN>; my ($o, $n, $c) = (pack("H*", $ARGV[0]), pack("H*", $ARGV[1]), $ARGV[2]);
        my $co = () = $d =~ /\Q$o\E/g; my $cn = () = $d =~ /\Q$n\E/g; exit(($co == 0 && $cn >= $c) ? 0 : 1)' \
        "$old" "$new" "$count" < "$w/cur.bin" || fail "$desc: check after writing failed."
    info "  $desc ($count×; $path)"
}

# Replaces a file in the image keeping owner, mode and SELinux label; grows the
# image when space is short.
replace_file() { # replace_file PATH LOCAL_FILE
    local path=$1 local_file=$2 st uid gid mode need free count
    st=$(dbg "stat $path")
    uid=$(awk '/^User:/ { print $2 }' <<< "$st") gid=$(awk '/^User:/ { print $4 }' <<< "$st")
    mode=$(grep -o 'Mode: *[0-7]*' <<< "$st" | awk '{ print $2 }')
    [[ $uid =~ ^[0-9]+$ && $gid =~ ^[0-9]+$ && $mode =~ ^[0-7]+$ ]] || fail "Unreadable metadata of $path."
    rm -f -- "$w/selinux"; dbg "ea_get -f $w/selinux $path security.selinux" >/dev/null
    [[ -s $w/selinux ]] || fail "SELinux label of $path missing."
    need=$(( ($(stat -c %s "$local_file") + 4095) / 4096 + 64 ))
    free=$(dumpe2fs -h "$img" 2>/dev/null | awk -F: '/^Free blocks/ { gsub(/ /, "", $2); print $2 }')
    if (( free < need )); then
        count=$(dumpe2fs -h "$img" 2>/dev/null | awk -F: '/^Block count/ { gsub(/ /, "", $2); print $2 }')
        e2fsck -fy "$img" >/dev/null 2>&1 || (( $? < 4 )) || fail "e2fsck failed before growing the payload."
        resize2fs -f "$img" $(( count + need )) >/dev/null 2>&1 || fail 'resize2fs failed on the payload.'
    fi
    printf '%s\n' "rm $path" "write $local_file $path" "set_inode_field $path uid $uid" \
        "set_inode_field $path gid $gid" "set_inode_field $path mode $(printf 0%o $(( 8#100000 | 8#$mode )))" \
        "ea_set -f $w/selinux $path security.selinux" > "$w/cmds"
    debugfs -w -f "$w/cmds" "$img" >/dev/null 2>&1 || fail "debugfs failed to replace $path."
    e2fsck -fn "$img" >/dev/null 2>&1 || fail "Payload inconsistent after replacing $path (e2fsck)."
    # The "User: ... Group: ... Size: N" line of the debugfs stat carries the size.
    st=$(dbg "stat $path" | awk '/^User:/ { for (i = 1; i < NF; i++) if ($i == "Size:") print $(i + 1) }')
    [[ $st == "$(stat -c %s "$local_file")" ]] || fail "Size of $path does not match after the replacement."
    st=$(dbg "stat $path")
    [[ $(awk '/^User:/ { print $2 ":" $4 }' <<< "$st") == "$uid:$gid" &&
        $(grep -o 'Mode: *[0-7]*' <<< "$st" | awk '{ print $2 }') == "$mode" ]] ||
        fail "Owner or mode of $path do not match after the replacement."
    rm -f -- "$w/selinux.new"; dbg "ea_get -f $w/selinux.new $path security.selinux" >/dev/null
    cmp -s -- "$w/selinux" "$w/selinux.new" || fail "SELinux label of $path does not match after the replacement."
}

# --- 1) netbpfload: kernel version locks ---------------------------------------------
# Each lock is "tbz wN, #0, <continuation>" on the platform version flag, after
# comparing the kernel version; it becomes "b <continuation>" (the error is never reached).
# The real kernel version is still used to pick the 4.19 variants.
info '- netbpfload: kernel locks 5.4 (25Q2), 5.10 (25Q4) and 5.15 (26Q4)'
patch_bytes /bin/netbpfload 680100542b8344392b010036a1fffff0 680100542b83443909000014a1fffff0 1 \
    'lock 25Q2 (kernel 5.4): tbz -> b +0x24'
patch_bytes /bin/netbpfload 6a0800904a914439ca000036a1fffff0 6a0800904a91443906000014a1fffff0 1 \
    'lock 25Q4 (kernel 5.10): tbz -> b +0x18'
patch_bytes /bin/netbpfload 6808009008a1443928010036a1fffff0 6808009008a1443909000014a1fffff0 1 \
    'lock 26Q4 (kernel 5.15): tbz -> b +0x24'

# --- 2) libnetd_updatable.so: the same 25Q2 (5.4) lock in netd initialization -------
info '- libnetd_updatable.so: kernel lock 5.4 (25Q2)'
patch_bytes /lib64/libnetd_updatable.so 680000f00871403988060036e0830191 680000f00871403934000014e0830191 1 \
    'lock 25Q2 (kernel 5.4): tbz -> b +0xd0'

# --- 3) netd.o: 4.19 ingress/egress_stats variants up to API 37 ---------------------
# android_prog_def: min_kver 4.19, max_kver 5.4, API 3300 to 3600 -> maximum API 65536.
# Only these two records have this combination (ingress_stats_4_19_t and egress_stats_4_19_t).
info '- netd.o: 4.19 ingress/egress_stats variants enabled for API 37'
for obj in netd.o netd@funcs.o; do
    patch_bytes "/etc/bpf/mainline/$obj" 000013040000040500000000e40c0000100e0000 \
        000013040000040500000000e40c000000000100 2 'maximum API 3600 -> 65536'
done

# --- 4) service-connectivity.jar: ringbuf consumers (5.10+) -------------------------
info '- service-connectivity.jar: disabling the ringbuf consumers'
dbg "dump /javalib/service-connectivity.jar $w/sc.jar" >/dev/null
[[ -s $w/sc.jar ]] || fail 'service-connectivity.jar missing in the payload.'
classes_before=$("$ROOT/scripts/dex_info.sh" "$w/sc.jar" --classes)
apktool d -q -f -o "$w/sc" "$w/sc.jar" >&2
deps=$(find "$w/sc" -path '*/com/android/server/ConnectivityService$Dependencies.smali')
cs=$(find "$w/sc" -path '*/com/android/server/ConnectivityService.smali')
[[ -n $deps && -n $cs && $(wc -l <<< "$deps") == 1 && $(wc -l <<< "$cs") == 1 ]] ||
    fail 'ConnectivityService not found (or repeated) in service-connectivity.jar.'
# 4a) getLocalNetEventListener returns null (ConnectivityService already checks for null).
perl -0pi -e '
    my $n = s{(\.method public getLocalNetEventListener\([^)]*\)L[^;]*/LocalNetEventListener;\n(?:(?!\.end method).)*?)\n\s*new-instance p0, L[^;]*/LocalNetEventListener;\n\s*invoke-direct[^\n]*LocalNetEventListener;-><init>[^\n]*\n\s*return-object p0}{$1\n    # HyOS990 (base: tethering_legacy from the fork): no ringbuf on kernel 4.19\n    const/4 p0, 0x0\n\n    return-object p0}s;
    $n == 1 or die "getLocalNetEventListener: $n edits\n";' "$deps" || fail 'getLocalNetEventListener edit failed.'
# 4b) does not start the loopback consumer (nativeInitLoopbackEventConsumer).
perl -0pi -e '
    my $n = s{if-eqz (v\d+), :(\w+)\n((?:\s*\.line \d+\n)?)\s*invoke-static \{\}, L[^;]*/BpfEventPoller;->nativeInitLoopbackEventConsumer\(\)V\n}{# HyOS990 (base: tethering_legacy from the fork): no ringbuf on kernel 4.19\n    goto :$2\n}g;
    $n == 1 or die "nativeInitLoopbackEventConsumer: $n edits\n";' "$cs" || fail 'Loopback consumer edit failed.'
! grep -rq 'invoke-static.*nativeInitLoopbackEventConsumer' "$w/sc" || fail 'Call to the loopback consumer still present.'
apktool b -q --copy-original -o "$w/sc-new.jar" "$w/sc" >&2
"$SIGN" align "$w/sc-new.jar" 2>/dev/null || fail 'service-connectivity.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$w/sc-new.jar" --classes)
(( classes_after == classes_before )) || fail "service-connectivity.jar: $classes_before classes before, $classes_after after."
replace_file /javalib/service-connectivity.jar "$w/sc-new.jar"
info "  service-connectivity.jar: $classes_after classes, $("$ROOT/scripts/dex_info.sh" "$w/sc-new.jar" | grep -o 'DEX [0-9]*' | sort -u | tr '\n' ' ')"

# --- 5) Payload AVB footer and APEX container ----------------------------------------
info '- Signing the payload (AVB, project key) and the APEX container'
cp -- "$img" "$w/raw.pre"
"$AVB" sign "$img" '' "$w/payload.img" || fail 'Payload AVB signing failed.'
pub=$("$AVB" pubkey)
# Signature trusted by the project key (the warning about image "" comes from the chained
# partition lookup and does not apply) and hash tree consistent with the data: the
# unpack refuses invalid digests, and the extracted data must be the edited data.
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

out="$HYOS_OUTPUT_DIR/system/system/apex/com.android.tethering.apex"
mkdir -p -- "$(dirname -- "$out")"
cp -- "$w/new.apex" "$out"
info "- APEX ready: $(du -h "$out" | cut -f1) (replaces com.android.tethering.capex)"
rm -rf -- "$w/sc" "$w/zip" "$w/payload.img" "$w/raw.img" "$w/cur.bin"
