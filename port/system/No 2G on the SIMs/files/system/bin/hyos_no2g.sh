#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: allowed network types of both SIM slots without 2G (port/system/No 2G on the SIMs).
# UMTS|HSDPA|HSUPA|HSPA|LTE|HSPA+|TD_SCDMA|LTE_CA|NR (TelephonyManager NETWORK_TYPE_BITMASK_*).
mask=11010101001110000100
# The subscriptions appear some seconds after boot (the eSIM later than the physical SIM): retry
# each slot for up to 3 minutes, both slots at once. A disabled SIM has no subscription and is
# skipped.
for slot in 0 1; do (
    tries=0
    while [ $tries -lt 36 ]; do
        cur=$(cmd phone get-allowed-network-types-for-users -s $slot 2>&1)
        case $cur in
            *"No valid subscription"*) ;;
            *GSM*|*GPRS*|*EDGE*)
                cmd phone set-allowed-network-types-for-users -s $slot $mask >/dev/null 2>&1 &&
                    log -t hyos_no2g "slot $slot: 2G removed (was $cur)"
                break ;;
            *) log -t hyos_no2g "slot $slot: already without 2G"; break ;;
        esac
        tries=$((tries + 1))
        sleep 5
    done
) & done
wait
