#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: long-term orbit data for the Broadcom GNSS chip (29/12/2026).
#
# HyperOS asks for predicted orbit data every hour (MI GLP "force_xtra_injection") and the Samsung GNSS HAL 2.1
# requests it too (IGnssXtra download callback; libgps "waitingXtraInj"), but on Qualcomm phones the XTRA download
# lives in the Qualcomm vendor (izat) and the framework's own PSDS downloader has no server in the stock
# gps_debug.conf, so the chip never got orbit data: every start was a cold start. The server is the Broadcom one the
# stock gpsd is configured for (gps.xml RtoConfig/RtiConfig, gllto.glpals.com); the 7-day file is the one the HAL
# injects and gpsd stores as lto2.dat. The HIDL IGnssXtra only takes the long-term type.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
conf=$HYOS_PARTITION_DIR/system/etc/gps_debug.conf
[[ -f $conf ]] || fail 'gps_debug.conf missing.'
grep -q 'HYOS990-PSDS' "$conf" && fail 'orbit data server already present (applied twice?)'
if grep -Eq '^[[:space:]]*(LONGTERM_PSDS_SERVER|XTRA_SERVER)_[0-9]' "$conf"; then
    fail 'gps_debug.conf already sets a PSDS server; check the new system.'
fi
cat >> "$conf" <<'CONF'

# HYOS990-PSDS: Broadcom long-term orbit data for the Samsung GNSS HAL
# (platforms/exynos990/port/system/GNSS orbit data from Broadcom)
LONGTERM_PSDS_SERVER_1=https://gllto.glpals.com/7day/v5/latest/lto2.dat
CONF
printf -- '- GNSS: Broadcom long-term orbit data server in gps_debug.conf.\n' >&2
