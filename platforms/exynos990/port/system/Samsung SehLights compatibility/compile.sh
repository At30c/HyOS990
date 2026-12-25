#!/usr/bin/env bash
# Adapts the HyperOS LightsService to the SM-G986B legacy SehLights extension.
# Conceptual base: "Backport legacy SehLights HAL code", Salvo Giangreco,
# UN1CA/ShitStockModOrSomething, GPL-3.0-or-later. The edit below was redone for the
# AOSP/HyperOS 17 structure and does not copy the full Samsung methods.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/system/framework/services.jar"
[[ -f $src ]] || fail "port services.jar missing: $src"
work="$HYOS_BUILD_DIR/services"
out_jar="$HYOS_BUILD_DIR/services.jar"

printf -- '- Decompiling services.jar for the SehLights bridge...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
smali_count=$(find "$work" -path "$work/smali*" -name '*.smali' | wc -l)
(( smali_count == classes_before )) || \
    fail "Decompilation lost classes: $classes_before in the dex, $smali_count in smali."

[[ -n $(find "$work" -path '*/com/android/server/pm/HyosPlatformSignature.smali') ]] || \
    fail 'Earlier signature patch missing from services.jar; invalid module order.'
[[ -z $(find "$work" -path '*/com/android/server/lights/HyosSehLights.smali') ]] || \
    fail 'HyosSehLights bridge already exists in the input services.jar.'

light=$(find "$work" -path '*/com/android/server/lights/LightsService$LightImpl.smali')
[[ -n $light && $(wc -l <<< "$light") == 1 ]] || \
    fail 'LightsService$LightImpl.smali not found or repeated.'

HYOS_LIGHT_FILE="$light" perl -0 -e '
    local $/; my $s = <STDIN>;

    my $field = ".field private mBrightnessMode:I\n";
    my $field_new = $field . "\n# SehLights input level, clamped to 0..486.\n.field private mHyosBrightnessLevel:I\n";
    my $n = ($s =~ s/\Q$field\E/$field_new/);
    $n == 1 or die "unexpected mBrightnessMode field ($n)\n";

    my $convert = "    invoke-static {p1}, Lcom/android/internal/display/BrightnessSynchronizer;->brightnessFloatToInt(F)I\n\n    move-result v0\n";
    my $convert_new = $convert
        . "\n    # HyOS990: the driver scales every unit it receives by 100.\n"
        . "    const/16 v1, 0x1e6\n\n"
        . "    int-to-float v1, v1\n\n"
        . "    mul-float v1, p1, v1\n\n"
        . "    invoke-static {v1}, Ljava/lang/Math;->round(F)I\n\n"
        . "    move-result v1\n\n"
        . "    const/16 v2, 0x1e6\n\n"
        . "    invoke-static {v1, v2}, Ljava/lang/Math;->min(II)I\n\n"
        . "    move-result v1\n\n"
        . "    const/4 v2, 0x0\n\n"
        . "    invoke-static {v1, v2}, Ljava/lang/Math;->max(II)I\n\n"
        . "    move-result v1\n\n"
        . "    iput v1, p0, Lcom/android/server/lights/LightsService\x24LightImpl;->mHyosBrightnessLevel:I\n";
    $n = ($s =~ s/\Q$convert\E/$convert_new/);
    $n == 1 or die "unexpected brightnessFloatToInt conversion ($n)\n";

    # v0 keeps the String tag the handler uses. v2/v3 hold the Trace long.
    $n = ($s =~ s/(^\.method [^\n]*setLightUnchecked\(IIIII\)V\n    \.locals )6\n/${1}7\n/m);
    $n == 1 or die "unexpected setLightUnchecked registers ($n)\n";

    my $standard = "    move-result-object v4\n\n    check-cast v4, Landroid/hardware/light/ILights;\n\n    iget-object v5, p0, Lcom/android/server/lights/LightsService\x24LightImpl;->mHwLight:Landroid/hardware/light/HwLight;\n\n    iget v5, v5, Landroid/hardware/light/HwLight;->id:I\n\n    invoke-interface {v4, v5, v1}, Landroid/hardware/light/ILights;->setLightState(ILandroid/hardware/light/HwLightState;)V\n";
    my $bridge = "    move-result-object v4\n\n    check-cast v4, Landroid/hardware/light/ILights;\n\n"
        . "    iget-object v5, p0, Lcom/android/server/lights/LightsService\x24LightImpl;->mHwLight:Landroid/hardware/light/HwLight;\n\n"
        . "    iget-byte v5, v5, Landroid/hardware/light/HwLight;->type:B\n\n"
        . "    if-nez v5, :hyos_standard_light\n\n"
        . "    iget-object v5, p0, Lcom/android/server/lights/LightsService\x24LightImpl;->mHwLight:Landroid/hardware/light/HwLight;\n\n"
        . "    iget v5, v5, Landroid/hardware/light/HwLight;->id:I\n\n"
        . "    iget v6, p0, Lcom/android/server/lights/LightsService\x24LightImpl;->mHyosBrightnessLevel:I\n\n"
        . "    invoke-static {v4, v5, v1, v6}, Lcom/android/server/lights/HyosSehLights;->setLightState(Landroid/hardware/light/ILights;ILandroid/hardware/light/HwLightState;I)V\n\n"
        . "    goto :goto_0\n\n"
        . "    :hyos_standard_light\n"
        . "    iget-object v5, p0, Lcom/android/server/lights/LightsService\x24LightImpl;->mHwLight:Landroid/hardware/light/HwLight;\n\n"
        . "    iget v5, v5, Landroid/hardware/light/HwLight;->id:I\n\n"
        . "    invoke-interface {v4, v5, v1}, Landroid/hardware/light/ILights;->setLightState(ILandroid/hardware/light/HwLightState;)V\n";
    $n = ($s =~ s/\Q$standard\E/$bridge/);
    $n == 1 or die "unexpected ILights.setLightState call ($n)\n";

    print $s;
' < "$light" > "$light.new" || fail 'LightsService edit failed.'
mv -- "$light.new" "$light"

dex_dir=$(find "$work" -maxdepth 1 -type d -name 'smali*' | LC_ALL=C sort -V | tail -n1)
mkdir -p -- "$dex_dir/com/android/server/lights"
cp -- "$HYOS_MODULE_DIR/smali/HyosSehLights.smali" \
    "$dex_dir/com/android/server/lights/HyosSehLights.smali"

power=$(find "$work" -path '*/com/android/server/power/PowerManagerService.smali')
[[ -f $power ]] || fail 'PowerManagerService missing or repeated.'
perl -0 -pe '
    my $n = s{(invoke-virtual \{v1, v3\}, Landroid/hardware/display/AmbientDisplayConfiguration;->alwaysOnEnabled\(I\)Z\s+move-result v1\s+iput-boolean v1, p0, Lcom/android/server/power/PowerManagerService;->mAlwaysOnEnabled:Z)}{$1\n\n    invoke-static {v0, v3, v1}, Lcom/android/server/power/HyosTouchPower;->update(Landroid/content/ContentResolver;IZ)V}g;
    $n == 1 or die "Unexpected AOD integration point ($n)\n";
    # After confirming the global state changed, v10 is the new wakefulness
    # state; the bridge opens or closes the Samsung touch device.
    $n = s{(^\.method private updateGlobalWakefulnessLocked\(JIIILjava/lang/String;Ljava/lang/String;\)V\n.*?^    if-ne v11, v10, (:cond_\w+)\n.*?^    return-void\n(?:\n|    \.line \d+\n)*^    \2\n)}{$1    invoke-static {v10}, Lcom/android/server/power/HyosTouchPower;->wakefulness(I)V\n\n}gms;
    $n == 1 or die "Unexpected wakefulness integration point ($n)\n";
' "$power" > "$power.new" || fail 'Touch settings edit failed.'
mv -- "$power.new" "$power"
mkdir -p "$dex_dir/com/android/server/power"
cp -- "$HYOS_MODULE_DIR/smali/HyosTouchPower.smali" "$dex_dir/com/android/server/power/"
# The ultrasonic fingerprint touch bridge (HyosFodTouch) was removed on 02/12/2026: the HyOS990
# fingerprint HAL (vendor/LineageOS fingerprint/, modules/exynos990/fingerprint) sends the sec_ts
# reader mode itself and reports the finger to HyperOS; the Samsung sensor detects the finger on its own.

fingerprint=$(find "$work" -path '*/com/android/server/biometrics/sensors/fingerprint/FingerprintService.smali')
[[ -f $fingerprint ]] || fail 'FingerprintService missing or repeated.'
perl -0777 -pe '
    my $n = s{(^\.method public static getDeclaredInstances\(\)\[Ljava/lang/String;\r?\n)(.*?)(^\.end method)}{
        my ($opening, $body, $closing) = ($1, $2, $3);
        $body =~ /"virtual"/ && $body =~ /ArrayUtils;->appendElement/
            or die "Automatic inclusion of the virtual HAL not found\n";
        $body =~ /(    sget-object .*IFingerprint;->DESCRIPTOR:Ljava\/lang\/String;\s+invoke-static .*ServiceManager;->getDeclaredInstances\(Ljava\/lang\/String;\)\[Ljava\/lang\/String;\s+move-result-object v0)/
            or die "Fingerprint VINTF query in an unexpected format\n";
        $opening . "    .locals 1\n\n$1\n\n    return-object v0\n" . $closing;
    }gmse;
    $n == 1 or die "Expected one fingerprint getDeclaredInstances ($n)\n";
' "$fingerprint" > "$fingerprint.new" || fail 'Fingerprint discovery edit failed.'
mv -- "$fingerprint.new" "$fingerprint"

# Biometric configs (25/12/2026, Samsung face HAL test): config_biometric_sensors holds only HIDL sensors. With any
# entry (the HIDL face of the Samsung face unlock), AuthService passed the whole list to fingerprint, whose
# FingerprintSensorConfigurations always adds a "defaultHIDL" instance (empty here); the AIDL fingerprint then ran a
# HIDL user client that waited for IBiometricsFingerprint@2.1 forever (queue stuck, 2 GB of hwservicemanager log in
# 4 minutes). getFingerprintConfiguration now keeps only the fingerprint entries (modality 2).
injector=$(find "$work" -path '*/com/android/server/biometrics/AuthService$Injector.smali')
[[ -f $injector ]] || fail 'AuthService$Injector missing or repeated.'
NEW="$HYOS_MODULE_DIR/smali/AuthService-Injector-getFingerprintConfiguration.smali" perl -0777 -pe '
    BEGIN { local $/; open my $h, "<", $ENV{NEW} or die "smali missing\n"; $new = <$h>; chomp $new }
    my $n = s{^\.method public getFingerprintConfiguration\(Landroid/content/Context;\)\[Ljava/lang/String;\r?\n.*?^\.end method}{$new}gms;
    $n == 1 or die "Expected one getFingerprintConfiguration ($n)\n";
' "$injector" > "$injector.new" || fail 'Fingerprint config filter edit failed.'
mv -- "$injector.new" "$injector"
# The HIDL face adapter converted every AIDL enrollment feature to a HIDL one and threw on DEBUG (2, added by the
# debug consent), so every enrollment failed before the HAL was called; features without a HIDL equivalent are
# now skipped (only REQUIRE_ATTENTION 0 and REQUIRE_DIVERSE_POSES 1 exist in face@1.0).
face_hidl=$(find "$work" -path '*/com/android/server/biometrics/sensors/face/hidl/HidlToAidlSessionAdapter.smali')
[[ -f $face_hidl ]] || fail 'face HidlToAidlSessionAdapter missing or repeated.'
perl -0777 -pe '
  my $n = s{(^\.method public enroll\(Landroid/hardware/keymaster/HardwareAuthToken;B\[BLandroid/hardware/common/NativeHandle;\).*?^\.end method)}{
    my $m = $1;
    my $a = ($m =~ s{(\n(\s*)aget-byte v5, p3, v3\n)}{$1$2const/4 v6, 0x1\n\n$2if-gt v5, v6, :hyos_skip_feature\n\n$2if-ltz v5, :hyos_skip_feature\n});
    my $b = ($m =~ s{(\n\s*invoke-virtual \{v2, v6\}, Ljava/util/ArrayList;->add\(Ljava/lang/Object;\)Z\n)((?:\s*\.(?:end local|restart local|local|line)[^\n]*\n)*)(\s*add-int/lit8 v3, v3, 0x1\n)}{$1$2\n    :hyos_skip_feature\n$3});
    ($a == 1 && $b == 1) or die "face enroll loop not in the expected shape ($a/$b)\n";
    $m }gmse;
  $n == 1 or die "Expected one face HIDL enroll ($n)\n";
' "$face_hidl" > "$face_hidl.new" || fail 'Face HIDL feature filter edit failed.'
mv -- "$face_hidl.new" "$face_hidl"
# When a cached challenge is still in use, the adapter skips the HAL revoke and reported onError, which
# FaceRevokeChallengeClient does not consume: the client never finished and every later face operation (enroll,
# remove, unlock) waited in the queue until a framework restart (deleting the face after enrolling it, 25/12/2026).
# The skipped revoke now finishes the client as revoked; the challenge stays valid for its other user.
perl -0777 -pe '
  my $n = s{(^\.method public revokeChallenge\(J\)V.*?^\.end method)}{
    my $m = $1;
    my $a = ($m =~ s{\n(\s*)invoke-virtual/range \{v3 \.\. v8\}, (Lcom/android/server/biometrics/sensors/face/hidl/HidlToAidlCallbackConverter;)->onError\(JIII\)V\n}{\n$1invoke-virtual {v3, v4, v5}, $2->onChallengeRevoked(J)V\n});
    $a == 1 or die "face revokeChallenge skip branch not in the expected shape\n";
    $m }gmse;
  $n == 1 or die "Expected one face HIDL revokeChallenge ($n)\n";
' "$face_hidl" > "$face_hidl.new" || fail 'Face HIDL revoke edit failed.'
mv -- "$face_hidl.new" "$face_hidl"
# The Samsung face HAL sends no auth token when the operation id is 0 (the keyguard unlock): the HIDL callback
# converter threw in toHardwareAuthToken on the empty array and every face unlock was lost after the match. An
# empty token becomes a zero token of the HAT size (69 bytes); the face sensor is weak (1:8:255), so
# AuthenticationClient never adds it to keystore.
face_cb=$(find "$work" -path '*/com/android/server/biometrics/sensors/face/hidl/HidlToAidlCallbackConverter.smali')
[[ -f $face_cb ]] || fail 'face HidlToAidlCallbackConverter missing or repeated.'
perl -0777 -pe '
  my $n = s{(^\.method public onAuthenticated\(JIILjava/util/ArrayList;\)V.*?^\.end method)}{
    my $m = $1;
    my $a = ($m =~ s{(\n(\s*)invoke-virtual \{p5\}, Ljava/util/ArrayList;->size\(\)I\n\n\s*move-result v1\n)(\n\s*new-array v1, v1, \[B\n)}{$1\n$2if-nez v1, :hyos_token_size\n\n$2const/16 v1, 0x45\n\n$2:hyos_token_size$3});
    $a == 1 or die "face onAuthenticated not in the expected shape\n";
    $m }gmse;
  $n == 1 or die "Expected one face HIDL onAuthenticated ($n)\n";
' "$face_cb" > "$face_cb.new" || fail 'Face HIDL empty token edit failed.'
mv -- "$face_cb.new" "$face_cb"
# Face enrollment preview (java/src/.../HyosSehFace.java, regenerated into smali/ by java/build.sh): the Samsung HAL
# makes preview frames only for a callback registered with ISehBiometricsFace.sehSetCallback, which HyosSehFace
# does in place of setCallback (falling back to it), and draws the frames on the preview Surface HyperOS passes to
# FaceEnrollClient (taken in obtainSurfaceHandlesIfNeeded, dropped in releaseSurfaceHandlesIfNeeded). Its callback
# also sends the HyperOS enrollment screen the Xiaomi "face in the frame" code 19 (vendor acquired code) before the
# first enrollment result, without which the screen never leaves its detect step nor shows the success screen.
mkdir -p -- "$dex_dir/com/android/server/biometrics/sensors/face/hidl"
[[ -z $(find "$work" -path '*/face/hidl/HyosSehFace*.smali') ]] || fail 'HyosSehFace already exists in the input services.jar.'
cp -- "$HYOS_MODULE_DIR"/smali/HyosSehFace*.smali "$dex_dir/com/android/server/biometrics/sensors/face/hidl/"
perl -0777 -pe '
  my $n = s{invoke-interface \{(v\d+), (v\d+)\}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFace;->setCallback\(Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;\)Landroid/hardware/biometrics/face/V1_0/OptionalUint64;}{invoke-static {$1, $2}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->setCallback(Landroid/hardware/biometrics/face/V1_0/IBiometricsFace;Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;)Landroid/hardware/biometrics/face/V1_0/OptionalUint64;}g;
  $n == 1 or die "Expected one face HIDL setCallback ($n)\n";
' "$face_hidl" > "$face_hidl.new" || fail 'Face HIDL Samsung callback edit failed.'
mv -- "$face_hidl.new" "$face_hidl"
face_enroll=$(find "$work" -path '*/com/android/server/biometrics/sensors/face/aidl/FaceEnrollClient.smali')
[[ -f $face_enroll ]] || fail 'face FaceEnrollClient missing or repeated.'
perl -0777 -pe '
  my $a = s{(^\.method private obtainSurfaceHandlesIfNeeded\(\)V\n    \.locals \d+\n)}{$1\n    iget-object v0, p0, Lcom/android/server/biometrics/sensors/face/aidl/FaceEnrollClient;->mPreviewSurface:Landroid/view/Surface;\n\n    invoke-static {v0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->setPreviewSurface(Landroid/view/Surface;)V\n}m;
  my $b = s{(^\.method private releaseSurfaceHandlesIfNeeded\(\)V\n    \.locals \d+\n)}{$1\n    const/4 v0, 0x0\n\n    invoke-static {v0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->setPreviewSurface(Landroid/view/Surface;)V\n}m;
  ($a == 1 && $b == 1) or die "FaceEnrollClient surface methods not in the expected shape ($a/$b)\n";
' "$face_enroll" > "$face_enroll.new" || fail 'Face preview surface edit failed.'
mv -- "$face_enroll.new" "$face_enroll"

grep -q 'const/16 v1, 0x1e6' "$light" || fail 'Input scale 486 missing.'
grep -q 'const/16 v2, 0x1e6' "$light" || fail 'Upper limit 486 missing.'
grep -q 'invoke-static {v1, v2}.*Math;->max' "$light" || fail 'Lower brightness limit missing.'
grep -q 'invoke-static {v4, v5, v1, v6}.*HyosSehLights' "$light" || \
    fail 'SehLights extension route missing.'

printf -- '- Rebuilding services.jar with SehLights...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'services.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
# HyosSehLights and HyosTouchPower (HyosFodTouch and its Action left on 02/12/2026), and HyosSehFace with its
# Callback and preview Runnable (25/12/2026).
added=$(( 2 + $(find "$HYOS_MODULE_DIR/smali" -name 'HyosSehFace*.smali' | wc -l) ))
(( classes_after == classes_before + added )) || \
    fail "Rebuild: expected $((classes_before + added)) classes, got $classes_after."
unzip -Z1 "$out_jar" | grep -x 'META-INF/MANIFEST.MF' >/dev/null || \
    fail 'rebuilt services.jar without META-INF/MANIFEST.MF.'

mkdir -p -- "$HYOS_OUTPUT_DIR/system/system/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system/system/framework/services.jar"
printf -- '- SehLights: display routed to the Samsung extension in 0..486; other lights preserved.\n' >&2
