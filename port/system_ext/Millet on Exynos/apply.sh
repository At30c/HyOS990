#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# millet_monitor reads and enlarges SO_RCVBUF of its netlink sockets ("binder socket buf=%d KB");
# the HyperOS policy only grants create/bind/read/write, so the first getsockopt was denied on
# 27/11/2026 ("denied { getopt } ... comm=millet_monitor ... tclass=netlink_socket") and the
# monitor never reached its event loop. The millet domain lives in the system_ext policy.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
cil="$HYOS_PARTITION_DIR/etc/selinux/system_ext_sepolicy.cil"
[[ -f $cil ]] || fail 'system_ext policy missing.'
grep -q '^(type millet)$' "$cil" || fail 'millet domain missing from the system_ext policy.'
rule='(allow millet millet (netlink_socket (getopt setopt)))'
grep -qxF "$rule" "$cil" && fail 'millet netlink rule already present (applied twice?)'
printf '%s\n' "$rule" >> "$cil"
