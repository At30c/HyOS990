#!/system/bin/sh
# HyOS990 (platforms/exynos9611 product/No Xiaomi background services): an update to a build without these Xiaomi
# services removes them from product and system_ext (remove.txt), but an update the Xiaomi store installed over
# the system copy stays in /data/app and would come back as a normal app (on the M21s the store had updated the
# Xiaomi search, com.android.quicksearchbox, on 26/12/2026). Only copies installed by the Xiaomi store are removed;
# an app installed some other way stays. Once per device: the marker is written when nothing failed, so an app
# the user installs again later is left alone. Same scheme as hyos_ime_cleanup (port/product/Gboard).
marker=/data/local/tmp/.hyos_xiaomi_cleanup
[ -e "$marker" ] && exit 0
failed=0
for pkg in com.xiaomi.mi_connect_service com.milink.service com.miui.analytics com.xiaomi.metoknlp \
           com.miui.personalassistant com.android.quicksearchbox com.miui.powerinsight; do
    path=$(pm path "$pkg" 2>/dev/null | head -n 1)
    case "$path" in
        package:/data/app/*) ;;
        *) continue ;;
    esac
    case "$(cmd package list packages -i "$pkg" 2>/dev/null)" in
        *"package:$pkg  installer=com.xiaomi.market"*) ;;
        *) continue ;;
    esac
    if cmd package uninstall "$pkg" >/dev/null 2>&1; then
        log -t hyos_xiaomi_cleanup "removed $pkg (Xiaomi store copy, ${path#package:})"
    else
        log -p w -t hyos_xiaomi_cleanup "could not remove $pkg (${path#package:})"
        failed=1
    fi
done
[ "$failed" = 0 ] && touch "$marker"
