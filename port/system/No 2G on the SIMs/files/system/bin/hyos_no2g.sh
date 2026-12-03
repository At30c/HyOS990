#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: no 2G on the SIM subscriptions (port/system/No 2G on the SIMs).
# Uses the AOSP "allow 2G" reason (TelephonyManager ALLOWED_NETWORK_TYPES_REASON_ENABLE_2G = 3): the
# framework intersects it with the other reasons, so it holds when HyperOS rewrites the user reason
# (InternalTelephonyUtils.updateAllowedNetworkTypesFromDb puts preferred_network_mode<N>, with GSM,
# back at every phone process start and SIM event; seen on 02/12/2026). The value is kept per
# subscription in the subscription database; this runs at every boot for new subscription ids (an
# eSIM profile gets a new id after some changes).
# Mask: every NETWORK_TYPE_BITMASK type except GPRS, EDGE, CDMA, 1xRTT and GSM.
mask=1015732 hex=000f7fb4
# ITelephony transaction codes of this framework (filled by the module's apply.sh).
get=@GET@ set=@SET@
# The subscriptions appear some seconds after boot (the eSIM later than the physical SIM): retry for
# up to 3 minutes. Inactive subscriptions (slot -1, a disabled SIM) are set too when the framework
# accepts it, so they come back without 2G.
tries=0
while [ $tries -lt 36 ]; do
    for id in $(dumpsys isub | sed -nE 's/.*SubscriptionInfoInternal: id=([0-9]+) .*/\1/p' | sort -u); do
        case $(service call phone $get i32 $id i32 3) in *"$hex"*) continue ;; esac
        service call phone $set i32 $id i32 3 i64 $mask s16 com.android.shell >/dev/null 2>&1
        case $(service call phone $get i32 $id i32 3) in
            *"$hex"*) log -t hyos_no2g "subscription $id: 2G disabled" ;;
        esac
    done
    tries=$((tries + 1))
    sleep 5
done
