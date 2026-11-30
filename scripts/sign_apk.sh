#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: packaging and signing of APK/JAR with the key chosen by the project, and
# single source of that key for the services.jar signature patch (module
# "system/Platform signature"). The key is the private release key in HYOS_KEYS_DIR
# (scripts/release_keys.sh) when present, otherwise the public AOSP test key
# security/aosp_platform (security/README.md).
#
# Android packaging requirements handled here:
#   - resources.arsc uncompressed and 4-byte aligned (Android 11+ rejects apps
#     with targetSdk 30+ that do not comply);
#   - native libraries (lib/<abi>/*.so) uncompressed and page aligned, for
#     extractNativeLibs=false; 16 KB alignment (-P 16), valid on 4 and 16 KB kernels;
#   - framework JAR dex files uncompressed and aligned (loaded straight from the file);
#   - APEX: apex_payload.img (mounted by apexd straight from the file), apex_pubkey and
#     resources.arsc uncompressed; 4096-byte zipalign, like the AOSP apexer;
#   - old v1 signatures removed; zipalign always BEFORE apksigner (aligning
#     afterwards invalidates the v2/v3 signatures); .idsig (v4) is not used.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
source "$ROOT/scripts/dependencies.sh"

# Project key: the private release key HYOS_KEYS_DIR/platform.{pk8,x509.pem} when it exists
# (scripts/release_keys.sh), otherwise the public AOSP test key security/aosp_platform.
# HYOS_SIGN_KEY=<name> forces security/<name> instead.
if [[ -z ${HYOS_SIGN_KEY:-} && -f $HYOS_KEYS_DIR/platform.pk8 && -f $HYOS_KEYS_DIR/platform.x509.pem ]]; then
    KEY_NAME=release-platform
    KEY_PK8="$HYOS_KEYS_DIR/platform.pk8"
    KEY_PEM="$HYOS_KEYS_DIR/platform.x509.pem"
else
    KEY_NAME=${HYOS_SIGN_KEY:-aosp_platform}
    KEY_PK8="$ROOT/security/$KEY_NAME.pk8"
    KEY_PEM="$ROOT/security/$KEY_NAME.x509.pem"
fi
PAGE_KB=16
# minSdk used to sign and verify JARs (apksigner requires it; Android 10+ framework).
JAR_MIN_SDK=29

help() {
    cat <<'EOF'
Usage: scripts/sign_apk.sh sign INPUT.apk|INPUT.jar|INPUT.apex [OUTPUT]
       scripts/sign_apk.sh align INPUT.jar [OUTPUT.jar]
       scripts/sign_apk.sh verify FILE.apk|FILE.apex
       scripts/sign_apk.sh check FILE.apk|FILE.jar
       scripts/sign_apk.sh cert-hex
       scripts/sign_apk.sh key-id

sign      APK: normalizes the packaging (resources.arsc and .so uncompressed), aligns
          (zipalign -P 16 4) and signs with the project key. Without OUTPUT, replaces INPUT.
          JAR: dex uncompressed, zipalign 4 and v1 signature (JAR signing).
          APEX: apex_payload.img, apex_pubkey and resources.arsc uncompressed, zipalign
          4096 and v1-v3 container signature (the payload has its own AVB signature).
align     For framework JARs: dex uncompressed and aligned (zipalign 4); without signing.
verify    Checks that the APK/JAR is signed only with the project key (code 0 = yes).
check     Checks only the packaging (compression and alignment), not the signature.
cert-hex  Key certificate in DER, as hexadecimal (android.content.pm.Signature format).
key-id    SHA-256 of the certificate (identifies the key in incremental stamps).

The key is security/<name>.pk8 + security/<name>.x509.pem; default aosp_platform,
changeable with HYOS_SIGN_KEY=<name>.
EOF
}

check_key() {
    [[ -f $KEY_PK8 && -f $KEY_PEM ]] || fail "Key $KEY_NAME missing in security/ (.pk8 and .x509.pem)."
}
# Certificate DER, as UN1CA does in the signature patch customize.sh.
cert_der() { sed '/CERTIFICATE/d' "$KEY_PEM" | tr -d '\r\n' | base64 -d; }

# Entries that must stay uncompressed, by type (apk or jar).
must_store() { # must_store TYPE NAME
    case $1 in
        apk) [[ $2 == resources.arsc || $2 == lib/*/*.so ]] ;;
        jar) [[ $2 =~ ^classes[0-9]*\.dex$ ]] ;;
        apex) [[ $2 == apex_payload.img || $2 == apex_pubkey || $2 == resources.arsc ]] ;;
    esac
}
# Names of the compressed entries (method other than "stor").
compressed_entries() { zipinfo "$1" 2>/dev/null | awk '$6 != "stor" && NF >= 9 { sub(/^([^ ]+ +){8}/, ""); print }'; }

normalize() { # normalize FILE TYPE TEMP_DIR
    local file=$1 kind=$2 tmp=$3 name rc
    local -a redo=()
    while IFS= read -r name; do
        must_store "$kind" "$name" && redo+=("$name")
    done < <(compressed_entries "$file")
    if (( ${#redo[@]} )); then
        rm -rf -- "$tmp/store"; mkdir -p -- "$tmp/store"
        unzip -q -o "$file" "${redo[@]}" -d "$tmp/store"
        zip -q -d "$file" "${redo[@]}"
        (cd -- "$tmp/store" && zip -q -0 -X "$file" "${redo[@]}")
    fi
    # Previous v1 signature (from another signer): apksigner generates the new one. In a JAR
    # MANIFEST.MF stays (apksigner appends the digests); in an APK it is rebuilt entirely.
    local -a old=('META-INF/*.SF' 'META-INF/*.RSA' 'META-INF/*.DSA' 'META-INF/*.EC')
    [[ $kind == jar ]] || old+=('META-INF/MANIFEST.MF')
    rc=0; zip -q -d "$file" "${old[@]}" >/dev/null 2>&1 || rc=$?
    (( rc == 0 || rc == 12 )) || fail "Failed to remove the old signature of $file."
}

check_packaging() { # check_packaging FILE TYPE
    local name bad=0
    while IFS= read -r name; do
        if must_store "$2" "$name"; then printf 'Compressed (should be uncompressed): %s\n' "$name" >&2; bad=1; fi
    done < <(compressed_entries "$1")
    if [[ $2 == apk ]]; then zipalign -c -P "$PAGE_KB" 4 "$1" >/dev/null 2>&1 || { printf 'Wrong alignment.\n' >&2; bad=1; }
    elif [[ $2 == apex ]]; then zipalign -c 4096 "$1" >/dev/null 2>&1 || { printf 'Wrong alignment.\n' >&2; bad=1; }
    else zipalign -c 4 "$1" >/dev/null 2>&1 || { printf 'Wrong alignment.\n' >&2; bad=1; }
    fi
    return "$bad"
}

# v1 check (JAR signing) without the JDK jarsigner: PKCS#7 signature of the .SF,
# project key certificate, MANIFEST.MF digest in the .SF and the digest of each entry.
verify_jar() { # verify_jar FILE.jar
    local jar=$1 d sf blk want name dig got
    d=$(mktemp -d "${TMPDIR:-/tmp}/hyos-jarv.XXXXXX")
    mapfile -t sfs < <(unzip -Z1 "$jar" | grep -E '^META-INF/[^/]+\.SF$')
    mapfile -t blks < <(unzip -Z1 "$jar" | grep -E '^META-INF/[^/]+\.(RSA|DSA|EC)$')
    (( ${#sfs[@]} == 1 && ${#blks[@]} == 1 )) || { rm -rf -- "$d"; return 1; }
    unzip -p "$jar" "${sfs[0]}" > "$d/sf"; unzip -p "$jar" "${blks[0]}" > "$d/blk"; unzip -p "$jar" META-INF/MANIFEST.MF > "$d/mf"
    openssl cms -verify -inform DER -in "$d/blk" -binary -content "$d/sf" -noverify -out /dev/null 2>/dev/null || { rm -rf -- "$d"; return 1; }
    want=$(cert_der | sha256sum | cut -c1-64)
    got=$(openssl pkcs7 -inform DER -in "$d/blk" -print_certs 2>/dev/null | openssl x509 -outform DER 2>/dev/null | sha256sum | cut -c1-64)
    [[ $got == "$want" ]] || { rm -rf -- "$d"; return 1; }
    # Continuation lines (72 columns) start with a space: join them before reading.
    unfold() { tr -d '\r' < "$1" | awk 'NR > 1 && /^ / { sub(/^ /, ""); buf = buf $0; next } { if (NR > 1) print buf; buf = $0 } END { print buf }'; }
    dig=$(unfold "$d/sf" | sed -n 's/^SHA-256-Digest-Manifest: //p')
    [[ -n $dig && $dig == "$(openssl dgst -sha256 -binary "$d/mf" | base64 -w0)" ]] || { rm -rf -- "$d"; return 1; }
    local n=0
    while IFS=$'\t' read -r name dig; do
        [[ $(unzip -p "$jar" "$name" | openssl dgst -sha256 -binary | base64 -w0) == "$dig" ]] || { rm -rf -- "$d"; return 1; }
        n=$((n + 1))
    done < <(unfold "$d/mf" | awk '/^Name: / { n = substr($0, 7) } /^SHA-256-Digest: / && n != "" { print n "\t" substr($0, 17); n = "" }')
    rm -rf -- "$d"
    (( n > 0 ))
}

kind_of() { case $1 in *.apk) printf apk ;; *.apex) printf apex ;;*.jar) printf jar ;; *) fail "Unsupported extension: $1" ;; esac; }

action=${1:-}
case $action in
    -h|--help|'') help; [[ -n $action ]]; exit ;;
    cert-hex) check_key; cert_der | od -An -v -tx1 | tr -d ' \n'; echo; exit 0 ;;
    key-id) check_key; cert_der | sha256sum | cut -c1-64; exit 0 ;;
    sign|align|verify|check) ;;
    *) fail "Unknown action: $action (see --help)" ;;
esac
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps
in=${2:-}
[[ -n $in && -f $in ]] || fail "Provide an existing file."
in=$(readlink -f -- "$in")

case $action in
    check) check_packaging "$in" "$(kind_of "$in")"; exit ;;
    verify)
        check_key
        want=$(cert_der | sha256sum | cut -c1-64)
        if [[ $(kind_of "$in") == jar ]]; then verify_jar "$in"; exit; fi
        certs=$(apksigner verify --print-certs -- "$in" 2>/dev/null) || exit 1
        # Exactly one signer, and it is the project key.
        [[ $(grep -c 'certificate SHA-256 digest:' <<< "$certs") == 1 ]] && grep -q "certificate SHA-256 digest: $want" <<< "$certs"
        exit ;;
esac

out=${3:-$in}
kind=$(kind_of "$in")
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hyos-sign.XXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
cp -- "$in" "$tmp/work.zip"
if [[ $action == align ]]; then
    [[ $kind == jar ]] || fail "align is only for JAR; for APK use sign."
    normalize "$tmp/work.zip" jar "$tmp"
    zipalign -f 4 "$tmp/work.zip" "$tmp/aligned.zip" || fail "zipalign failed on $in."
    check_packaging "$tmp/aligned.zip" jar || fail "Packaging of $in out of spec after alignment."
    mv -f -- "$tmp/aligned.zip" "$out"
    printf 'Aligned: %s\n' "$out" >&2
    exit 0
fi
check_key
normalize "$tmp/work.zip" "$kind" "$tmp"
if [[ $kind == apk ]]; then
    zipalign -f -P "$PAGE_KB" 4 "$tmp/work.zip" "$tmp/aligned.zip" || fail "zipalign failed on $in."
    apksigner sign --key "$KEY_PK8" --cert "$KEY_PEM" --out "$tmp/signed.zip" "$tmp/aligned.zip" ||
        fail "apksigner failed on $in."
elif [[ $kind == apex ]]; then
    zipalign -f 4096 "$tmp/work.zip" "$tmp/aligned.zip" || fail "zipalign failed on $in."
    # Without --alignment-preserved apksigner realigns the entries to 4 bytes.
    apksigner sign --key "$KEY_PK8" --cert "$KEY_PEM" --alignment-preserved true \
        --out "$tmp/signed.zip" "$tmp/aligned.zip" ||
        fail "apksigner failed on $in."
else
    # JAR: only the v1 scheme (JAR signing, META-INF/*.SF and *.RSA); v2/v3 are for APKs.
    zipalign -f 4 "$tmp/work.zip" "$tmp/aligned.zip" || fail "zipalign failed on $in."
    apksigner sign --key "$KEY_PK8" --cert "$KEY_PEM" --min-sdk-version "$JAR_MIN_SDK" \
        --v1-signing-enabled true --v2-signing-enabled false --v3-signing-enabled false \
        --v4-signing-enabled false --out "$tmp/signed.zip" "$tmp/aligned.zip" ||
        fail "apksigner failed on $in."
fi
check_packaging "$tmp/signed.zip" "$kind" || fail "Packaging of $in out of spec after signing."
mv -f -- "$tmp/signed.zip" "$out"
rm -f -- "$out.idsig"
"$0" verify "$out" >/dev/null 2>&1 || fail "Signature of $out does not match key $KEY_NAME."
printf 'Signed with %s: %s\n' "$KEY_NAME" "$out" >&2
