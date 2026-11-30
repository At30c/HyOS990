#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: read-only health check of an installed ROM over ADB, so every build is checked the
# same way and two runs can be compared. Nothing is written to the phone.
#
# Usage: scripts/device_check.sh [--serial SERIAL] [--output DIR] [--compare DIR|--no-compare]
#   --serial    adb serial (default: the only device connected).
#   --output    report directory (default: out/device-check/<UTC time>).
#   --compare   earlier report to diff summary.txt against (default: the newest earlier one).
#
# Root (KernelSU su) is used when the phone grants it to the shell; without it some checks
# (dmesg, tombstones, sysfs) are reported as "skip".
#
# Output: summary.txt (one "PASS|WARN|FAIL|SKIP area: detail" line per check, stable between
# runs so it diffs well), raw/ with the full dumps the checks read, and diff.txt against the
# earlier report. Exit code 0 when nothing FAILed, 1 otherwise.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 2; }
info() { printf -- '- %s\n' "$*" >&2; }
usage='Usage: scripts/device_check.sh [--serial SERIAL] [--output DIR] [--compare DIR|--no-compare]'

serial='' output='' compare='' compare_off=0
while [[ $# -gt 0 ]]; do
    case $1 in
        --serial) [[ $# -ge 2 ]] || fail "$usage"; serial=$2; shift 2 ;;
        --output) [[ $# -ge 2 ]] || fail "$usage"; output=$2; shift 2 ;;
        --compare) [[ $# -ge 2 ]] || fail "$usage"; compare=$2; shift 2 ;;
        --no-compare) compare_off=1; shift ;;
        -h|--help) printf '%s\n' "$usage"; exit 0 ;;
        *) fail "$usage" ;;
    esac
done
hyos_check_dependencies device-check check-deps >/dev/null || fail 'Missing dependencies; run scripts/dependencies.sh check device-check.'

adb_args=()
[[ -n $serial ]] && adb_args=(-s "$serial")
state=$(adb "${adb_args[@]}" get-state 2>/dev/null || true)
[[ $state == device ]] || fail 'No device in Android (adb get-state is not "device"); connect the cable or run scripts/adb_wifi.sh connect.'

base="$HYOS_OUT_DIR/device-check"
[[ -n $output ]] || output="$base/$(date -u +%Y%m%dT%H%M%SZ)"
mkdir -p -- "$output/raw"
summary="$output/summary.txt"
: > "$summary"

# Shell on the phone; as root when su works. stderr kept, so empty results are explained.
root=0
if [[ $(adb "${adb_args[@]}" shell 'su -c id' 2>/dev/null) == *uid=0* ]]; then root=1; fi
dev() {
    local shell=sh
    (( root )) && shell="su -c sh"
    printf "%s\n" "$1" | adb "${adb_args[@]}" shell "$shell" 2>&1 | tr -d "\r" || true
}
# dump NAME COMMAND: run on the phone and keep the output in raw/NAME.txt.
dump() { dev "$2" > "$output/raw/$1.txt" || true; }
raw() { cat -- "$output/raw/$1.txt"; }
result() { printf '%-4s %s\n' "$1" "$2" | tee -a "$summary" >&2; }
prop() { grep -m1 -F "[$1]:" "$output/raw/props.txt" | sed 's/.*\]: \[\(.*\)\]$/\1/' || true; }

info "Report: $output (root: $( (( root )) && echo yes || echo no))"

# --- Identity and boot ---------------------------------------------------------------------
dump props 'getprop'
dump uname 'uname -a'
dump uptime 'cat /proc/uptime'
{
    printf 'rom=%s timestamp=%s device=%s\n' "$(prop ro.hyos.version)" "$(prop ro.hyos.timestamp)" "$(prop ro.hyos.device)"
    printf 'build=%s\n' "$(prop ro.build.fingerprint)"
    printf 'kernel=%s\n' "$(raw uname)"
    printf 'vendor_base=%s\n' "$(prop ro.vendor.build.fingerprint)"
} > "$output/identity.txt"
[[ $(prop sys.boot_completed) == 1 ]] && result PASS 'boot: sys.boot_completed=1' || result FAIL 'boot: sys.boot_completed is not 1'
dump boot_events 'logcat -b events -d -s boot_progress_enable_screen boot_progress_ams_ready'
screen_ms=$(raw boot_events | awk '/boot_progress_enable_screen/ { gsub(/[^0-9]/, "", $NF); v = $NF } END { print v }')
if [[ -n $screen_ms ]]; then
    result PASS "boot: screen enabled at $(( screen_ms / 1000 )) s"
else
    result SKIP 'boot: boot_progress_enable_screen no longer in the event log'
fi
result PASS "selinux: $(dev getenforce)"

# --- SELinux denials, by source domain, target type and class -------------------------------
if (( root )); then dump dmesg 'dmesg'; fi
dump logcat 'logcat -d -b main,system,crash'
avc=$( { raw logcat; (( root )) && raw dmesg; } | grep -o 'avc: *denied.*' | \
    sed -n 's/.*denied *{ \([^}]*\)}.*scontext=u:r:\([^:]*\):.*tcontext=u:[a-z_]*:\([^:]*\):[^ ]* *tclass=\([a-z_]*\).*/\2 \3 \4 {\1}/p' | \
    sort | uniq -c | sort -rn || true)
printf '%s\n' "$avc" > "$output/avc.txt"
avc_n=$(printf '%s\n' "$avc" | awk 'NF { n++ } END { print n + 0 }')
if (( avc_n == 0 )); then result PASS 'selinux: no avc denials in the logs read'
else result WARN "selinux: $avc_n distinct denials (avc.txt); top: $(printf '%s\n' "$avc" | sed -n '1{s/^ *//;p}')"; fi

# --- Crashes --------------------------------------------------------------------------------
crashes=$(raw logcat | grep -c -E 'FATAL EXCEPTION|Fatal signal|\*\*\* \*\*\* \*\*\*' || true)
(( crashes == 0 )) && result PASS 'crash: no fatal exception or native crash in logcat' \
    || result WARN "crash: $crashes fatal exceptions or native crashes in logcat (raw/logcat.txt)"
if (( root )); then
    dump tombstones 'ls -l /data/tombstones'
    result PASS "crash: $(raw tombstones | grep -c 'tombstone_' || true) tombstones in /data/tombstones"
else
    result SKIP 'crash: tombstones need root'
fi
dump init_svc 'getprop | grep "^\[init.svc\."'
restarting=$(raw init_svc | grep -E '\[(restarting|stopped)\]' | sed 's/^\[init.svc.\([^]]*\)\]: \[\([a-z]*\)\]/\1(\2)/' | tr '\n' ' ' || true)
[[ -z $restarting ]] && result PASS 'init: no service restarting or stopped' \
    || result WARN "init: $restarting"

# --- HALs and services ----------------------------------------------------------------------
dump services 'service list'
dump lshal 'lshal -i --neat'
aidl=(
    'vendor.xiaomi.hardware.micharge.IMiCharge/default'
    'vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature/default'
    'android.hardware.gatekeeper.IGatekeeper/default'
    'android.system.keystore2.IKeystoreService/default'
    'android.hardware.graphics.composer3.IComposer/default'
    'android.hardware.power.IPower/default'
    'android.hardware.vibrator.IVibrator/default'
    'android.hardware.health.IHealth/default'
)
hidl=(
    'android.hardware.bluetooth@1.0::IBluetoothHci/default'
    'android.hardware.keymaster@4.0::IKeymasterDevice/default'
)
# The two vendor bases (build.sh --vendor-base) expose different HAL sets: the LineageOS 24.0 vendor
# has AIDL camera/fingerprint/radio/sensors, audio 7.1 and no ILights (brightness goes through
# the Composer); the Samsung vendor keeps the HIDL ones, audio 6.0 and the Samsung lights.
if raw services | grep -q 'vendor\.lineage\.'; then
    vendor_base=lineage
    aidl+=('android.hardware.camera.provider.ICameraProvider/internal/0'
        'android.hardware.biometrics.fingerprint.IFingerprint/default'
        'android.hardware.radio.modem.IRadioModem/slot1'
        'android.hardware.sensors.ISensors/default'
        'vendor.lineage.powershare.IPowerShare/default')
    hidl+=('android.hardware.audio@7.1::IDevicesFactory/default')
else
    vendor_base=samsung
    aidl+=('android.hardware.light.ILights/default')
    hidl+=('android.hardware.audio@6.0::IDevicesFactory/default'
        'android.hardware.camera.provider@2.6::ICameraProvider/legacy/0'
        'android.hardware.biometrics.fingerprint@2.1::IBiometricsFingerprint/default'
        'android.hardware.radio@1.4::IRadio/slot1'
        'android.hardware.sensors@2.0::ISensors/default')
fi
result PASS "vendor: $vendor_base base"
for name in "${aidl[@]}"; do
    raw services | grep -q -F "$name:" && result PASS "aidl: $name" || result FAIL "aidl: $name missing"
done
if raw lshal | grep -q '::'; then
    for name in "${hidl[@]}"; do
        raw lshal | grep -q -F "$name" && result PASS "hidl: $name" || result FAIL "hidl: $name missing"
    done
else
    result SKIP "hidl: lshal gave no list ($(raw lshal | head -c 80))"
fi

# --- Features -------------------------------------------------------------------------------
dump audio 'dumpsys media.audio_flinger'
n=$(raw audio | grep -c -E '^Output thread|^  Output thread' || true)
(( n > 0 )) && result PASS "audio: $n output threads" || result FAIL 'audio: no output thread in audio_flinger'
dump bluetooth 'dumpsys bluetooth_manager'
raw bluetooth | grep -q -i -E 'enabled: *true|state: *(ON|BLE_ON)' && result PASS 'bluetooth: enabled' \
    || result WARN 'bluetooth: off or not reported (switch it on before the check)'
dump camera 'dumpsys media.camera'
n=$(raw camera | sed -n 's/.*Number of camera devices: *\([0-9]*\).*/\1/p' | head -1)
[[ ${n:-0} -gt 0 ]] && result PASS "camera: $n devices" || result FAIL 'camera: no camera device'
dump sensors 'dumpsys sensorservice'
n=$(raw sensors | grep -c -E '^0x[0-9a-f]+\)' || true)
(( n > 0 )) && result PASS "sensors: $n sensors" || result FAIL 'sensors: none listed'
dump fingerprint 'dumpsys fingerprint'
raw fingerprint | grep -q -i -E 'prints|"id"|sensorId|HAL' && result PASS 'fingerprint: service answers' \
    || result FAIL 'fingerprint: no fingerprint service data'
dump wifi 'dumpsys wifi'
raw wifi | grep -q 'Wi-Fi is enabled' && result PASS 'wifi: enabled' || result WARN 'wifi: off or not reported'
sim=$(prop gsm.sim.state) net=$(prop gsm.network.type) op=$(prop gsm.operator.alpha)
[[ $sim == *LOADED* || $sim == *READY* ]] && result PASS "radio: sim=$sim network=$net operator=$op" \
    || result WARN "radio: sim=$sim network=$net"
dump battery 'dumpsys battery'
result PASS "battery: $(raw battery | awk -F': ' '/^  (level|temperature|status|AC powered|USB powered|Wireless powered)/ { gsub(/^ +/, "", $1); printf "%s=%s ", $1, $2 }')"

# --- Display: brightness and refresh rate -----------------------------------------------------
dump display 'dumpsys display'
dump surfaceflinger 'dumpsys SurfaceFlinger'
dump refresh_settings 'for k in user_refresh_rate miui_refresh_rate peak_refresh_rate min_refresh_rate is_smart_fps; do printf "%s=%s\n" $k "$(settings get system $k)"; done; printf "persist.vendor.dfps.level=%s\n" "$(getprop persist.vendor.dfps.level)"'
modes=$(raw display | grep -o -E 'width=[0-9]+, height=[0-9]+, fps=[0-9.]+' | sort -u | \
    sed 's/width=\([0-9]*\), height=\([0-9]*\), fps=\([0-9.]*\)/\1x\2@\3/' | tr '\n' ' ' || true)
active=$(raw display | grep -m1 -o -E 'mActiveMode(Id)?=[^,}]*' || true)
[[ -n $modes ]] && result PASS "display: modes $modes" || result FAIL 'display: no display mode listed'
if printf '%s' "$modes" | grep -q -E '@(119|120)'; then result PASS 'display: a 120 Hz mode is announced'
else result FAIL 'display: no 120 Hz mode announced (HWC or the group filter)'; fi
result PASS "display: $active; $(raw refresh_settings | tr '\n' ' ')"
sf_rate=$(raw surfaceflinger | grep -m1 -o -E '(activeMode|Active mode|refresh-rate)[^,]*[0-9.]+ *Hz' || true)
[[ -n $sf_rate ]] && result PASS "display: SurfaceFlinger $sf_rate" || result SKIP 'display: SurfaceFlinger active rate not found'
# The Xiaomi SurfaceFlinger ignores the DisplayManager policy (resolution and refresh rate from
# Settings) while its debug-enhance override is set (docs/refresh-rate-120hz.md).
if raw surfaceflinger | grep -q 'mode override by MisfDebugEnhance: yes'; then
    result FAIL "display: SurfaceFlinger mode pinned ($(raw surfaceflinger | grep -m1 -o 'MisfDebugEnhance: yes, [0-9]*'))"
fi
brightness=$(raw display | grep -m1 -o -E 'mBrightness=[0-9.]+' || true)
result PASS "display: ${brightness:-mBrightness not reported}"

# --- Charging and reverse wireless (PowerShare) ----------------------------------------------
if (( root )); then
    dump charge 'cd /sys/class/power_supply/battery && for n in wc_tx_en wc_status batt_full_capacity charge_type online; do printf "%s=%s\n" $n "$(cat $n 2>&1)"; done; printf "wireless_online=%s\n" "$(cat /sys/class/power_supply/wireless/online 2>&1)"'
    raw charge | grep -q '^wc_tx_en=[01]$' && result PASS "charge: $(raw charge | tr '\n' ' ')" \
        || result FAIL "charge: wc_tx_en unreadable ($(raw charge | tr '\n' ' '))"
else
    result SKIP 'charge: sysfs needs root'
fi
raw logcat | grep -q 'MiCharge transact failed' && result FAIL 'charge: IMiCharge transactions fail (logcat)' \
    || result PASS 'charge: no IMiCharge transaction failure'

# --- Comparison with the earlier report ------------------------------------------------------
if (( ! compare_off )); then
    if [[ -z $compare ]]; then
        compare=$(find "$base" -mindepth 2 -maxdepth 2 -name summary.txt ! -path "$output/*" -printf '%h\n' 2>/dev/null | sort | tail -1)
    fi
    if [[ -n $compare && -f $compare/summary.txt ]]; then
        diff -u --label "${compare##*/}" --label "${output##*/}" "$compare/summary.txt" "$summary" > "$output/diff.txt" || true
        info "Changes against ${compare##*/}: $(grep -c '^[-+][A-Z]' "$output/diff.txt" || true) lines (diff.txt)"
    fi
fi

fails=$(grep -c '^FAIL' "$summary" || true) warns=$(grep -c '^WARN' "$summary" || true)
info "Done: $(grep -c '^PASS' "$summary" || true) pass, $warns warn, $fails fail. Summary: $summary"
(( fails == 0 ))
