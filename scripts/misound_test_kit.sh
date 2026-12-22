#!/usr/bin/env bash
# HyOS990: device test of the MiSound effect (port/vendor/MiSound effect, phase 2 of docs/misound.md)
# without a new image.
#   install  builds libmisoundfx_hyos.so (both ABIs, the module's compile.sh), takes the phone's
#            /vendor/etc/audio_effects.xml and rewrites it like the module's apply.sh, pushes both to
#            /data/local/tmp/hyos-misound and, as root, bind-mounts over /vendor (a copy of the
#            soundfx directories with the library added, and the rewritten audio_effects.xml), then
#            restarts the audio HAL. Nothing is written to the partitions; a reboot undoes it.
#   status   shows the mounts, the MiSound effects AudioFlinger holds and the effect's log.
#   remove   unmounts and restarts the audio HAL.
#   presenter-on / presenter-off  sets ro.audio.effect.center.support.xring with resetprop (live only)
#            and restarts zygote (soft reboot; the mounts stay): HyperOS then picks its Franklin effect
#            presenter, which holds the MiSound effect in system_server (no presenter on Exynos otherwise).
# Needs root on the phone (KernelSU su) and the HyperOS Dolby control module in the image (the
# misoundfx entry and /data/vendor/hyos_dolby). By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
action='' serial=''
while (( $# )); do
    case $1 in
        install|status|remove|presenter-on|presenter-off) action=$1; shift ;;
        --serial) (( $# >= 2 )) || { echo 'Error: missing value for --serial.' >&2; exit 2; }; serial=$2; shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/misound_test_kit.sh install|status|remove|presenter-on|presenter-off [--serial SERIAL]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ -n $action ]] || { echo 'Error: install, status, remove, presenter-on or presenter-off.' >&2; exit 2; }
adb_cmd=(${ADB:-adb})
[[ -z $serial ]] || adb_cmd+=(-s "$serial")
module="$root/port/vendor/MiSound effect"
work="$HYOS_OUT_DIR/misound-kit"
remote=/data/local/tmp/hyos-misound
mkdir -p -- "$work"

# Device side, run as root in init's mount namespace.
cat > "$work/kit.sh" <<'DEVICE'
#!/system/bin/sh
kit=/data/local/tmp/hyos-misound
if [ "$(readlink /proc/1/ns/mnt)" != "$(readlink /proc/self/ns/mnt)" ]; then
    exec nsenter -t 1 -m -- /system/bin/sh "$0" "$@"
fi
mounted() { grep -q " $1 " /proc/mounts; }
restart_audio() {
    pids=$(pidof android.hardware.audio.service android.hardware.audio.service.exynos 2>/dev/null)
    [ -n "$pids" ] || { echo 'audio HAL process not found'; return 1; }
    # A killed HAL is restarted by init, which also restarts audioserver (onrestart).
    kill $pids
    sleep 3
    echo "audio HAL restarted: $(pidof android.hardware.audio.service android.hardware.audio.service.exynos)"
}
case $1 in
    install)
        mounted /vendor/etc/audio_effects.xml && { echo 'already installed (remove first)'; exit 1; }
        for d in lib lib64; do
            [ -d /vendor/$d/soundfx ] && [ -f $kit/$d/libmisoundfx_hyos.so ] || continue
            rm -rf $kit/soundfx-$d && mkdir -p $kit/soundfx-$d || exit 1
            cp -a /vendor/$d/soundfx/. $kit/soundfx-$d/ || exit 1
            cp $kit/$d/libmisoundfx_hyos.so $kit/soundfx-$d/ || exit 1
            chmod 0755 $kit/soundfx-$d && chmod 0644 $kit/soundfx-$d/*.so
            chcon -R u:object_r:vendor_file:s0 $kit/soundfx-$d || exit 1
            mount -o bind $kit/soundfx-$d /vendor/$d/soundfx || exit 1
            echo "/vendor/$d/soundfx: $(ls $kit/soundfx-$d | wc -l) libraries"
        done
        chmod 0644 $kit/audio_effects.xml
        chcon "$(stat -c %C /vendor/etc/audio_effects.xml)" $kit/audio_effects.xml || exit 1
        mount -o bind $kit/audio_effects.xml /vendor/etc/audio_effects.xml || exit 1
        restart_audio ;;
    remove)
        for m in /vendor/etc/audio_effects.xml /vendor/lib/soundfx /vendor/lib64/soundfx; do
            # Lazy: the running audio HAL still holds the libraries (22/12/2026: "Device or resource
            # busy" left /vendor/lib64/soundfx mounted over a directory the next install deleted).
            mounted $m && umount -l $m && echo "unmounted $m"
        done
        restart_audio ;;
    presenter-on|presenter-off)
        rp=''
        for c in /data/adb/ksu/bin/resetprop /data/adb/magisk/resetprop $(command -v resetprop); do
            [ -x "$c" ] && { rp=$c; break; }
        done
        [ -n "$rp" ] || { echo 'resetprop not found'; exit 1; }
        if [ $1 = presenter-on ]; then "$rp" ro.audio.effect.center.support.xring true; else "$rp" --delete ro.audio.effect.center.support.xring; fi
        echo "ro.audio.effect.center.support.xring=[$(getprop ro.audio.effect.center.support.xring)], restarting zygote"
        setprop ctl.restart zygote ;;
    status)
        echo "xring presenter prop: [$(getprop ro.audio.effect.center.support.xring)]"
        grep -E 'soundfx|audio_effects' /proc/mounts || echo 'kit not mounted'
        grep -n misound /vendor/etc/audio_effects.xml
        echo '--- AudioFlinger effects'
        dumpsys media.audio_flinger | grep -i -B2 -A8 'HyOS990 MiSound' | head -60
        echo '--- log'
        logcat -d -s HyosMiSound HyosDap | tail -40
        ls -l /data/vendor/hyos_dolby/ ;;
esac
DEVICE

su_run() { "${adb_cmd[@]}" shell "su -c 'sh $remote/kit.sh $1'"; }
case $action in
    install)
        hyos_audio_ndk_ok || { echo 'Error: audio NDK missing; run scripts/dependencies.sh install audio.' >&2; exit 1; }
        rm -rf -- "$work/build" "$work/out" "$work/vendor"
        HYOS_ROOT_DIR=$root HYOS_MODULE_DIR=$module HYOS_BUILD_DIR="$work/build" HYOS_OUTPUT_DIR="$work/out" \
            bash "$module/compile.sh"
        mkdir -p -- "$work/vendor/etc/selinux"
        "${adb_cmd[@]}" pull /vendor/etc/audio_effects.xml "$work/vendor/etc/audio_effects.xml" >/dev/null
        echo '/data/vendor/hyos_dolby(/.*)?' > "$work/vendor/etc/selinux/vendor_file_contexts"
        HYOS_PARTITION_DIR="$work/vendor" bash "$module/apply.sh"
        "${adb_cmd[@]}" shell "rm -rf $remote; mkdir -p $remote/lib $remote/lib64"
        "${adb_cmd[@]}" push "$work/out/vendor/lib/soundfx/libmisoundfx_hyos.so" "$remote/lib/" >/dev/null
        "${adb_cmd[@]}" push "$work/out/vendor/lib64/soundfx/libmisoundfx_hyos.so" "$remote/lib64/" >/dev/null
        "${adb_cmd[@]}" push "$work/vendor/etc/audio_effects.xml" "$work/kit.sh" "$remote/" >/dev/null
        su_run install ;;
    status|remove|presenter-on|presenter-off)
        "${adb_cmd[@]}" shell "mkdir -p $remote"
        "${adb_cmd[@]}" push "$work/kit.sh" "$remote/" >/dev/null
        su_run "$action" ;;
esac
