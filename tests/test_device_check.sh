#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of scripts/device_check.sh with a simulated adb (no phone): a healthy device passes, a
# missing HAL and a missing 120 Hz mode fail, and the second run is diffed against the first.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d "$ROOT/out/.test-device-check.XXXXXX"); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
export HYOS_OUT_DIR="$work/out" HYOS_TOOLS_DIR="$ROOT/out/tools" HYOS_LOG_DISABLE=1
mkdir -p "$work/bin"

cat > "$work/bin/adb" <<'ADB'
#!/usr/bin/env bash
# Simulated adb: answers the commands device_check.sh sends on stdin.
[[ $1 == -s ]] && shift 2
case "$1 ${2:-}" in
    'get-state '*) echo device; exit 0 ;;
    'shell su -c id') echo 'uid=0(root) gid=0(root)'; exit 0 ;;
esac
cmd=$(cat)
case $cmd in
    getprop) printf '[sys.boot_completed]: [1]\n[ro.hyos.version]: [test]\n[gsm.sim.state]: [LOADED]\n' ;;
    'getprop | grep'*) printf '[init.svc.vold]: [running]\n' ;;
    getenforce) echo Enforcing ;;
    'logcat -b events'*) echo '11-28 07:00:00.000  1  1 I boot_progress_enable_screen: 41234' ;;
    'logcat -d'*) echo 'avc:  denied  { read } for name="x" scontext=u:r:hal_x:s0 tcontext=u:object_r:sysfs:s0 tclass=file permissive=0' ;;
    'service list') printf '1\t%s: []\n' vendor.xiaomi.hardware.micharge.IMiCharge/default \
        vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature/default android.hardware.light.ILights/default \
        android.hardware.gatekeeper.IGatekeeper/default android.system.keystore2.IKeystoreService/default \
        android.hardware.graphics.composer3.IComposer/default android.hardware.power.IPower/default \
        android.hardware.vibrator.IVibrator/default $( [[ -f $FAKE_NO_HEALTH ]] || echo android.hardware.health.IHealth/default ) ;;
    'lshal'*) printf 'android.hardware.%s\n' 'audio@6.0::IDevicesFactory/default' 'bluetooth@1.0::IBluetoothHci/default' \
        'keymaster@4.0::IKeymasterDevice/default' 'camera.provider@2.6::ICameraProvider/legacy/0' \
        'biometrics.fingerprint@2.1::IBiometricsFingerprint/default' 'radio@1.4::IRadio/slot1' 'sensors@2.0::ISensors/default' ;;
    'dumpsys media.audio_flinger') echo 'Output thread 0x1' ;;
    'dumpsys bluetooth_manager') echo '  enabled: true' ;;
    'dumpsys media.camera') echo 'Number of camera devices: 4' ;;
    'dumpsys sensorservice') echo '0x00000001) accel' ;;
    'dumpsys fingerprint') echo 'sensorId 0 HAL' ;;
    'dumpsys wifi') echo 'Wi-Fi is enabled' ;;
    'dumpsys battery') printf '  level: 80\n  status: 2\n' ;;
    'dumpsys display')
        echo 'mActiveModeId=1, DisplayModeRecord{mMode={id=1, width=1080, height=2400, fps=60.0}}'
        [[ -f $FAKE_NO_120 ]] || echo 'DisplayModeRecord{mMode={id=2, width=1080, height=2400, fps=120.0}}'
        echo 'mBrightness=0.4' ;;
    'dumpsys SurfaceFlinger') echo 'activeMode=60.00 Hz'; [[ -f $FAKE_NO_120 ]] && echo '(mode override by MisfDebugEnhance: yes, 2736)' ;;
    'cd /sys/class/power_supply/battery'*) printf 'wc_tx_en=0\nbatt_full_capacity=100\n' ;;
    *) : ;;
esac
ADB
chmod +x "$work/bin/adb"
export PATH="$work/bin:$PATH" FAKE_NO_120="$work/no120" FAKE_NO_HEALTH="$work/nohealth"

bash "$ROOT/scripts/device_check.sh" --output "$work/out/device-check/a" 2>/dev/null || failed 'healthy device failed'
s="$work/out/device-check/a/summary.txt"
grep -q '^PASS boot: screen enabled at 41 s' "$s" || failed 'boot time not read'
grep -q '^WARN selinux: 1 distinct denials' "$s" || failed 'denial not counted'
grep -q '^PASS display: a 120 Hz mode is announced' "$s" || failed '120 Hz not recognized'
grep -q '^PASS charge: wc_tx_en=0' "$s" || failed 'PowerShare node not read'
grep -q 'hal_x sysfs file {read }' "$work/out/device-check/a/avc.txt" || failed 'avc not grouped'

touch "$FAKE_NO_120" "$FAKE_NO_HEALTH"
if bash "$ROOT/scripts/device_check.sh" --output "$work/out/device-check/b" 2>/dev/null; then failed 'missing HAL accepted'; fi
s="$work/out/device-check/b/summary.txt"
grep -q '^FAIL aidl: android.hardware.health.IHealth/default missing' "$s" || failed 'missing HAL not reported'
grep -q '^FAIL display: no 120 Hz mode announced' "$s" || failed 'missing 120 Hz not reported'
grep -q '^FAIL display: SurfaceFlinger mode pinned (MisfDebugEnhance: yes, 2736)' "$s" || failed 'override not reported'
grep -q '^+FAIL aidl: android.hardware.health' "$work/out/device-check/b/diff.txt" || failed 'no diff against the first run'
printf 'device_check test passed.\n'
