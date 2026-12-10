#!/system/bin/sh
# HyOS990: runs eden_probe on the phone with the vendor linker section. By At30c, GPL-3.0-or-later.
# Push eden_probe, this script and the models to /data/local/tmp/npu, then as root:
#   sh /data/local/tmp/npu/eden_run.sh [eden_probe options] /data/local/tmp/npu/MODEL.tflite | cat
# A binary under /data/local/tmp gets the "unrestricted" linker section, which cannot load the
# vendor EDEN libraries; so the probe is bound over a vendor executable path inside a private mount
# namespace (busybox unshare), as the camera probes are. Nothing outside that namespace changes.
dir=/data/local/tmp/npu
target=/vendor/bin/hw/android.hardware.neuralnetworks@1.3-service.eden-drv
bb=$(command -v busybox || echo /data/adb/ksu/bin/busybox)
[ "$(id -u)" = 0 ] || { echo 'run as root'; exit 1; }
[ -x "$dir/eden_probe" ] || chmod 0755 "$dir/eden_probe"
exec "$bb" unshare -m --propagation private sh -c \
    "mount --bind '$dir/eden_probe' '$target' && exec '$target' \"\$@\"" eden_probe "$@"
