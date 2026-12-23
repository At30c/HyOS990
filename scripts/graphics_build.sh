#!/usr/bin/env bash
# HyOS990: graphics chain by At30c, GPL-3.0-or-later.
# Adapted from the build*.sh of modules/exynos990/graphics_aidl; AOSP sources
# keep Apache-2.0. No original UN1CA script is run.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2s jobs=4 port='' out_dir='' build_stage=all install=false
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --install) install=true; shift ;;
        --port-dir|--output|--jobs|--stage)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; --stage) build_stage=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/graphics_build.sh [DEVICE] [--jobs N] [--stage all|install] [--install] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ && $build_stage =~ ^(all|install)$ ]] || exit 2
hyos_check_dependencies graphics build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/graphics/$device}")
sources="$root/modules/exynos990/graphics_aidl"
binder="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0/frameworks/native/libs/binder/ndk"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_GRAPHICS_API"
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* && $out_dir != "$sources" && $out_dir != "$sources/"* ]] || exit 2
mkdir -p "$out_dir/logs"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: graphics build in progress.' >&2; exit 1; }
# LineageOS 24.0 vendor base (build.sh --vendor-base lineage): the vendor keeps its own HWC3, so
# only the allocator V2 + mapper Stable-C part of the chain is installed, over its gralloc1.
lineage_base() {
    if [[ ${HYOS_VENDOR_BASE:-} == lineage || $port == *-lineage ]]; then echo true; else echo false; fi
}
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 35 "$out_dir/logs/$name.log" >&2; return 1; fi
}
# The vendor's gralloc: 1 for the LineageOS gralloc1 module (gralloc.universal990,
# gralloc.universal9611), 4 for Arm's HIDL allocator and mapper 4.0 (the Exynos 990 nightlies since
# the 28-29/11/2026 device commits), 0 for neither.
vendor_gralloc() {
    local v="$port/fs/vendor/lib64/hw"
    if compgen -G "$v/gralloc.universal*.so" > /dev/null; then echo 1
    elif [[ -f $v/android.hardware.graphics.mapper@4.0-impl.so && -f $v/android.hardware.graphics.allocator@4.0-impl.so ]]; then echo 4
    else echo 0; fi
}
# fetch_sparse ROOT PATH URL COMMIT DIR...: a pinned partial checkout (as scripts/bootctl_build.sh).
fetch_sparse() (
    root_dir=$1 path=$2 url=$3 commit=$4; shift 4
    dest="$root_dir/$path"
    if [[ -d $dest/.git ]]; then
        [[ $(git -C "$dest" rev-parse HEAD) == "$commit" && $(git -C "$dest" remote get-url origin) == "$url" &&
           -z $(git -C "$dest" status --porcelain --untracked-files=all) ]] || {
            echo "Error: $dest diverges from the pinned commit; remove it to fetch again." >&2; exit 1
        }
        git -C "$dest" sparse-checkout set -- "$@"
        exit 0
    fi
    temporary="$dest.tmp.$$"
    rm -rf -- "$temporary"; mkdir -p "$temporary"
    git -C "$temporary" init -q
    git -C "$temporary" remote add origin "$url"
    git -C "$temporary" config remote.origin.promisor true
    git -C "$temporary" config remote.origin.partialclonefilter blob:none
    git -C "$temporary" fetch -q --depth=1 --filter=blob:none origin "$commit"
    git -C "$temporary" sparse-checkout init --cone
    git -C "$temporary" sparse-checkout set -- "$@"
    git -C "$temporary" checkout -q --detach "$commit"
    mkdir -p "${dest%/*}"; mv -- "$temporary" "$dest"
)
# The allocator and the mapper over gralloc 4 (src/gralloc4, 23/12/2026): the pinned .hal files,
# their C++ headers from the audio build's hidl-gen, the host test of the mapper and the allocator
# requests, then the ARM64 build with the platform C++ ABI against the port's vendor libraries.
# Called from the build stage with its variables.
build_gralloc4() {
    local hidl_src="$HYOS_TOOLS_DIR/graphics-hidl/src" base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
    local project path url commit dirs package generator='' g name link="$out_dir/link-input-gralloc4"
    mkdir -p "$hidl_src"
    exec 7> "$hidl_src/.sources.lock"
    flock 7
    for project in "${HYOS_GRAPHICS4_SOURCE_PROJECTS[@]}"; do
        IFS='|' read -r path url commit dirs <<< "$project"
        read -ra dirs <<< "$dirs"
        step "fetch-hidl-${path//\//_}" fetch_sparse "$hidl_src" "$path" "$url" "$commit" "${dirs[@]}"
    done
    exec 7>&-
    [[ -f $hidl_src/hardware/interfaces/graphics/mapper/4.0/IMapper.hal &&
       -f $hidl_src/hardware/interfaces/graphics/allocator/4.0/IAllocator.hal ]] || {
        echo 'Error: gralloc 4.0 .hal files missing.' >&2; return 1;
    }
    for g in "$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen" "$HYOS_OUT_DIR"/audio/*/host-clang/hidl-gen; do
        [[ -x $g ]] && { generator=$g; break; }
    done
    if [[ -z $generator ]]; then
        step hidl-gen-host bash "$root/scripts/audio_build.sh" "$device" --stage host --jobs "$jobs"
        generator="$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen"
    fi
    [[ -x $generator ]] || { echo 'Error: hidl-gen missing.' >&2; return 1; }
    rm -rf -- "$out_dir/generated/hidl"; mkdir -p "$out_dir/generated/hidl"
    for package in android.hidl.base@1.0 android.hidl.manager@1.0 android.hardware.graphics.common@1.0 \
        android.hardware.graphics.common@1.1 android.hardware.graphics.common@1.2 \
        android.hardware.graphics.mapper@4.0 android.hardware.graphics.allocator@4.0; do
        step "hidl-${package//@/_}" "$generator" -Lc++-headers -o "$out_dir/generated/hidl" \
            -r "android.hardware:$hidl_src/hardware/interfaces" \
            -r "android.hidl:$base/system/libhidl/transport" "$package"
    done
    step gralloc4-test-build clang++ -std=c++20 -O1 -Wall -Wextra -Werror -I "$sources/tests/host" \
        -I "$sources/include" -I "$sources/src" "$sources/tests/gralloc4_test.cpp" \
        "$sources/src/gralloc4/mapper4.cpp" -o "$out_dir/gralloc4_test"
    step gralloc4-test "$out_dir/gralloc4_test"
    rm -rf -- "$link"; mkdir -p "$link"
    for name in libhidlbase.so libutils.so libcutils.so libc++.so; do
        cp -L -- "$port/fs/vendor/lib64/$name" "$link/" || { echo "Error: vendor library missing: $name" >&2; return 1; }
    done
    for name in liblog.so libbinder_ndk.so; do
        cp -L -- "$system/$name" "$link/" || { echo "Error: base library missing: $name" >&2; return 1; }
    done
    sha256sum "$link"/*.so > "$out_dir/logs/gralloc4-libs.sha256"
    step configure-gralloc4 cmake -S "$root/configs/graphics/gralloc4" -B "$out_dir/arm64-gralloc4" -G Ninja \
        -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
        -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
        -DCMAKE_C_COMPILER="$tc/bin/aarch64-linux-android$HYOS_GRAPHICS_API-clang" \
        -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_GRAPHICS_API-clang++" \
        -DGRAPHICS_SOURCE_DIR="$sources" -DBINDER_SOURCE_DIR="$binder" \
        -DGRAPHICS_GENERATED_DIR="$out_dir/generated" -DHIDL_GENERATED_DIR="$out_dir/generated/hidl" \
        -DHIDL_BASE_DIR="$base" -DGRAPHICS4_LINK_DIR="$link"
    step build-gralloc4 cmake --build "$out_dir/arm64-gralloc4" -j "$jobs"
}
install_graphics() (
    result="$out_dir/current"
    vendor="$port/fs/vendor"
    system="$port/fs/system/system"
    [[ -d $system ]] || system="$port/fs/system"
    (cd "$result" && sha256sum -c SHA256SUMS >/dev/null)
    [[ -f $result/NOTICE && -f $result/NOTICE.toolchain && -f $result/ORIGEM.txt ]] || {
        echo 'Error: result origin or licenses missing.' >&2; exit 1;
    }
    if [[ $(lineage_base) == true ]]; then install_lineage; exit; fi
    [[ -f $vendor/lib64/libGrallocMapperCamera.so && -f $vendor/etc/init/android.hardware.graphics.allocator@2.0-service.rc ]] || {
        echo 'Error: camera HIDL mapper/allocator missing; integration aborted.' >&2; exit 1;
    }
    for type in hal_graphics_allocator_default_exec hal_graphics_composer_default_exec; do
        grep -Fq "(type $type)" "$vendor/etc/selinux/vendor_sepolicy.cil" || {
            echo "Error: SELinux type missing: $type" >&2; exit 1;
        }
    done
    for type in same_process_hal_file hal_graphics_mapper_service; do
        grep -Fq "(type $type)" "$system/etc/selinux/plat_sepolicy.cil" || {
            echo "Error: SELinux type missing: $type" >&2; exit 1;
        }
    done
    for relpath in "${HYOS_GRAPHICS_ARTIFACTS[@]}"; do
        header=$("$tc/bin/llvm-readelf" -h "$result/vendor/$relpath")
        [[ $header == *ELF64* && $header == *AArch64* ]] || exit 1
    done
    # Keeps the camera endpoint; only the HIDL Composer stops starting.
    cp -a -- "$result/vendor/." "$vendor/"
    chmod 0755 "$vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990" \
        "$vendor/bin/hw/android.hardware.graphics.composer3-service.exynos990" "$vendor/bin/graphics_allocator_trace"
    fc="$vendor/etc/selinux/vendor_file_contexts"
    while read -r path context; do
        [[ -n $path ]] || continue
        tmp=$(mktemp "$out_dir/context.XXXXXX")
        K="$path" awk '$1 != ENVIRON["K"]' "$fc" > "$tmp"
        printf '%s %s\n' "$path" "$context" >> "$tmp"
        cat "$tmp" > "$fc"; rm -- "$tmp"
    done < "$root/port/vendor/AIDL graphics/file_contexts.txt"
    contexts="$vendor/etc/selinux/vendor_service_contexts"
    touch "$contexts"
    sed -i '/^[[:space:]]*mapper\/exynos990_compat[[:space:]]/d' "$system/etc/selinux/plat_service_contexts"
    for item in 'mapper/exynos990_compat hal_graphics_mapper_service' \
        'android.hardware.graphics.allocator.IAllocator/default hal_graphics_allocator_service' \
        'android.hardware.graphics.composer3.IComposer/default hal_graphics_composer_service'; do
        read -r name type <<< "$item"
        if [[ $name == mapper/* ]] || ! awk -v n="$name" '$1 == n { ok=1 } END { exit !ok }' "$system/etc/selinux/plat_service_contexts"; then
            if ! awk -v n="$name" '$1 == n { ok=1 } END { exit !ok }' "$contexts"; then
                printf '%s u:object_r:%s:s0\n' "$name" "$type" >> "$contexts"
            fi
        fi
    done
    mkdir -p "$vendor/etc/graphics-aidl"
    # ORIGEM.txt and FONTES.sha256 keep their names: already published results carry them.
    cp -- "$result/ORIGEM.txt" "$result/SHA256SUMS" "$result/NOTICE" \
        "$result/NOTICE.toolchain" "$result/FONTES.sha256" "$vendor/etc/graphics-aidl/"
    echo 'AIDL graphics chain installed; camera HIDL allocator preserved and HIDL Composer disabled.'
)
# Allocator V2 + mapper Stable-C over the LineageOS gralloc1 (gralloc.universal990, gralloc.universal9611). The LineageOS
# HWC3 stays the composer and the HIDL allocator 2.0 stays registered; the Composer V5 service, its
# contract and the HIDL Composer override are not installed, and vendor libraries already present
# are never replaced. Called from install_graphics with its variables.
install_lineage() {
    local relpath name type path context tmp fc contexts manifest built=1
    local files=(lib64/libexynos990_graphics_compat.so lib64/hw/mapper.exynos990_compat.so
        bin/hw/android.hardware.graphics.allocator-V2-service.exynos990
        etc/init/android.hardware.graphics.allocator-V2-service.exynos990.rc)
    [[ ! -f $result/GRALLOC ]] || built=$(< "$result/GRALLOC")
    [[ $built == "$(vendor_gralloc)" ]] || {
        echo "Error: the chain was built for gralloc $built, the vendor has gralloc $(vendor_gralloc)." >&2; exit 1;
    }
    # Over gralloc 4 the mapper and the allocator load Arm's HIDL libraries: no shared backend library.
    [[ $built != 4 ]] || files=("${files[@]:1}")
    grep -Fq "(type hal_graphics_allocator_default_exec)" "$vendor/etc/selinux/vendor_sepolicy.cil" || {
        echo 'Error: SELinux type missing: hal_graphics_allocator_default_exec' >&2; exit 1;
    }
    for relpath in "${files[@]}"; do
        mkdir -p -- "$vendor/${relpath%/*}"
        cp -p -- "$result/vendor/$relpath" "$vendor/$relpath"
    done
    chmod 0755 "$vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990"
    local -A installed=()
    for name in "${HYOS_GRAPHICS_RUNTIME_LIBRARIES[@]}"; do
        [[ $name == android.hardware.graphics.composer3-* || -e $vendor/lib64/$name ]] && continue
        cp -p -- "$result/vendor/lib64/$name" "$vendor/lib64/$name"
        installed[$name]=1
    done
    manifest="$vendor/etc/vintf/manifest/android.hardware.graphics.allocator-exynos990.xml"
    mkdir -p -- "${manifest%/*}"
    cp -- "$result/vendor/etc/vintf/manifest/android.hardware.graphics.allocator-exynos990.xml" "$manifest"
    fc="$vendor/etc/selinux/vendor_file_contexts"
    while read -r path context; do
        [[ -n $path ]] || continue
        case $path in *composer3*|*cxxshim*|*graphics_allocator_trace*) continue ;; esac
        [[ $built != 4 || $path != *libexynos990_graphics_compat* ]] || continue
        # Vendor libraries that were already there keep their own context. The runtime libraries
        # are same_process_hal_file in file_contexts.txt: as vendor_file the LineageOS
        # graphics.common-V7 was hidden from the sphal namespace and Vulkan failed (27/11/2026).
        if [[ $path == */lib64/android\\.hardware\\.* ]]; then
            name=${path##*/}; name=${name//\\/}
            [[ -n ${installed[$name]:-} ]] || continue
        fi
        tmp=$(mktemp "$out_dir/context.XXXXXX")
        K="$path" awk '$1 != ENVIRON["K"]' "$fc" > "$tmp"
        printf '%s %s\n' "$path" "$context" >> "$tmp"
        cat "$tmp" > "$fc"; rm -- "$tmp"
    done < "$root/port/vendor/AIDL graphics/file_contexts.txt"
    contexts="$vendor/etc/selinux/vendor_service_contexts"
    touch "$contexts"
    for item in 'mapper/exynos990_compat hal_graphics_mapper_service' \
        'android.hardware.graphics.allocator.IAllocator/default hal_graphics_allocator_service'; do
        read -r name type <<< "$item"
        if [[ $name == mapper/* ]] || ! awk -v n="$name" '$1 == n { ok=1 } END { exit !ok }' "$system/etc/selinux/plat_service_contexts"; then
            awk -v n="$name" '$1 == n { ok=1 } END { exit !ok }' "$contexts" || printf '%s u:object_r:%s:s0\n' "$name" "$type" >> "$contexts"
        fi
    done
    mkdir -p "$vendor/etc/graphics-aidl"
    cp -- "$result/ORIGEM.txt" "$result/SHA256SUMS" "$result/NOTICE" \
        "$result/NOTICE.toolchain" "$result/FONTES.sha256" "$vendor/etc/graphics-aidl/"
    echo "AIDL allocator V2 + mapper Stable-C installed over the LineageOS gralloc $built; HWC3 and HIDL allocator kept."
}
audit_symbols() (
    result=$1
    vndk=''
    for prop in "$port/fs/vendor/default.prop" "$port/fs/vendor/build.prop" "$port/fs/vendor/etc/build.prop"; do
        [[ -f $prop ]] || continue
        while IFS='=' read -r key value; do
            [[ $key != ro.vndk.version ]] || vndk=$value
        done < "$prop"
    done
    # LineageOS 24.0 vendor base: no VNDK, the artifacts resolve against the vendor itself.
    apexes=("$port/fs/system/system/apex/com.android.runtime.apex")
    if [[ $vndk =~ ^[0-9]+$ ]]; then apexes=("$port/fs/system_ext/apex/com.android.vndk.v$vndk.apex" "${apexes[@]}")
    elif [[ $(lineage_base) == true ]]; then vndklib="$port/fs/vendor/lib64"
    else echo 'Error: ro.vndk.version missing/invalid.' >&2; exit 1; fi
    for apex in "${apexes[@]}"; do
        [[ -f $apex ]] || { echo "Error: runtime APEX missing: $apex" >&2; exit 1; }
        hash=$(sha256sum < "$apex"); hash=${hash%% *}
        dest="$out_dir/runtime/$hash"
        # "pronto" (ready) marks completed extractions/generations; name kept for existing outputs.
        if [[ ! -f $dest/pronto ]]; then
            mkdir -p "$dest/fs"
            unzip -p "$apex" apex_payload.img > "$dest/payload.img"
            magic=$(od -An -tx4 -j1024 -N4 "$dest/payload.img")
            if [[ $magic == *e0f5e1e2* ]]; then
                fsck.erofs --extract="$dest/fs" --no-preserve "$dest/payload.img" > "$out_dir/logs/apex-$hash.log" 2>&1
            else
                debugfs -R "rdump /lib64 \"$dest/fs\"" "$dest/payload.img" > "$out_dir/logs/apex-$hash.log" 2>&1
            fi
            [[ -d $dest/fs/lib64 ]] || { echo 'Error: ARM64 runtime not extracted.' >&2; exit 1; }
            rm -- "$dest/payload.img"
            printf '%s\n' "$hash" > "$dest/pronto"
        fi
        if [[ $apex == *com.android.runtime.apex ]]; then bionic="$dest/fs/lib64/bionic"
        else vndklib="$dest/fs/lib64"; fi
    done
    mapfile -d '' -t elfs < <(find "$result/vendor" -type f \( -name '*.so' -o -path '*/bin/hw/*' \) -print0)
    libraries=("${elfs[@]}")
    for file in "${elfs[@]}"; do
        while IFS= read -r name; do
            found=''
            for dir in "$result/vendor/lib64" "$port/fs/vendor/lib64" "$port/fs/vendor/lib64/vndk" "$vndklib" "$system" "$bionic"; do
                [[ -f $dir/$name ]] || continue
                found="$dir/$name"; break
            done
            [[ -n $found ]] || { echo "Error: unresolved DT_NEEDED: $name" >&2; exit 1; }
            libraries+=("$found")
        done < <("$tc/bin/llvm-readelf" -d "$file" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
    done
    "$tc/bin/llvm-readelf" --dyn-syms --wide "${libraries[@]}" | \
        awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | LC_ALL=C sort -u > "$out_dir/logs/symbols-available.txt"
    "$tc/bin/llvm-readelf" --dyn-syms --wide "${elfs[@]}" | \
        awk '$7 == "UND" && $5 == "GLOBAL" { sub(/@.*/, "", $8); print $8 }' | LC_ALL=C sort -u > "$out_dir/logs/symbols-required.txt"
    LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" > "$out_dir/logs/symbols-missing.txt"
    if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
        echo 'Error: external symbols not found in the selected runtimes:' >&2
        cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
    fi
    echo 'Strong symbols of the artifacts checked statically; namespaces require testing on the device.'
)
if [[ $build_stage != install ]]; then
    [[ -f $binder/include_cpp/android/binder_interface_utils.h ]] || {
        echo 'Error: prepare the Binder headers with scripts/audio_sources.sh deps.' >&2; exit 1;
    }
    exec 8> "${binder%/frameworks/native/libs/binder/ndk}/.sources.lock"
    flock -s -n 8 || { echo 'Error: Binder headers are being updated.' >&2; exit 1; }
    step check-sources bash "$root/scripts/audio_sources.sh" check
    system="$port/fs/system/system/lib64"
    [[ -d $system ]] || system="$port/fs/system/lib64"
    mkdir -p "$out_dir/link-input"
    inputs=()
    for name in "${HYOS_GRAPHICS_LINK_LIBRARIES[@]}" "${HYOS_GRAPHICS_RUNTIME_LIBRARIES[@]}"; do
        [[ -f $system/$name ]] || { echo "Error: base library missing: $name" >&2; exit 1; }
        cp -p -- "$system/$name" "$out_dir/link-input/$name"
        inputs+=("$system/$name")
    done
    sha256sum "${inputs[@]}" > "$out_dir/logs/system-libs.sha256"
    for group in allocator composer; do
        aidl_dir="$sources/aidl"; version=2
        [[ $group != composer ]] || { aidl_dir="$sources/composer/aidl"; version=5; }
        mkdir -p "$out_dir/generated/$group/"{include,src}
        mapfile -d '' -t files < <(find "$aidl_dir" -name '*.aidl' -type f -print0 | sort -z)
        flags=(--hash="$HYOS_GRAPHICS_ALLOCATOR_HASH")
        [[ $group != composer ]] || flags=(--hash="$HYOS_GRAPHICS_COMPOSER_HASH")
        identity=$({
            printf '%s\n' "$version" "$HYOS_GRAPHICS_API" "$HYOS_AUDIO_AIDL_VERSION" "${flags[@]}"
            sha256sum "${files[@]}"
        } | sha256sum)
        marker="$out_dir/generated/$group/pronto"
        mapfile -d '' -t generated_files < <(find "$out_dir/generated/$group/src" -name '*.cpp' -type f -print0)
        if [[ ! -f $marker || $(< "$marker") != "$identity" || ${#generated_files[@]} != ${#files[@]} ]]; then
            rm -rf -- "$out_dir/generated/$group/include" "$out_dir/generated/$group/src"
            mkdir -p "$out_dir/generated/$group/"{include,src}
            step "generate-$group" android-aidl --lang=ndk --structured --stability=vintf \
                --version="$version" --min_sdk_version="$HYOS_GRAPHICS_API" "${flags[@]}" -I "$aidl_dir" \
                -h "$out_dir/generated/$group/include" -o "$out_dir/generated/$group/src" "${files[@]}"
            printf '%s\n' "$identity" > "$marker"
        fi
    done
    step configure cmake -S "$root/configs/graphics" -B "$objects" -G Ninja \
        -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
        -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
        -DCMAKE_C_COMPILER="$tc/bin/aarch64-linux-android$HYOS_GRAPHICS_API-clang" \
        -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_GRAPHICS_API-clang++" \
        -DGRAPHICS_SOURCE_DIR="$sources" -DBINDER_SOURCE_DIR="$binder" \
        -DGRAPHICS_GENERATED_DIR="$out_dir/generated" -DGRAPHICS_LINK_DIR="$out_dir/link-input"
    step build cmake --build "$objects" -j "$jobs"
    flavor=$(vendor_gralloc)
    [[ $flavor != 4 ]] || build_gralloc4
    published=$(mktemp -d "$out_dir/result.XXXXXX")
    publish_artifact() {
        local file=$1 relpath=$2 header dynamic
        header=$("$tc/bin/llvm-readelf" -h "$file")
        [[ $header == *ELF64* && $header == *AArch64* ]] || exit 1
        dynamic=$("$tc/bin/llvm-readelf" -d "$file")
        [[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
            echo "Error: shared NDK runtime or improper search path: $file" >&2; exit 1;
        }
        mkdir -p "$published/vendor/${relpath%/*}"
        cp -- "$file" "$published/vendor/$relpath"
    }
    for relpath in "${HYOS_GRAPHICS_ARTIFACTS[@]}"; do publish_artifact "$objects/${relpath##*/}" "$relpath"; done
    if [[ $flavor == 4 ]]; then
        # Over gralloc 4 the allocator and the mapper are the HIDL-backed ones (src/gralloc4).
        for relpath in "${HYOS_GRAPHICS4_ARTIFACTS[@]}"; do
            publish_artifact "$out_dir/arm64-gralloc4/${relpath##*/}" "$relpath"
        done
        printf '4\n' > "$published/GRALLOC"
        mkdir -p "$published/test"
        cp -- "$out_dir/arm64-gralloc4/hyos_gralloc4_check" "$published/test/"
        cp -- "$HYOS_TOOLS_DIR/graphics-hidl/src/hardware/interfaces/NOTICE" "$published/NOTICE-hardware-interfaces"
        cp -- "$out_dir/logs/gralloc4-libs.sha256" "$published/LINK-INPUTS-gralloc4.sha256"
    fi
    for name in "${HYOS_GRAPHICS_RUNTIME_LIBRARIES[@]}"; do cp -- "$system/$name" "$published/vendor/lib64/$name"; done
    patchelf --add-needed libcomposer3_cxxshim.so "$published/vendor/lib64/android.hardware.graphics.composer3-V5-ndk.so"
    cp -a -- "$sources/vendor/." "$published/vendor/"
    audit_symbols "$published"
    printf 'Graphics chain by At30c, GPL-3.0-or-later; AOSP interfaces/headers Apache-2.0.\nOrigin: modules/exynos990/README.md.\n' > "$published/ORIGEM.txt"
    if [[ $flavor == 4 ]]; then
        IFS='|' read -r _ hidl_url hidl_commit _ <<< "${HYOS_GRAPHICS4_SOURCE_PROJECTS[0]}"
        printf '%s\n' "Variant: gralloc 4 (src/gralloc4): AIDL allocator V2 and Stable-C mapper over Arm's HIDL gralloc 4.0 of the vendor." \
            "HIDL headers generated from $hidl_url at $hidl_commit (Apache-2.0, NOTICE-hardware-interfaces)." \
            >> "$published/ORIGEM.txt"
    fi
    cp -- "$sources/README.md" "$published/MODULE-README.md"
    cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
    (cd "$sources" && find src include aidl composer vendor tests -type f -print0 | sort -z | xargs -0 sha256sum) > "$published/FONTES.sha256"
    {
        sha256sum "$root/scripts/graphics_build.sh" "$root/scripts/dependencies.sh" "$root/configs/graphics/CMakeLists.txt" \
            "$root/configs/graphics/gralloc4/CMakeLists.txt"
        find "$sources/src" "$sources/include" "$sources/aidl" "$sources/composer" "$sources/vendor" "$sources/tests" \
            "$binder/include_cpp" "$binder/include_ndk" "$binder/include_platform" -type f -print0 | sort -z | xargs -0 sha256sum
    } > "$published/BUILD-INPUTS.sha256"
    cp -- "$out_dir/logs/system-libs.sha256" "$published/LINK-INPUTS.sha256"
    (cd "$published" && find vendor -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
    ln -sfn -- "${published##*/}" "$out_dir/current"
    printf 'Graphics chain built: %s\n' "$published"
fi
if [[ $install == true || $build_stage == install ]]; then
    if [[ ${HYOS_MODULE_DIR:-} == "$root/port/vendor/AIDL graphics" ]]; then
        install_graphics
    else
        exec 9>&-
        HYOS_GRAPHICS_OUTPUT_DIR="$out_dir" bash "$root/scripts/port.sh" patches --device "$device" \
            --output "$port" --redo 'vendor/AIDL graphics'
    fi
fi
