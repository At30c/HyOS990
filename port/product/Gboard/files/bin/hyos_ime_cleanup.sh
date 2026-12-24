#!/system/bin/sh
# HyOS990 (port/product/Gboard): an update to a build with Gboard removes the Xiaomi CN keyboards from
# product, but Baidu and iFlytek came from product/data-app, which Android copies to /data/app on the first
# boot, so they stay installed after an OTA. Only the copies at the preinstall path are removed: a keyboard
# the user installs again (from a store, /data/app/~~...) is never touched. Runs as shell at every boot;
# once the copies are gone it only queries the package manager.
for entry in com.baidu.input_mi:/data/app/BaiduIME/ com.iflytek.inputmethod.miui:/data/app/iFlytekIME/; do
    pkg=${entry%%:*}
    dir=${entry#*:}
    path=$(pm path "$pkg" 2>/dev/null)
    case "$path" in
        "package:$dir"*)
            if cmd package uninstall "$pkg" >/dev/null 2>&1; then
                log -t hyos_ime_cleanup "removed $pkg (${path#package:})"
            else
                log -p w -t hyos_ime_cleanup "could not remove $pkg (${path#package:})"
            fi
            ;;
    esac
done
