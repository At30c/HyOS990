#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests the real install of the graphics chain on the LineageOS vendor (scripts/graphics_build.sh
# install_lineage) in an isolated copy of the port: allocator V2 and mapper Stable-C over the
# vendor's own gralloc, the HIDL gralloc kept, contexts added once, reapplication, and a gralloc
# mismatch or a corrupted result refused.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
export HYOS_ROOT_DIR=$root LC_ALL=C
source "$root/scripts/dependencies.sh"
device=${1:-y2slte}
result="$HYOS_OUT_DIR/graphics/$device-lineage/current"
original="$HYOS_OUT_DIR/port/$device-lineage/fs"
module="$root/port/vendor/AIDL graphics"
[[ -f $result/GRALLOC && -d $original/vendor/lib64/hw ]] || {
    echo "Error: build the $device port and the graphics chain before this test (./build.sh $device --to patches)." >&2; exit 1; }
gralloc=$(< "$result/GRALLOC")
mkdir -p "$HYOS_OUT_DIR/tests"
work=$(mktemp -d "$HYOS_OUT_DIR/tests/graphics-install.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
# The -lineage suffix of the port directory selects the LineageOS install (lineage_base).
port="$work/$device-lineage"
vendor="$port/fs/vendor"
system="$port/fs/system/system"
mkdir -p "$vendor/lib64/hw" "$vendor/etc" "$system/etc" "$work/graphics"
cp -a -- "$original/vendor/etc/selinux" "$vendor/etc/"
cp -a -- "$original/system/system/etc/selinux" "$system/etc/"
cp -aL -- "$result" "$work/graphics/result"
ln -s result "$work/graphics/current"
# The vendor's own gralloc, as the LineageOS vendor ships it.
if [[ $gralloc == 4 ]]; then
    hidl=(android.hardware.graphics.mapper@4.0-impl.so android.hardware.graphics.allocator@4.0-impl.so)
else
    mapfile -t hidl < <(cd "$original/vendor/lib64/hw" && ls gralloc.universal*.so)
fi
for name in "${hidl[@]}"; do cp -p -- "$original/vendor/lib64/hw/$name" "$vendor/lib64/hw/"; done
# Start from a vendor without the chain: drop what the real install added to the copied contexts.
fc="$vendor/etc/selinux/vendor_file_contexts" sc="$vendor/etc/selinux/vendor_service_contexts"
awk 'NR == FNR { p[$1] = 1; next } !($1 in p)' "$module/file_contexts.txt" "$fc" > "$work/fc" && cat "$work/fc" > "$fc"
awk '$1 != "mapper/exynos990_compat" && $1 != "android.hardware.graphics.allocator.IAllocator/default"' "$sc" > "$work/sc" && cat "$work/sc" > "$sc"
cp -- "$fc" "$work/fc-before"; cp -- "$sc" "$work/sc-before"
cp -- "$vendor/etc/selinux/vendor_sepolicy.cil" "$work/cil-before"

run() {
    HYOS_MODULE_DIR="$module" bash "$root/scripts/graphics_build.sh" "$device" \
        --stage install --port-dir "$port" --output "$work/graphics"
}
run > "$work/install.log" 2>&1 || { cat -- "$work/install.log" >&2; exit 1; }
grep -q "installed over the LineageOS gralloc $gralloc" "$work/install.log"

# Files: the chain over gralloc 4 has no shared backend library.
files=(lib64/hw/mapper.exynos990_compat.so bin/hw/android.hardware.graphics.allocator-V2-service.exynos990
    etc/init/android.hardware.graphics.allocator-V2-service.exynos990.rc
    etc/vintf/manifest/android.hardware.graphics.allocator-exynos990.xml)
if [[ $gralloc == 4 ]]; then [[ ! -e $vendor/lib64/libexynos990_graphics_compat.so ]]
else files+=(lib64/libexynos990_graphics_compat.so); fi
for relpath in "${files[@]}"; do cmp -- "$result/vendor/$relpath" "$vendor/$relpath"; done
[[ $(stat -c %a "$vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990") == 755 ]]
for name in "${HYOS_GRAPHICS_RUNTIME_LIBRARIES[@]}"; do
    if [[ $name == android.hardware.graphics.composer3-* ]]; then [[ ! -e $vendor/lib64/$name ]]
    else cmp -- "$result/vendor/lib64/$name" "$vendor/lib64/$name"; fi
done
# The vendor keeps its HWC3: no Composer3 service, contract or shim.
[[ -z $(find "$vendor" \( -name '*composer3*' -o -name '*cxxshim*' -o -name '*allocator_trace*' \) ! -name 'android.hardware.graphics.composer3-*') ]]
for name in "${hidl[@]}"; do cmp -- "$original/vendor/lib64/hw/$name" "$vendor/lib64/hw/$name"; done
cmp -- "$work/cil-before" "$vendor/etc/selinux/vendor_sepolicy.cil"

# Contexts: exactly the module's lines for what was installed, once each.
expected_fc() {
    local path context
    while read -r path context; do
        [[ -n $path ]] || continue
        case $path in *composer3*|*cxxshim*|*graphics_allocator_trace*) continue ;; esac
        [[ $gralloc != 4 || $path != *libexynos990_graphics_compat* ]] || continue
        printf '%s %s\n' "$path" "$context"
    done < "$module/file_contexts.txt" | sort
}
expected_fc > "$work/fc-expected"
comm -13 <(sort "$work/fc-before") <(sort "$fc") > "$work/fc-added"
cmp -- "$work/fc-expected" "$work/fc-added"
[[ -z $(comm -23 <(sort "$work/fc-before") <(sort "$fc")) ]]
{
    echo 'mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0'
    # The allocator service gets a vendor context only when the platform does not label it.
    if ! awk '$1 == "android.hardware.graphics.allocator.IAllocator/default" { ok=1 } END { exit !ok }' "$system/etc/selinux/plat_service_contexts"; then
        echo 'android.hardware.graphics.allocator.IAllocator/default u:object_r:hal_graphics_allocator_service:s0'
    fi
} | sort > "$work/sc-expected"
comm -13 <(sort "$work/sc-before") <(sort "$sc") > "$work/sc-added"
cmp -- "$work/sc-expected" "$work/sc-added"

# The artifacts themselves: VINTF stability on the allocator, the Stable-C entry points on the mapper.
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin"
"$tc/llvm-readelf" --dyn-syms --wide "$vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990" > "$work/allocator-symbols"
grep -q 'AIBinder_markVintfStability' "$work/allocator-symbols"
"$tc/llvm-nm" -D "$vendor/lib64/hw/mapper.exynos990_compat.so" > "$work/mapper-symbols"
grep -q ' AIMapper_loadIMapper$' "$work/mapper-symbols"
grep -q ' ANDROID_HAL_STABLEC_VERSION$' "$work/mapper-symbols"
echo 'OK: allocator V2 and mapper Stable-C installed over the vendor gralloc, HIDL gralloc and sepolicy kept, contexts added once'

# Reapplication changes nothing.
cp -- "$fc" "$work/fc-first"; cp -- "$sc" "$work/sc-first"
run > "$work/install2.log" 2>&1 || { cat -- "$work/install2.log" >&2; exit 1; }
# A new run moves the allocator and mapper lines to the end of file_contexts (exact paths that never
# match the same file, so their order does not matter): the set of lines must not change.
cmp -- <(sort "$work/fc-first") <(sort "$fc"); cmp -- "$work/sc-first" "$sc"
for relpath in "${files[@]}"; do cmp -- "$result/vendor/$relpath" "$vendor/$relpath"; done
echo 'OK: reapplication'

# A vendor with the other gralloc is refused.
mkdir "$work/hidl-aside"
mv -- "${hidl[@]/#/$vendor/lib64/hw/}" "$work/hidl-aside/"
if [[ $gralloc == 4 ]]; then : > "$vendor/lib64/hw/gralloc.universal990.so"; other=1
else : > "$vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl.so"; : > "$vendor/lib64/hw/android.hardware.graphics.allocator@4.0-impl.so"; other=4; fi
if run > "$work/mismatch.log" 2>&1; then echo 'Error: a vendor with another gralloc was accepted.' >&2; exit 1; fi
grep -q "the chain was built for gralloc $gralloc, the vendor has gralloc $other" "$work/mismatch.log"
find "$vendor/lib64/hw" -maxdepth 1 -type f -empty -delete
mv -- "$work/hidl-aside/"* "$vendor/lib64/hw/"
echo 'OK: gralloc mismatch refused'

# A corrupted result is refused before anything is copied.
printf 'corrupted\n' >> "$work/graphics/result/vendor/lib64/hw/mapper.exynos990_compat.so"
if run > "$work/error.log" 2>&1; then echo 'Error: a corrupted result was accepted.' >&2; exit 1; fi
cmp -- "$result/vendor/lib64/hw/mapper.exynos990_compat.so" "$vendor/lib64/hw/mapper.exynos990_compat.so"
echo 'OK: corrupted result refused'
echo "Graphics: real install on the LineageOS vendor (gralloc $gralloc) of $device passed."
