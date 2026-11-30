#!/usr/bin/env bash
# HyOS990: services.jar signature patch (apps stage).
#
# EXPLICIT BASE: "Allow custom platform signature" patch from UN1CA
# (https://github.com/salvogiangri/UN1CA, unica/patches/signature: customize.sh and
# services.jar/0001-Allow-custom-platform-signature.patch; authors salvogiangri and
# ata-kaner; GPL-3.0-or-later), in the version of the At30c/ShitStockModOrSomething fork.
# From the original come the idea and the logic: certificate of the chosen key embedded in
# hexadecimal (customize.sh), Signature list created by createSignatures,
# comparison with compareSignatureArrays, package signed with the key receiving the
# platform SigningDetails and marked with setSignedWithPlatformKey(true).
#
# Adaptations to HyperOS 17 (2026):
#   - the original edits InstallPackageHelper (public fields on Samsung); in HyperOS the
#     mPm/mPlatformPackage fields are private, so the logic lives in its own class
#     (smali/HyosPlatformSignature.smali) and only ScanPackageUtils.applyPolicy is edited,
#     without changing method signatures or calls;
#   - the SigningDetails swap happens in applyPolicy (which receives the platform
#     package); the scanPackageNew call runs after collectCertificatesLI, in the
#     boot scan and also when installing updates;
#   - security restriction: only applies to system apps (isSystemApp: system
#     partitions and their updates). The AOSP key is public; without this restriction,
#     any app signed with it would gain platform privileges.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

# Always starts from the extraction original (not from the work_dir, which may already have the patch).
src="$HYOS_EXTRACT_HYPEROS/fs/system/system/framework/services.jar"
[[ -f $src ]] || fail "original services.jar missing: $src"
work="$HYOS_BUILD_DIR/services"
out_jar="$HYOS_BUILD_DIR/services.jar"

printf -- '- Decompiling services.jar...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
smali_count=$(find "$work" -path "$work/smali*" -name '*.smali' | wc -l)
(( smali_count == classes_before )) || fail "Decompilation lost classes: $classes_before in the dex, $smali_count in smali."

cert=$("$HYOS_SIGN_APK" cert-hex)
[[ $cert =~ ^[0-9a-f]+$ ]] || fail 'Invalid project key certificate (scripts/sign_apk.sh cert-hex).'

# 1) Helper class, in the last dex (the lowest risk of exceeding the 65536 method limit).
[[ -z $(find "$work" -path '*/com/android/server/pm/HyosPlatformSignature.smali') ]] || fail 'HyosPlatformSignature already exists in services.jar.'
dex_dir=$(find "$work" -maxdepth 1 -type d -name 'smali*' | sort -V | tail -n1)
mkdir -p -- "$dex_dir/com/android/server/pm"
sed "s/@CERTIFICATE@/$cert/" "$HYOS_MODULE_DIR/smali/HyosPlatformSignature.smali" \
    > "$dex_dir/com/android/server/pm/HyosPlatformSignature.smali"

# 2) ScanPackageUtils.applyPolicy: in the branch where the package does NOT have the
# platform signature (target of the "if-nez vR" after compareSignatures), tests the project
# key before unmarking: if the app is a system app (isSystemApp) and is signed with
# it, it receives the platform SigningDetails and continues as platform-signed.
scan=$(find "$work" -path '*/com/android/server/pm/ScanPackageUtils.smali')
[[ -n $scan && $(wc -l <<< "$scan") == 1 ]] || fail 'ScanPackageUtils.smali not found (or repeated).'
HYOS_PATCH_LOG="$HYOS_BUILD_DIR/patch.log" perl -0 -e '
    local $/; my $s = <STDIN>;
    my $sig = q{.method public static applyPolicy(Lcom/android/internal/pm/parsing/pkg/ParsedPackage;ILcom/android/server/pm/pkg/AndroidPackage;Z)V};
    my $start = index($s, $sig); $start >= 0 or die "applyPolicy not found\n";
    my $end = index($s, ".end method", $start); my $m = substr($s, $start, $end - $start);
    # isSystemApp: register annotated as .local "isSystemApp":Z.
    my @sys = ($m =~ /\.local (v\d+), "isSystemApp":Z/g);
    @sys == 1 or die "isSystemApp not identified (" . scalar(@sys) . " occurrences)\n";
    my $rs = $sys[0];
    my @hits = ($m =~ /invoke-static \{[^}]*\}, Lcom\/android\/server\/pm\/PackageManagerServiceUtils;->compareSignatures\(Landroid\/content\/pm\/SigningDetails;Landroid\/content\/pm\/SigningDetails;\)I\s+move-result (v\d+)\s+if-nez \1, :(\w+)\s+goto :(\w+)/g);
    @hits == 3 or die "Comparison with the platform not found or repeated\n";
    my ($r, $fail, $ok) = @hits;
    $r =~ /^v(\d+)$/ && $1 < 16 or die "Temporary register outside v0-v15: $r\n";
    $rs =~ /^v(\d+)$/ && $1 < 16 or die "isSystemApp register outside v0-v15: $rs\n";
    my $n = () = $m =~ /^\s+:\Q$fail\E\n/mg; $n == 1 or die "Label :$fail appears $n times\n";
    my $code = "    :$fail\n    # HyOS990 (base: UN1CA signature patch): project key on system apps\n"
        . "    if-eqz $rs, :hyos_no_project_key\n\n"
        . "    invoke-static {p0, p2}, Lcom/android/server/pm/HyosPlatformSignature;->setCustomSignatures(Lcom/android/internal/pm/parsing/pkg/ParsedPackage;Lcom/android/server/pm/pkg/AndroidPackage;)Z\n\n"
        . "    move-result $r\n\n    if-nez $r, :$ok\n\n    :hyos_no_project_key\n";
    $m =~ s/^\s+:\Q$fail\E\n/$code/m;
    substr($s, $start, $end - $start) = $m;
    print $s;
    open(my $log, ">", $ENV{HYOS_PATCH_LOG}); print $log "applyPolicy: isSystemApp=$rs temporary=$r failure=:$fail ok=:$ok\n";
' < "$scan" > "$scan.new" || fail 'applyPolicy edit failed.'
mv -- "$scan.new" "$scan"
cat -- "$HYOS_BUILD_DIR/patch.log" >&2

# 3) InstallPackageHelper.preparePackageLI (HyOS990): when replacing a package, the
# "non-persistent" branch first goes through HyosPlatformSignature.updateBlocked. A system app
# signed with the project key (modified by the port, like the Updater) only accepts
# an update with the same key; otherwise it fails with INSTALL_FAILED_UPDATE_INCOMPATIBLE (-7).
# The block sits inside the try range of the original persistent-app PrepareFailure, right
# after its throw, to inherit the same catchall (which releases the PackageManager lock).
helper=$(find "$work" -path '*/com/android/server/pm/InstallPackageHelper.smali')
[[ -n $helper && $(wc -l <<< "$helper") == 1 ]] || fail 'InstallPackageHelper.smali not found (or repeated).'
HYOS_PATCH_LOG="$HYOS_BUILD_DIR/patch-install.log" perl -0 -e '
    local $/; my $s = <STDIN>;
    my $msg = " is a persistent app. Persistent apps are not updateable.";
    my $at = index($s, $msg); $at >= 0 or die "persistent apps rule not found\n";
    index($s, $msg, $at + 1) < 0 or die "persistent apps rule repeated\n";
    my $start = rindex($s, "\n.method ", $at); my $end = index($s, "\n.end method", $at);
    my $m = substr($s, $start, $end - $start);
    my @cond = ($m =~ /invoke-virtual(?:\/range)? \{[^}]*\}, Lcom\/android\/server\/pm\/PackageSetting;->isPersistent\(\)Z\s+move-result (v\d+)\s+(?::try_end_\w+\s+\.catchall[^\n]*\s+)?if-eqz \1, :(\w+)/g);
    @cond == 2 or die "isPersistent test not found or repeated\n";
    my ($r, $next) = @cond;
    $m =~ s/(PackageSetting;->isPersistent\(\)Z\s+move-result $r\s+(?::try_end_\w+\s+\.catchall[^\n]*\s+)?)if-eqz $r, :$next/$1if-eqz $r, :hyos_check_update/ or die "branch swap failed\n";
    my $p = index($m, $msg);
    my ($pkg) = (substr($m, $p) =~ /\.end local (v\d+)\s+# "pkgName":Ljava\/lang\/String;/);
    my ($parsed) = (substr($m, $p) =~ /\.end local (v\d+)\s+# "parsedPackage":Lcom\/android\/internal\/pm\/parsing\/pkg\/ParsedPackage;/);
    defined $pkg && defined $parsed or die "pkgName/parsedPackage registers not identified\n";
    for ($r, $pkg, $parsed) { /^v(\d+)$/ && $1 < 16 or die "register outside v0-v15: $_\n"; }
    my $t = index($m, "    throw v0\n", $p); $t >= 0 or die "rule throw not found\n";
    my $after = $t + length("    throw v0\n");
    substr($m, $after) =~ /^\s*:try_end_\w+\n/ or die "rule throw does not end the try range\n";
    my $code = "\n    # HyOS990: system app modified by the port only accepts updates with the project key\n"
        . "    :hyos_check_update\n"
        . "    invoke-static {$pkg, $parsed}, Lcom/android/server/pm/HyosPlatformSignature;->updateBlocked(Ljava/lang/String;Lcom/android/internal/pm/parsing/pkg/ParsedPackage;)Z\n\n"
        . "    move-result $r\n\n    if-eqz $r, :$next\n\n"
        . "    new-instance v0, Lcom/android/server/pm/PrepareFailure;\n\n"
        . "    const-string v7, \"Update blocked by HyOS990: system app modified by the port only accepts the project key\"\n\n"
        . "    const/4 v9, -0x7\n\n"
        . "    invoke-direct {v0, v9, v7}, Lcom/android/server/pm/PrepareFailure;-><init>(ILjava/lang/String;)V\n\n"
        . "    throw v0\n";
    substr($m, $after, 0) = $code;
    substr($s, $start, $end - $start) = $m;
    print $s;
    open(my $log, ">", $ENV{HYOS_PATCH_LOG}); print $log "preparePackageLI: isPersistent=$r next=:$next pkgName=$pkg parsedPackage=$parsed\n";
' < "$helper" > "$helper.new" || fail 'preparePackageLI edit failed.'
mv -- "$helper.new" "$helper"
cat -- "$HYOS_BUILD_DIR/patch-install.log" >&2

printf -- '- Rebuilding services.jar...\n' >&2
# --copy-original: keeps the META-INF/MANIFEST.MF of the original jar.
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'services.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before + 1 )) || fail "Rebuild: expected $((classes_before + 1)) classes, got $classes_after."
unzip -Z1 "$out_jar" | grep -x 'META-INF/MANIFEST.MF' >/dev/null || fail 'rebuilt services.jar without META-INF/MANIFEST.MF.'
printf -- '- services.jar: %s classes (+1: HyosPlatformSignature); %s\n' "$classes_after" \
    "$("$ROOT/scripts/dex_info.sh" "$out_jar" | grep -o 'DEX [0-9]*' | sort -u | tr '\n' ' ')" >&2

mkdir -p -- "$HYOS_OUTPUT_DIR/system/system/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system/system/framework/services.jar"
