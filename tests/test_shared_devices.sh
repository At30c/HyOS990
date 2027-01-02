#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of SHARED_DEVICES (scripts/device.sh): one ROM for several models, and what it refuses.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
mkdir -p "$work/scripts"; cp -- "$ROOT/scripts/device.sh" "$work/scripts/"
fresh() { rm -rf "$work/devices" "$work/platforms"; cp -r -- "$ROOT/devices" "$ROOT/platforms" "$work/"; }
load() { bash -c 'source "$1/scripts/device.sh"; hyos_load_device "$2" && printf "%s\n" "$HYOS_DEV_SHARED_TABLE" && hyos_package_name' _ "$work" "$1" 2> "$work/err"; }
fresh
[[ $(load y2slte | cut -d'|' -f1,4) == $'y2slte|SM-G985F\ny2s|SM-G986B\nS20Plus' ]] || failed 'y2slte must serve both models'
[[ $(load y2s | cut -d'|' -f1,4) == $'y2s|SM-G986B\ny2s' ]] || failed 'y2s must serve only itself'
# Galaxy S20: x1slte serves x1s; both inherit y2s and repeat the keys they share.
[[ $(load x1slte | cut -d'|' -f1,4) == $'x1slte|SM-G980F\nx1s|SM-G981B\nS20' ]] || failed 'x1slte must serve both S20 models'
[[ $(load x1s | cut -d'|' -f1,4) == $'x1s|SM-G981B\nx1s' ]] || failed 'x1s must serve only itself'
sed -i 's/^FOD_POSITION=.*/FOD_POSITION=1,1/' "$work/devices/x1s/device.conf"
if load x1slte > /dev/null; then failed 'accepted: another fingerprint position in x1s'; fi
grep -q FOD_POSITION "$work/err" || failed 'unclear refusal: fingerprint position'
fresh
# What a device serves is never inherited.
printf 'SHARED_DEVICES=y2slte\nPACKAGE_NAME=Other\n' >> "$work/devices/y2s/device.conf"
sed -i '/^SHARED_DEVICES=/d; /^PACKAGE_NAME=/d' "$work/devices/y2slte/device.conf"
[[ $(load y2slte | cut -d'|' -f1,4) == $'y2slte|SM-G985F\ny2slte' ]] || failed 'SHARED_DEVICES inherited'
# Differences that would go into the images are refused, naming the key.
refuse() { if load y2slte > /dev/null; then failed "accepted: $1"; fi; grep -q "$2" "$work/err" || { cat "$work/err" >&2; failed "unclear refusal: $1"; }; }
fresh; printf 'ESIM_SLOT=1\n' >> "$work/devices/y2slte/device.conf"; refuse 'another eSIM slot' ESIM_SLOT
fresh; mkdir -p "$work/devices/y2slte/port/product/X"; refuse 'own module layer' 'devices/y2slte/port'
fresh; sed -i 's/^SHARED_DEVICES=.*/SHARED_DEVICES=nothere/' "$work/devices/y2slte/device.conf"; refuse 'unknown device' nothere
fresh; sed -i 's/^MODEL=.*/MODEL=G986B/' "$work/devices/y2slte/device.conf"; refuse 'same model' 'own MODEL'
fresh; sed -i 's/^PACKAGE_NAME=.*/PACKAGE_NAME=a b/' "$work/devices/y2slte/device.conf"; refuse 'bad package name' PACKAGE_NAME
echo 'test_shared_devices: ok'
