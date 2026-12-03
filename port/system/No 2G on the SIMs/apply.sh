#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: fills the ITelephony transaction codes of hyos_no2g.sh (port/system/No 2G on the SIMs).
# The script calls ITelephony.getAllowedNetworkTypesForReason(int subId, int reason) and
# setAllowedNetworkTypesForReason(int subId, int reason, long types, String callingPackage) through
# "service call phone", whose codes change between framework builds: they are read here from the
# ITelephony$Stub of this framework.jar, with the method signatures checked.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sh=$HYOS_PARTITION_DIR/system/bin/hyos_no2g.sh fw=$HYOS_PARTITION_DIR/system/framework/framework.jar
[[ -f $sh && -f $fw ]] || fail 'hyos_no2g.sh or framework.jar missing.'
command -v apktool >/dev/null || fail 'apktool not found (apk group of scripts/dependencies.sh).'
w=$HYOS_BUILD_DIR/itelephony; rm -rf -- "$w"; mkdir -p -- "$w/dex"
unzip -q -o -- "$fw" 'classes*.dex' -d "$w/dex"
dex=$(grep -la 'TRANSACTION_setAllowedNetworkTypesForReason' "$w"/dex/*.dex | head -1)
[[ -n $dex ]] || fail 'ITelephony stub not found in framework.jar.'
mkdir -p -- "$w/j"; cp -- "$dex" "$w/j/classes.dex"; (cd -- "$w/j" && zip -q ../stub.jar classes.dex)
apktool d -q -f -r -o "$w/smali" "$w/stub.jar" >&2
stub=$(find "$w/smali" -path '*/com/android/internal/telephony/ITelephony$Stub.smali' | head -1)
proxy=${stub%.smali}'$Proxy.smali'
[[ -f $stub && -f $proxy ]] || fail 'ITelephony$Stub or its Proxy missing.'
code() { sed -nE "s/^\.field static final .*TRANSACTION_$1:I = (0x[0-9a-f]+)$/\1/p" "$stub"; }
get=$(code getAllowedNetworkTypesForReason) set=$(code setAllowedNetworkTypesForReason)
[[ $get =~ ^0x[0-9a-f]+$ && $set =~ ^0x[0-9a-f]+$ ]] || fail 'transaction codes not found.'
grep -qE '^\.method public .*getAllowedNetworkTypesForReason\(II\)J$' "$proxy" &&
    grep -qE '^\.method public .*setAllowedNetworkTypesForReason\(IIJLjava/lang/String;\)Z$' "$proxy" ||
    fail 'unexpected ITelephony signatures for the allowed network type methods.'
sed -i "s/@GET@/$((get))/; s/@SET@/$((set))/" "$sh"
grep -q '@GET@\|@SET@' "$sh" && fail 'placeholder left in hyos_no2g.sh.'
printf -- '- ITelephony codes: get %d, set %d\n' "$((get))" "$((set))" >&2
