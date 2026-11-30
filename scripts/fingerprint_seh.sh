#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: diagnostic tool for the Samsung ultrasonic fingerprint on HyperOS.
# Builds a jar with configs/fingerprint/SehTest.smali and runs it on the device as
# root via app_process. The program sends sehRequest(cmd, param, empty vec) to the HAL
# vendor.samsung.hardware.biometrics.fingerprint@3.0::ISehBiometricsFingerprint
# over HwBinder (transaction 11). Useful codes (LineageOS VendorConstants.h):
# 6 = GET_SENSOR_STATUS (100040 = OK), 22 = SEM_REQUEST_TOUCH_EVENT (2 finger
# down, 1 finger up). Diagnostics only: does not change images or the port.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
source "$ROOT/scripts/dependencies.sh"

help() {
    cat <<'TXT'
Usage: scripts/fingerprint_seh.sh build
     scripts/fingerprint_seh.sh request CMD PARAM
     scripts/fingerprint_seh.sh touch-loop [REPETITIONS]
     scripts/fingerprint_seh.sh bridge [CX CY RADIUS [DELAY_MS]]
     scripts/fingerprint_seh.sh bridge-stop
     scripts/fingerprint_seh.sh smali
     scripts/fingerprint_seh.sh check-deps

build       Builds out/tools/fingerprint-test/sehtest.jar.
request     Sends sehRequest(CMD, PARAM) once and prints the result.
touch-loop  Waits for enrollment/unlock to wait for the finger (QFPControl_DeviceWaitInt)
            and sends 22,2 and 22,1 alternately (default: 6 repetitions); the result
            goes to /data/local/tmp/sehloop.log on the device.
bridge      Builds configs/fingerprint/java (javac + d8) and starts on the device the bridge
            that reads the touchscreen and sends 22,2/22,1 when the finger enters/leaves the
            sensor area (default: center 720,2481, radius 140 px). The 22,2 is sent after
            DELAY_MS (default 80) so it does not abort the HAL wait together with the sensor
            interrupt. Log in /data/local/tmp/fodtouch.log.
bridge-stop Stops the bridge and shows the log.
smali       Generates, from port/system/Samsung SehLights compatibility/java,
            the HyosFodTouch smali used by the module (javac + d8 + apktool).
TXT
}

action=${1:-}; shift || true
case $action in -h|--help|'') help; exit 0 ;; esac
hyos_check_dependencies fingerprint-test "$action"
[[ $action != check-deps ]] || exit 0

out_dir="$HYOS_OUT_DIR/tools/fingerprint-test"
jar="$out_dir/sehtest.jar"
build_jar() {
    local work
    mkdir -p -- "$out_dir"
    work=$(mktemp -d "$out_dir/work.XXXXXX")
    mkdir -p -- "$work/smali/hyos"
    cp -- "$ROOT/configs/fingerprint/SehTest.smali" "$work/smali/hyos/"
    printf 'version: 3.0.3\napkFileName: sehtest.jar\nsdkInfo:\n  minSdkVersion: 29\ndoNotCompress:\n- dex\n' > "$work/apktool.yml"
    apktool b -q -o "$jar" "$work" >&2 || fail 'apktool failed to build the jar.'
    rm -rf -- "$work"
    printf '%s\n' "$jar"
}
build_bridge() {
    local work
    work=$(mktemp -d "$out_dir/bridge.XXXXXX")
    mkdir -p -- "$work/stubs" "$work/classes" "$work/dex"
    javac -nowarn --release 8 -d "$work/stubs" $(find "$ROOT/configs/fingerprint/stubs" -name '*.java') >&2
    javac -nowarn --release 8 -cp "$work/stubs" -d "$work/classes" "$ROOT/configs/fingerprint/java/hyos/FodTouch.java" >&2
    android-d8 --min-api 29 --output "$work/dex" $(find "$work/classes" -name '*.class') >&2
    (cd -- "$work/dex" && zip -q -X "$out_dir/fodtouch.jar.new" classes.dex) && mv -f -- "$out_dir/fodtouch.jar.new" "$out_dir/fodtouch.jar"
    rm -rf -- "$work"
}
generate_smali() {
    local work module="$ROOT/port/system/Samsung SehLights compatibility"
    mkdir -p -- "$out_dir"
    work=$(mktemp -d "$out_dir/smali.XXXXXX")
    mkdir -p -- "$work/stubs" "$work/classes" "$work/dex"
    javac -nowarn --release 8 -d "$work/stubs" $(find "$ROOT/configs/fingerprint/stubs" -name '*.java') >&2
    javac -nowarn --release 8 -cp "$work/stubs" -d "$work/classes" "$module/java/HyosFodTouch.java" >&2
    android-d8 --min-api 29 --output "$work/dex" $(find "$work/classes" -name '*.class') >&2
    (cd -- "$work/dex" && zip -q -X ../fod.jar classes.dex)
    apktool d -q -f -o "$work/dec" "$work/fod.jar" >&2 || fail 'apktool failed to decompile.'
    rm -f -- "$module"/smali/HyosFodTouch*.smali
    cp -- "$work"/dec/smali/com/android/server/power/HyosFodTouch*.smali "$module/smali/"
    rm -rf -- "$work"
    ls -- "$module"/smali/HyosFodTouch*.smali
}
push_jar() { [[ -f $jar ]] || build_jar >/dev/null; adb push "$jar" /data/local/tmp/sehtest.jar >/dev/null; }

case $action in
    build) build_jar ;;
    smali) generate_smali ;;
    request)
        [[ $# -eq 2 ]] || fail 'Provide CMD and PARAM.'
        push_jar
        adb shell "su -c 'CLASSPATH=/data/local/tmp/sehtest.jar app_process / hyos.SehTest $1 $2'"
        ;;
    bridge)
        mkdir -p -- "$out_dir"; build_bridge
        adb push "$out_dir/fodtouch.jar" /data/local/tmp/fodtouch.jar >/dev/null
        adb shell "su -c 'for p in \$(pidof app_process); do grep -q FodTouch /proc/\$p/cmdline && kill \$p; done; setsid nohup env CLASSPATH=/data/local/tmp/fodtouch.jar app_process / hyos.FodTouch $* > /data/local/tmp/fodtouch.log 2>&1 < /dev/null &'"
        sleep 2; adb shell "su -c 'cat /data/local/tmp/fodtouch.log'"
        ;;
    bridge-stop)
        adb shell "su -c 'for p in \$(pidof app_process); do grep -q FodTouch /proc/\$p/cmdline && kill \$p; done; cat /data/local/tmp/fodtouch.log'"
        ;;
    touch-loop)
        n=${1:-6}
        [[ $n =~ ^[0-9]+$ ]] || fail 'Invalid repetitions.'
        push_jar
        adb shell "su -c 'logcat -c; i=0; while [ \$i -lt 300 ]; do logcat -d | grep -q \"QFPControl_DeviceWaitInt Entry\" && break; sleep 1; i=\$((i+1)); done; k=0; while [ \$k -lt $n ]; do CLASSPATH=/data/local/tmp/sehtest.jar app_process / hyos.SehTest 22 2; sleep 1.5; CLASSPATH=/data/local/tmp/sehtest.jar app_process / hyos.SehTest 22 1; sleep 1.5; k=\$((k+1)); done; logcat -d | grep -E \"onAcquired|onEnrollResult|onError|req\\(22\\)|DeviceWaitInt\" > /data/local/tmp/sehloop.log; dmesg | grep -E \"Finger Down|Finger Leave|WUHB|do_enroll\" | tail -20 >> /data/local/tmp/sehloop.log; cat /data/local/tmp/sehloop.log'"
        ;;
    *) fail "Unknown action: $action" ;;
esac
