#!/usr/bin/env bash
# HyOS990: device test of the Exynos MIVI adapter (steps 2-4 of docs/micam-adapter.md).
#   prepare  assembles the kit in out/micam-adapter/DEVICE/test-kit: the MIVI stack the port module
#            installs (scripts/micam_stack.sh) plus the session probe.
#   run      pushes the kit to /data/local/tmp/hyos-micam, runs it as root in a private mount
#            namespace (overlayfs over /vendor and /odm, nothing written to the partitions) and pulls
#            the logs into out/micam-adapter/DEVICE/test-logs/<time>/. It first runs the session
#            probe on each camera of --cameras (default "0 1 2"), then the MIVI service. With
#            --app it runs the service registered as the camera provider instead, while the
#            camera app is used. With --detach the run goes on by itself on the phone (no adb
#            session needed, the cable can be unplugged) and returns at once.
#   collect  pulls the logs of a detached run once it ends; --stop ends it first (app mode).
# The rodin libraries are Xiaomi binaries: the kit stays in out/ and on the test device only.
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2slte action='' port='' serial='' seconds='' keep=0 cameras='0 1 2' mode=load detach=0 stop=0
while (( $# )); do
    case $1 in
        prepare|run|collect) action=$1; shift ;;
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
        --detach) detach=1; shift ;;
        --stop) stop=1; shift ;;
        --help|-h)
            echo 'Usage: bash scripts/micam_test_kit.sh [DEVICE] prepare [--port-dir DIR]'
            echo '       bash scripts/micam_test_kit.sh [DEVICE] run [--serial SERIAL] [--seconds N] [--cameras "0 1 2"] [--app] [--detach] [--keep]'
            echo '       bash scripts/micam_test_kit.sh [DEVICE] collect [--serial SERIAL] [--stop] [--keep]'
            echo '  --app: run the service registered as the camera provider for N s (default 120) and use'
            echo '         the camera app meanwhile; without it, the session probe and the load test (N=20).'
            echo '  --detach: the run goes on by itself on the phone; collect pulls its logs (--stop ends it).'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ -n $action ]] || { echo 'Error: prepare, run or collect.' >&2; exit 2; }
[[ -n $seconds ]] || { [[ $mode == app ]] && seconds=120 || seconds=20; }
[[ $seconds =~ ^[0-9]+$ && $cameras =~ ^[0-9]+(:[0-9]+)?( [0-9]+(:[0-9]+)?)*$ ]] || { echo "Error: bad --seconds or --cameras." >&2; exit 2; }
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
    # Our fusion pass-through plugins (docs/camera-hyperos.md), built by hand for now: without
    # them the seamless zoom camera 20 (framework camera 0) fails its first request
    # (m_previewHandle is NULL) and the camera app hangs on the rear camera (11/12/2026).
    fusion="$HYOS_OUT_DIR/camera-fusion/$device"
    for lib in libtriplepreview_interface.so libtriplecapture_interface.so; do
        if [[ -f $fusion/$lib ]]; then
            install -m 0644 -- "$fusion/$lib" "$kit/root/vendor/lib64/"
            printf 'Our fusion pass-through: vendor/lib64/%s\n' "$lib" >> "$kit/MANIFEST.txt"
        else
            echo "Warning: $fusion/$lib is missing: the rear camera 20 will fail in the app." >&2
        fi
    done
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
if [[ $action == collect ]]; then
    # A detached run: asks it to stop (--stop), waits for it to finish, then pulls its logs.
    adb "${adb_args[@]}" shell "su -c 'test -d $remote/logs'" || {
        echo "Error: no detached run on the device ($remote/logs)." >&2; exit 1;
    }
    (( ! stop )) || adb "${adb_args[@]}" shell "su -c 'touch $remote/stop'"
    while ! adb "${adb_args[@]}" shell "su -c 'test -f $remote/logs/exit.txt'"; do
        (( stop )) || { echo 'The detached run is still going; pass --stop to end it now.'; exit 0; }
        sleep 2
    done
    mkdir -p "$logs"
    adb "${adb_args[@]}" shell "su -c 'cat $remote/detached.txt'" | tr -d '\r' | tee "$logs/result.txt"
    adb "${adb_args[@]}" pull "$remote/logs" "$logs/" > /dev/null
    (( keep )) || adb "${adb_args[@]}" shell "su -c 'rm -rf $remote'" >/dev/null
    printf 'Logs: %s\n' "$logs"
    exit 0
fi
mkdir -p "$logs"
# The device script is test code: always push the current one.
cp -- "$root/modules/exynos990/micam_adapter/tests/load_test_device.sh" "$kit/run.sh"
adb "${adb_args[@]}" shell "su -c 'rm -rf $remote'" >/dev/null
adb "${adb_args[@]}" push "$kit" "$remote" > "$logs/push.txt"
if (( detach )); then
    # Runs on the phone on its own (setsid, no adb session): the USB cable can be unplugged and the
    # run survives adb dropping; 'collect' gets the logs later.
    adb "${adb_args[@]}" shell "su -c 'setsid sh $remote/run.sh $seconds \"$cameras\" $mode > $remote/detached.txt 2>&1 < /dev/null &'"
    rm -rf -- "$logs"
    printf 'Detached run started on the device for %s s; logs with: bash scripts/micam_test_kit.sh %s collect [--stop]\n' \
        "$seconds" "$device"
    exit 0
fi
adb "${adb_args[@]}" shell "su -c 'sh $remote/run.sh $seconds \"$cameras\" $mode'" | tr -d '\r' | tee "$logs/result.txt"
adb "${adb_args[@]}" pull "$remote/logs" "$logs/" > /dev/null
(( keep )) || adb "${adb_args[@]}" shell "su -c 'rm -rf $remote'" >/dev/null
printf 'Logs: %s\n' "$logs"
