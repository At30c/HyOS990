#!/system/bin/sh
# HyOS990: device side of the MIVI adapter test (pushed by scripts/micam_test_kit.sh).
# Runs as root (KernelSU su). It stops the LineageOS camera provider (so only one process drives
# the Samsung camera HAL; it is started again at the end). In a private mount namespace it lays
# the kit over /vendor and /odm with overlayfs (nothing is written to the partitions, and the
# mounts vanish with the process), then, from /vendor/bin/hw (so the linker uses the vendor
# namespace):
#   1. hyos_micam_probe on each camera: our adapter alone drives a preview-like session
#      (probe-<camera>.txt, last frame in frame-<camera>.i420); a camera written <id>:<physical>
#      (the logical portrait camera, "3:2") also gets a 1920x1080 YUV stream on that physical
#      camera, so both of its sensors stream;
#   2. hyos_micam_service --no-register SECONDS: the MIVI stack (core, policy) starts on top of
#      the adapter (service.txt).
# In app mode (third argument "app") it skips both and runs the service registered as
# ICameraProvider/internal/0 (the instance the LineageOS provider declares) for SECONDS, so
# cameraserver and the HyperOS camera app use the MIVI stack; the camera app is stopped before
# and after. The service runs in the KernelSU domain, so its SELinux denials are not the real ones.
# The exit codes, the log and new tombstones are collected in logs/.
# In app mode a file named "stop" next to this script ends the run before SECONDS.
# Usage: su -c "sh /data/local/tmp/hyos-micam/run.sh [SECONDS] [CAMERAS] [load|app]"
# (default 20 "0 1 2" load).
# By At30c, GPL-3.0-or-later.
kit=${0%/*}
seconds=${1:-20}
cameras=${2:-0 1 2}
mode=${3:-load}
busybox=''
for candidate in /data/adb/ksu/bin/busybox /data/adb/magisk/busybox /data/adb/ap/bin/busybox; do
    [ -x "$candidate" ] && { busybox=$candidate; break; }
done
[ -n "$busybox" ] || { echo 'Error: no busybox (KernelSU) found.' >&2; exit 1; }
[ "$(id -u)" = 0 ] || { echo 'Error: run as root.' >&2; exit 1; }
logs=$kit/logs
rm -rf "$logs"; mkdir -p "$logs"
start=$(date '+%m-%d %H:%M:%S.000')
touch "$logs/.start"
# The log is saved while the test runs: the ring buffers overflow in a long app run (05/12/2026).
logcat -b all -v threadtime -T "$start" > "$logs/logcat.txt" 2>&1 &
logcat_pid=$!
# Written to storage every 2 s: a hardware watchdog reset while opening the portrait mode
# (11/12/2026, run 10) lost the last seconds still in the page cache.
( while kill -0 "$logcat_pid" 2>/dev/null; do sleep 2; sync; done ) &
sync_pid=$!
getprop ro.hyos.version > "$logs/rom-version.txt"
uname -a > "$logs/uname.txt"
provider=vendor.camera.provider
was_running=$(getprop init.svc.$provider)
[ "$was_running" != running ] || stop $provider
[ "$mode" != app ] || am force-stop com.android.camera

"$busybox" unshare -m "$busybox" sh -c '
    kit=$1 seconds=$2 busybox=$3 cameras=$4 mode=$5 logs=$1/logs
    "$busybox" mount --make-rprivate / || exit 90
    for part in vendor odm; do
        [ -d "$kit/root/$part" ] || continue
        "$busybox" mount -t overlay overlay -o "lowerdir=$kit/root/$part:/$part" "/$part" || exit 91
    done
    ls -l /vendor/lib64/libmicamera_adapter.so /vendor/bin/hw/hyos_micam_service \
        /vendor/bin/hw/hyos_micam_probe /vendor/etc/hyos_micam.conf
    if [ "$mode" = app ]; then
        /vendor/bin/hw/hyos_micam_service > "$logs/service.txt" 2>&1 &
        service=$!
        echo "service registered (pid $service); use the camera app for $seconds s"
        # Opens the camera app itself, with the secure (lock screen) camera action so a locked
        # phone works too, and keeps screenshots of the preview, so a run needs nobody at the phone.
        # Waits for cameraserver to list the MIVI cameras (adapter ones + 2 mock, 5 or more) before the app
        # reads its camera list and vendor tags.
        i=0
        while [ $i -lt 30 ]; do
            dumpsys media.camera 2>/dev/null | grep -qE "Number of camera devices: ([5-9]|[1-9][0-9])" && break
            sleep 1; i=$((i + 1))
        done
        sleep 2
        input keyevent KEYCODE_WAKEUP
        am start -a android.media.action.STILL_IMAGE_CAMERA_SECURE -n com.android.camera/.Camera > /dev/null 2>&1
        sleep 10; screencap -p "$logs/screen-10s.png"
        sleep 15; screencap -p "$logs/screen-25s.png"
        # A file "stop" next to this script ends the run early (micam_test_kit.sh collect --stop).
        rest=$((seconds - 29))
        while [ "$rest" -gt 0 ] && [ ! -e "$kit/stop" ]; do sleep 1; rest=$((rest - 1)); done
        kill -KILL "$service" 2>/dev/null
        wait "$service"
        echo "service: exit $?"
        exit 0
    fi
    for entry in $cameras; do
        camera=${entry%%:*}
        if [ "$camera" != "$entry" ]; then
            set -- --yuv 1 --yuvsize 1920x1080 --physical "${entry#*:}"
        else
            set --
        fi
        /vendor/bin/hw/hyos_micam_probe --camera "$camera" --frames 60 "$@" \
            --dump "$logs/frame-$camera.i420" > "$logs/probe-$camera.txt" 2>&1
        echo "probe camera $entry: exit $?"
    done
    /vendor/bin/hw/hyos_micam_service --no-register "$seconds" > "$logs/service.txt" 2>&1
    echo "service: exit $?"
' micam "$kit" "$seconds" "$busybox" "$cameras" "$mode" > "$logs/run.txt" 2>&1
echo $? > "$logs/exit.txt"
[ "$mode" != app ] || am force-stop com.android.camera
[ "$was_running" != running ] || start $provider

sleep 1
kill "$logcat_pid" "$sync_pid" 2>/dev/null
wait "$logcat_pid" "$sync_pid" 2>/dev/null
grep -E 'HyosMicam|MiCamHAL|CameraService|CameraProvider|com.android.camera|MiCamera|micam|mihal|MIVI|mialgo|camerahalserver|linker|CANNOT LINK|avc:' \
    "$logs/logcat.txt" > "$logs/logcat-micam.txt"
mkdir -p "$logs/tombstones"
find /data/tombstones -type f -newer "$logs/.start" -exec cp {} "$logs/tombstones/" \; 2>/dev/null
cat "$logs/run.txt"
for f in "$logs"/probe-*.txt; do [ -f "$f" ] && tail -n 2 "$f"; done
echo "logs in $logs"
