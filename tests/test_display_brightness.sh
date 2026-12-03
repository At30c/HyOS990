#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
arrays="$work/arrays.xml"
mkdir -p "$work/product/etc/displayconfig" "$work/build"
{
    printf '<resources>\n<integer-array name="config_screenBrightnessBacklight">\n'
    for (( i=0; i<272; i++ )); do
        # 272 strictly increasing values, ending exactly at 486.
        value=$(( i * 486 / 271 ))
        (( i == 0 )) || (( value > previous )) || value=$(( previous + 1 ))
        (( i == 271 )) && value=486
        printf '<item>%d</item>\n' "$value"
        previous=$value
    done
    printf '</integer-array>\n<array name="config_screenBrightnessNits">\n'
    for (( i=0; i<272; i++ )); do
        if (( i == 0 )); then value=2
        elif (( i == 271 )); then value=800
        else value=$(( 2 + i * 797 / 271 ))
        fi
        printf '<item>%d</item>\n' "$value"
    done
    printf '</array>\n</resources>\n'
} > "$arrays"

run() {
    HYOS_PARTITION_DIR="$work/product" HYOS_PORT_DIR="$work" \
        HYOS_BUILD_DIR="$work/build" HYOS_DEVICE=y2slte \
        HYOS_BRIGHTNESS_ARRAYS="$arrays" \
        HYOS_MODULE_DIR="$ROOT/devices/y2s/port/product/Samsung brightness compatibility" \
        bash "$ROOT/devices/y2s/port/product/Samsung brightness compatibility/apply.sh"
}

run
target="$work/product/etc/displayconfig/display_id_0.xml"
[[ $(grep -c '<point>' "$target") -eq 272 ]]
grep -q '<value>0\.000366256</value><nits>2</nits>' "$target"
grep -q '<value>1\.0</value><nits>800</nits>' "$target"
hash_before=$(sha256sum < "$target")
run
[[ $(sha256sum < "$target") == "$hash_before" ]]

cat > "$target" <<'EOF_OLD'
<displayConfiguration>
    <screenBrightnessMap><point><value>1.0</value><nits>3500.0</nits></point></screenBrightnessMap>
    <highBrightnessMode><transitionPoint>0.374862654</transitionPoint></highBrightnessMode>
    <densityMapping><density><height>2608</height><width>1200</width></density></densityMapping>
</displayConfiguration>
EOF_OLD
run
[[ $(grep -c '<point>' "$target") -eq 272 ]]
grep -q '<value>1\.0</value><nits>800</nits>' "$target"

printf '<displayConfiguration/>\n' > "$target"
if run > "$work/error.log" 2>&1; then
    echo 'Error: a diverging configuration was overwritten.' >&2
    exit 1
fi
grep -q 'will not be overwritten' "$work/error.log"
echo 'Brightness: 272-point Samsung curve, migration, reapplication and refusal passed.'
