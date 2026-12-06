#!/usr/bin/env bash
# HyOS990: device test of the Exynos MIVI adapter (steps 2-4 of docs/micam-adapter.md).
#   prepare  assembles the kit in out/micam-adapter/DEVICE/test-kit: the MIVI stack the port module
#            installs (scripts/micam_stack.sh) plus the session probe.
#   run      pushes the kit to /data/local/tmp/hyos-micam, runs it as root in a private mount
#            namespace (overlayfs over /vendor and /odm, nothing written to the partitions) and pulls
#            the logs into out/micam-adapter/DEVICE/test-logs/<time>/. It first runs the session
#            probe on each camera of --cameras (default "0 1 2"), then the MIVI service. With
#            --app it runs the service registered as the camera provider instead, while the
#            camera app is used.
# The rodin libraries are Xiaomi binaries: the kit stays in out/ and on the test device only.
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2slte action='' port='' serial='' seconds='' keep=0 cameras='0 1 2' mode=load
while (( $# )); do
    case $1 in
        prepare|run) action=$1; shift ;;
        [a-z0-9]*) device=$1; shift ;;
        --port-dir|--serial|--seconds|--cameras)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in
                --port-dir) port=$2 ;; --serial) serial=$2 ;; --seconds) seconds=$2 ;;
                --cameras) cameras=$2 ;;
            esac
            shift 2 ;;
        --keep) keep=1; shift ;;
        --app) mode=app; shift ;;
        --help|-h)
            echo 'Usage: bash scripts/micam_test_kit.sh [DEVICE] prepare [--port-dir DIR]'
            echo '       bash scripts/micam_test_kit.sh [DEVICE] run [--serial SERIAL] [--seconds N] [--cameras "0 1 2"] [--app] [--keep]'
            echo '  --app: run the service registered as the camera provider for N s (default 120) and use'
            echo '         the camera app meanwhile; without it, the session probe and the load test (N=20).'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ -n $action ]] || { echo 'Error: prepare or run.' >&2; exit 2; }
[[ -n $seconds ]] || { [[ $mode == app ]] && seconds=120 || seconds=20; }
[[ $seconds =~ ^[0-9]+$ && $cameras =~ ^[0-9]+( [0-9]+)*$ ]] || { echo "Error: bad --seconds or --cameras." >&2; exit 2; }
work="$HYOS_OUT_DIR/micam-adapter/$device"
kit="$work/test-kit"
remote=/data/local/tmp/hyos-micam

if [[ $action == prepare ]]; then
    hyos_check_dependencies camera build
    if [[ -z $port ]]; then
        port="$HYOS_OUT_DIR/port/$device-lineage"
        [[ -d $port ]] || port="$HYOS_OUT_DIR/port/$device"
    fi
    port=$(readlink -m -- "$port")
    built="$work/current"
    [[ -f $built/test/hyos_micam_probe ]] || {
        echo 'Error: build the adapter first (scripts/micam_adapter_build.sh).' >&2; exit 1;
    }
    rm -rf -- "$kit"; mkdir -p "$kit/root"
    # The stack the port module installs (scripts/micam_stack.sh), plus the session probe.
    bash "$root/scripts/micam_stack.sh" "$device" --port-dir "$port" --adapter "$built" \
        --output "$kit/root" --manifest "$kit/MANIFEST.txt"
    sed -i '1s/^/Device test kit, not for distribution. /' "$kit/MANIFEST.txt"
    install -m 0755 -- "$built/test/hyos_micam_probe" "$kit/root/vendor/bin/hw/"
    # Test only: the MIVI core logs to logcat only with level <= 4 and its groups enabled
    # (rodin ships Mivi3LogLevel 5 and Mivi3LogGroupsEnable 0).
    sed -i 's/"Mivi3LogLevel" : 5/"Mivi3LogLevel" : 2/; s/"Mivi3LogGroupsEnable" : 0/"Mivi3LogGroupsEnable" : 2147483647/' \
        "$kit/root/odm/etc/camera/xiaomi/mivisettings.json"
    cp -- "$root/modules/exynos990/micam_adapter/tests/load_test_device.sh" "$kit/run.sh"
    mapfile -t shipped < <(sed -n 's/^  \(vendor\|odm\)\(\/lib64\/.*\)/\1\2/p' "$kit/MANIFEST.txt")
    (cd "$kit" && find root -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
    mtk=$(printf '%s\n' "${shipped[@]}" | grep -ciE 'mtk|libged|gralloc_extra|ion_' || true)
    printf 'Test kit: %s (%s, %d rodin libraries, %d of them MediaTek)\n' "$kit" \
        "$(du -sh "$kit" | cut -f1)" "${#shipped[@]}" "$mtk"
    exit 0
fi

hyos_check_dependencies device-check
[[ -f $kit/run.sh ]] || { echo 'Error: prepare the kit first.' >&2; exit 1; }
adb_args=()
[[ -z $serial ]] || adb_args=(-s "$serial")
[[ $(adb "${adb_args[@]}" get-state 2>/dev/null || true) == device ]] || {
    echo 'Error: no device in Android (adb get-state).' >&2; exit 1;
}
[[ $(adb "${adb_args[@]}" shell 'su -c id' 2>/dev/null) == *uid=0* ]] || {
    echo 'Error: root (su) is not available to the shell; allow it in the KernelSU manager.' >&2; exit 1;
}
logs="$work/test-logs/$(date -u +%Y%m%dT%H%M%SZ)"
mkdir -p "$logs"
adb "${adb_args[@]}" shell "su -c 'rm -rf $remote'" >/dev/null
adb "${adb_args[@]}" push "$kit" "$remote" > "$logs/push.txt"
adb "${adb_args[@]}" shell "su -c 'sh $remote/run.sh $seconds \"$cameras\" $mode'" | tr -d '\r' | tee "$logs/result.txt"
adb "${adb_args[@]}" pull "$remote/logs" "$logs/" > /dev/null
(( keep )) || adb "${adb_args[@]}" shell "su -c 'rm -rf $remote'" >/dev/null
printf 'Logs: %s\n' "$logs"
