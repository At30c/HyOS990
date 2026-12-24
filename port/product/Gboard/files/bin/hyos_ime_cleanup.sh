#!/system/bin/sh
# HyOS990 (port/product/Gboard): an update to a build with Gboard removes the Xiaomi CN keyboards from
# product (remove.txt), but Android keeps their copies in /data/app, so they stay installed after an OTA:
#  - the preinstall copies: Baidu and iFlytek came from product/data-app, copied to /data/app on the first
#    boot (/data/app/BaiduIME/, /data/app/iFlytekIME/);
#  - the updates the Xiaomi store (installer com.xiaomi.market) put over the system or data-app copies
#    (/data/app/~~...): on the S20+ the store had updated Baidu, iFlytek and Xiaomi Type on 10/12/2026.
# Only those copies are removed; a keyboard installed some other way stays. It runs once per device (the
# marker is written when nothing failed), so a keyboard the user installs again later is left alone.
marker=/data/local/tmp/.hyos_ime_cleanup
[ -e "$marker" ] && exit 0
failed=0
for pkg in com.baidu.input_mi com.iflytek.inputmethod.miui com.xiaomi.type com.sohu.inputmethod.sogou.xiaomi; do
    path=$(pm path "$pkg" 2>/dev/null | head -n 1)
    case "$path" in
        package:/data/app/BaiduIME/*|package:/data/app/iFlytekIME/*)
            from=preinstall
            ;;
        package:/data/app/*)
            case "$(cmd package list packages -i "$pkg" 2>/dev/null)" in
                *"package:$pkg  installer=com.xiaomi.market"*) from="Xiaomi store" ;;
                *) continue ;;
            esac
            ;;
        *)
            continue
            ;;
    esac
    if cmd package uninstall "$pkg" >/dev/null 2>&1; then
        log -t hyos_ime_cleanup "removed $pkg ($from copy, ${path#package:})"
    else
        log -p w -t hyos_ime_cleanup "could not remove $pkg (${path#package:})"
        failed=1
    fi
done
[ "$failed" = 0 ] && touch "$marker"
