#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: ADB without the cable through the native Android "Wireless debugging" (Settings >
# Additional settings > Developer options > Wireless debugging), so logs and live tests work while
# the device charges from a wall charger. Nothing is enabled from the host and no cable is needed:
# the phone turns it on and pairs with a code (TLS, authenticated per host key).
#
# Usage: scripts/adb_wifi.sh <command> [args]
#   pair HOST:PORT CODE   pair this computer once, with the address and the 6-digit code of
#                         "Pair device with pairing code" on the phone.
#   connect [HOST:PORT]   connect; without an address, find the phone over mDNS on the LAN, or
#                         reuse the last address (out/.cache/adb-wifi/address). The port changes
#                         every time Wireless debugging is switched on: pass the one shown on the
#                         phone when the remembered one fails.
#   off                   disconnect and switch Wireless debugging off on the phone (root).
#   status                remembered address, connected devices and mDNS services seen.
#
# Network: the phone and the computer must reach each other. A router with client (AP) isolation
# blocks that on the LAN (seen on 27/11/2026: ARP to the phone failed both ways); then use the
# phone's Tailscale address (100.x, the host is already on a tailnet) as HOST, or turn the
# isolation off. mDNS discovery only works on the same LAN.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf -- '- %s\n' "$*" >&2; }
usage='Usage: scripts/adb_wifi.sh <pair HOST:PORT CODE|connect [HOST:PORT]|off|status>'

command=${1:-}
[[ $# -gt 0 ]] && shift
case $command in pair|connect|off|status) ;; *) fail "$usage" ;; esac
hyos_check_dependencies adb-wifi check-deps >/dev/null || fail 'Missing dependencies; run scripts/dependencies.sh check adb-wifi.'

state_dir="$HYOS_OUT_DIR/.cache/adb-wifi"
state="$state_dir/address"
address_ok='^[A-Za-z0-9.:_-]+:[0-9]{1,5}$'
saved() { [[ -f $state ]] && sed -n 1p "$state" || true; }
remember() { mkdir -p -- "$state_dir"; printf '%s\n' "$1" > "$state"; }
# First _adb-tls-connect service announced on the LAN, as HOST:PORT.
discover() {
    adb mdns services 2>/dev/null | awk '$2 ~ /_adb-tls-connect/ && $3 ~ /:[0-9]+$/ { print $3; exit }'
}
connect_to() {
    local out
    out=$(adb connect "$1" 2>&1 || true)
    [[ $out == *"connected to"* ]] || { printf '%s\n' "$out" >&2; return 1; }
    adb -s "$1" wait-for-device
}
# Connected network devices (serial is HOST:PORT, or the mDNS name).
network_devices() { adb devices | awk 'NR > 1 && $2 == "device" && $1 ~ /:|_adb-tls-connect/ { print $1 }'; }

case $command in
    pair)
        [[ $# -eq 2 ]] || fail "$usage"
        [[ $1 =~ $address_ok ]] || fail "Invalid address: $1 (HOST:PORT of the pairing dialog)."
        [[ $2 =~ ^[0-9]{6}$ ]] || fail 'The pairing code has 6 digits.'
        out=$(adb pair "$1" "$2" 2>&1 || true)
        [[ $out == *"Successfully paired"* ]] || fail "Pairing failed: $out"
        info 'Paired. Now run: scripts/adb_wifi.sh connect HOST:PORT (the address under "IP address & port", not the pairing one).'
        ;;
    connect)
        [[ $# -le 1 ]] || fail "$usage"
        if [[ $# -eq 1 ]]; then
            [[ $1 =~ $address_ok ]] || fail "Invalid address: $1"
            candidates=("$1")
        else
            candidates=()
            found=$(discover)
            [[ -n $found ]] && candidates+=("$found")
            last=$(saved)
            [[ -n $last && $last != "$found" ]] && candidates+=("$last")
            [[ ${#candidates[@]} -gt 0 ]] || fail 'Phone not found over mDNS and no remembered address: pass the HOST:PORT shown under Wireless debugging.'
        fi
        for target in "${candidates[@]}"; do
            if connect_to "$target"; then
                remember "$target"
                info "Connected to $target."
                exit 0
            fi
        done
        fail "Could not connect (${candidates[*]}). Is Wireless debugging on, is this computer paired, and can it reach the phone (client isolation: use the Tailscale address)?"
        ;;
    off)
        mapfile -t devices < <(network_devices)
        [[ ${#devices[@]} -gt 0 ]] || fail 'No device connected over the network.'
        for target in "${devices[@]}"; do
            adb -s "$target" shell su -c 'settings put global adb_wifi_enabled 0' >/dev/null 2>&1 || \
                info "$target: could not switch Wireless debugging off (no root); turn it off on the phone."
            adb disconnect "$target" >/dev/null 2>&1 || true
            info "$target: disconnected."
        done
        ;;
    status)
        last=$(saved)
        info "Remembered address: ${last:-none}"
        adb devices -l | awk 'NR > 1 && NF'
        services=$(adb mdns services 2>/dev/null | awk 'NR > 1 && NF' || true)
        info "mDNS services on the LAN: ${services:-none}"
        ;;
esac
