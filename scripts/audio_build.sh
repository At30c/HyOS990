#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: builds the AOSP/LineageOS audio HAL, preserving sources and authorship.
# Does not run Android binaries on the host; optional installation only into the local port.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
install_audio() (
    vendor="$port/fs/vendor"
    result=${1:?Provide the audio build result directory}
    [[ $device == y2s || $device == y2slte ]] || exit 2
    tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"
    [[ -x $tc ]] || { echo 'Error: audio NDK missing.' >&2; exit 1; }
    (cd "$result" && sha256sum -c SHA256SUMS >/dev/null)
    # The exact link inputs must also remain intact.
    sha256sum -c "$result/LINK-INPUTS.sha256" >/dev/null
    [[ -f $result/NOTICE-AOSP && -f $result/ORIGEM.txt ]] || {
        echo 'Error: result origin or license missing.' >&2; exit 1;
    }
    stage=$(mktemp -d "$out_dir/audio-install.XXXXXX")
    trap 'rm -rf -- "$stage"' EXIT
    mkdir -p "$stage/vendor"
    declare -a search=() queue=()
    declare -A seen=() exact_input=()
    while read -r hash path; do
        [[ -f $path ]] || exit 1
        search+=("${path%/*}")
        name=${path##*/}
        if [[ -n ${exact_input[$name]+x} && ${exact_input[$name]} != "$path" ]]; then
            echo "Error: LINK-INPUTS has two origins for $name." >&2
            exit 1
        fi
        exact_input[$name]=$path
    done < "$result/LINK-INPUTS.sha256"
    for relpath in "${HYOS_AUDIO_BUILD_ARTIFACTS[@]}"; do
        [[ -f $result/$relpath ]] || { echo "Error: artifact missing: $relpath" >&2; exit 1; }
        mkdir -p "$stage/${relpath%/*}"
        cp -- "$result/$relpath" "$stage/$relpath"
        queue+=("$stage/$relpath")
    done
    # Closes DT_NEEDED within the vendor namespace itself. Bionic comes from the runtime APEX.
    for ((i=0; i<${#queue[@]}; i++)); do
        file=${queue[i]}
        header=$("$tc" -h "$file")
        [[ $header == *ELF32* && $header == *ARM* ]] || { echo "Error: library is not ARM32: $file" >&2; exit 1; }
        while IFS= read -r name; do
            [[ -z ${seen[$name]+x} ]] || continue
            seen[$name]=1
            [[ $name != libbinder_ndk.so ]] || {
                echo "Error: the HIDL closure cannot include libbinder_ndk.so (from $file)." >&2; exit 1;
            }
            case $name in libc.so|libm.so|libdl.so|libdl_android.so) continue ;; esac
            origin=''
            if [[ -f $stage/vendor/lib/$name ]]; then
                origin="$stage/vendor/lib/$name"
            elif [[ -n ${exact_input[$name]+x} ]]; then
                # The library used to link the result takes precedence over
                # leftovers in vendor/lib. This avoids mixing a recent Android ABI
                # with old Samsung/VNDK blobs that use the same SONAME.
                origin=${exact_input[$name]}
            else
                for dir in "$vendor/lib" "$vendor/lib/vndk" "${search[@]}"; do
                    if [[ -f $dir/$name ]]; then origin="$dir/$name"; break; fi
                done
            fi
            [[ -n $origin ]] || { echo "Error: unresolved ARM32 dependency: $name (from $file)" >&2; exit 1; }
            if [[ $origin != "$stage/"* && $origin != "$vendor/lib/"* ]]; then
                cp -L -- "$origin" "$stage/vendor/lib/$name"
                origin="$stage/vendor/lib/$name"
            fi
            queue+=("$origin")
        done < <("$tc" -d "$file" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
    done
    manifest="$vendor/etc/vintf/manifest.xml"
    [[ -f $manifest && -f $vendor/etc/init/android.hardware.audio.service.rc ]] || {
        echo 'Error: Samsung audio manifest or service missing.' >&2; exit 1;
    }
    awk '
     /<hal[ >]/ { block=$0 ORS; inside=1; next }
     inside { block=block $0 ORS; if ($0 ~ /<\/hal>/) {
       if (block ~ /<name>android.hardware.audio(\.effect)?<\/name>/) {
         gsub(/<version>5\.0<\/version>/,"<version>6.0</version>",block)
         gsub(/@5\.0::/,"@6.0::",block)
       }
       printf "%s",block; inside=0
     } next }
     { print }
     END { if (inside) exit 1 }
    ' "$manifest" > "$stage/manifest.xml"
    for interface in IDevicesFactory IEffectsFactory; do
        grep -q "@6.0::$interface/default" "$stage/manifest.xml" || {
            echo "Error: unrecognized audio declaration: $interface" >&2; exit 1;
        }
    done
    # The name and domain already exist in the Samsung policy: no new global permissions.
    cil="$vendor/etc/selinux/vendor_sepolicy.cil"
    grep -q '(type hal_audio_default)' "$cil"
    grep -q '(type hal_audio_default_exec)' "$cil"
    fc="$vendor/etc/selinux/vendor_file_contexts"
    grep -q 'hal_audio_default_exec:s0' "$fc"
    (cd "$stage/vendor" && find . -type f -print0 | sort -z | xargs -0 sha256sum > "$stage/RUNTIME-SHA256SUMS")
    # Removes only dependencies that this module installed earlier, that no longer
    # belong to the current closure and that are still byte-for-byte intact.
    # This removes the leftover libbinder_ndk without deleting files from other origins.
    old="$vendor/etc/audio-lineage/RUNTIME-SHA256SUMS"
    if [[ -f $old ]]; then
        while read -r hash relpath; do
            relpath=${relpath#./}
            [[ -n $relpath && $relpath != /* && $relpath != *../* ]] || {
                echo "Error: invalid path in the old audio manifest: $relpath" >&2; exit 1;
            }
            target="$vendor/$relpath"
            [[ ! -e $target || -f $stage/vendor/$relpath ]] && continue
            current_hash=$(sha256sum < "$target"); current_hash=${current_hash%% *}
            [[ $current_hash == "$hash" ]] || {
                echo "Error: old audio dependency was changed outside the module: $target" >&2; exit 1;
            }
            rm -- "$target"
        done < "$old"
    fi
    cp -a -- "$stage/vendor/." "$vendor/"
    chmod 0755 "$vendor/bin/hw/android.hardware.audio.service"
    cp -- "$stage/manifest.xml" "$manifest"
    # Preserves the compatible Samsung groups, capabilities and profiles; publishes the interfaces.
    rc="$vendor/etc/init/android.hardware.audio.service.rc"
    sed -i '/^[[:space:]]*interface android.hardware.audio\(@\|\.effect@\)/d' "$rc"
    printf '    interface android.hardware.audio@6.0::IDevicesFactory default\n    interface android.hardware.audio.effect@6.0::IEffectsFactory default\n' >> "$rc"
    line='/vendor/bin/hw/android\.hardware\.audio\.service u:object_r:hal_audio_default_exec:s0'
    grep -Fqx "$line" "$fc" || printf '%s\n' "$line" >> "$fc"
    mkdir -p "$vendor/etc/audio-lineage"
    cp -- "$result/NOTICE-AOSP" "$result/ORIGEM.txt" "$result/SHA256SUMS" "$vendor/etc/audio-lineage/"
    cp -- "$stage/RUNTIME-SHA256SUMS" "$vendor/etc/audio-lineage/"
    echo 'HIDL 6.0 audio installed in the vendor; hal_audio_default domain preserved.'
)
integrate_audio() {
    if [[ ${HYOS_MODULE_DIR:-} == "$root/port/vendor/LineageOS" ]]; then
        install_audio "$1"
    else
        # The port records files, modes and contexts; avoids installing without metadata.
        [[ -f $1/SHA256SUMS ]] || { echo 'Error: audio publication missing.' >&2; return 1; }
        exec 9>&-
        HYOS_AUDIO_OUTPUT_DIR="$out_dir" bash "$root/scripts/port.sh" patches --device "$device" \
            --output "$port" --redo 'vendor/LineageOS'
    fi
}
device=y2s
build_stage=all
install=false
jobs=4
port=''
out_dir=''
while (( $# )); do
    case $1 in
        [a-z0-9]*)
            [[ -f $root/devices/$1/device.conf ]] || { printf "Error: unknown device: %s\n" "$1" >&2; exit 2; }
            device=$1; shift ;;
        --install) install=true; shift ;;
        --stage|--jobs|--port-dir|--output)
            (( $# >= 2 )) || { printf 'Error: missing value for %s.\n' "$1" >&2; exit 2; }
            case $1 in
                --stage) build_stage=$2 ;; --jobs) jobs=$2 ;;
                --port-dir) port=$2 ;; --output) out_dir=$2 ;;
            esac
            shift 2 ;;
        --help|-h)
            printf 'Usage: bash scripts/audio_build.sh [DEVICE] [--stage host|generate|build|all|install] [--install] [--jobs N] [--port-dir DIR] [--output DIR]\n'
            exit 0 ;;
        *) printf 'Error: unknown option: %s\n' "$1" >&2; exit 2 ;;
    esac
done
[[ $build_stage =~ ^(host|generate|build|all|install)$ && $jobs =~ ^[1-9][0-9]*$ ]] || {
    printf 'Error: invalid stage or number of jobs.\n' >&2; exit 2;
}
if [[ $install == true && ( $build_stage == host || $build_stage == generate ) ]]; then
    echo 'Error: --install requires a full build or --stage install.' >&2
    exit 2
fi
hyos_check_dependencies audio-build build
sources=$(readlink -m -- "$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0")
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/audio/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* &&
   $out_dir != "$sources" && $out_dir != "$sources/"* ]] || {
    printf 'Error: the output directory cannot be the root, the project or an input.\n' >&2; exit 2;
}
mkdir -p "$out_dir/logs"
if [[ $build_stage == install ]]; then
    exec 9> "$out_dir/.build.lock"
    flock -n 9 || { echo 'Error: audio build in progress.' >&2; exit 1; }
    integrate_audio "$out_dir/current"
    exit 0
fi
[[ -d $sources ]] || { printf 'Error: prepare the sources first with audio_sources.sh deps.\n' >&2; exit 1; }
exec 9> "$out_dir/.build.lock"
flock -n 9 || { printf 'Error: another audio build is running.\n' >&2; exit 1; }
exec 8> "$sources/.sources.lock"
flock -s -n 8 || { printf 'Error: sources are being updated.\n' >&2; exit 1; }
trap 'printf "Audio build error; see %s/logs.\n" "$out_dir" >&2' ERR
bash "$root/scripts/audio_sources.sh" check > "$out_dir/logs/sources.log" 2>&1
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then
        tail -n 35 "$out_dir/logs/$name.log" >&2
        return 1
    fi
}
if [[ $build_stage == host || $build_stage == all ]]; then
    step configure-host cmake -S "$root/configs/audio/host" -B "$out_dir/host-clang" -G Ninja \
        -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DAUDIO_SOURCE_ROOT="$sources"
    step build-host cmake --build "$out_dir/host-clang" -j "$jobs"
fi
[[ $build_stage != host ]] || { printf 'HIDL generator: %s/host-clang/hidl-gen\n' "$out_dir"; exit 0; }
generator="$out_dir/host-clang/hidl-gen"
[[ -x $generator ]] || { printf 'Error: run --stage host first.\n' >&2; exit 1; }
mkdir -p "$out_dir/generated"
for package in "${HYOS_AUDIO_HIDL_PACKAGES[@]}"; do
    step "hidl-${package//@/_}" "$generator" -Lc++-headers -o "$out_dir/generated" \
        -r "android.hardware:$sources/hardware/interfaces" \
        -r "android.hidl:$sources/system/libhidl/transport" "$package"
done
includes=()
for dir in "${HYOS_AUDIO_AIDL_INCLUDE_DIRS[@]}"; do includes+=(-I "$sources/$dir"); done
for module in "${HYOS_AUDIO_AIDL_MODULES[@]}"; do
    list="$out_dir/logs/aidl-$module.sources"
    bash "$root/scripts/audio_dependencies.sh" --sources "$module" > "$list"
    mapfile -d '' -t files < "$list"
    [[ ${#files[@]} -gt 0 ]] || { printf 'Error: AIDL module without sources: %s\n' "$module" >&2; exit 1; }
    read -ra aidl_flags <<< "${HYOS_AUDIO_AIDL_FLAGS[$module]:-}"
    step "aidl-$module" android-aidl --lang=cpp --structured --min_sdk_version=30 \
        "${aidl_flags[@]}" "${includes[@]}" -h "$out_dir/generated" -o "$out_dir/generated-src" "${files[@]}"
done
[[ $build_stage != generate ]] || { printf 'HIDL headers: %s/generated\n' "$out_dir"; exit 0; }

# The VNDK version comes from the effective vendor, never from a number pinned in the script.
vndk=''
for file in "$port/fs/vendor/default.prop" "$port/fs/vendor/build.prop" "$port/fs/vendor/etc/build.prop"; do
    [[ -f $file ]] || continue
    while IFS='=' read -r key value; do
        [[ $key == ro.vndk.version ]] || continue
        [[ $value =~ ^[0-9]+$ && ( -z $vndk || $value == "$vndk" ) ]] || {
            printf 'Error: invalid or conflicting VNDK declaration.\n' >&2; exit 1;
        }
        vndk=$value
    done < "$file"
done
[[ -n $vndk ]] || { printf 'Error: ro.vndk.version missing from the vendor.\n' >&2; exit 1; }
apex="$port/fs/system_ext/apex/com.android.vndk.v$vndk.apex"
[[ -f $apex ]] || { printf 'Error: VNDK%s APEX missing: %s\n' "$vndk" "$apex" >&2; exit 1; }
hash=$(sha256sum < "$apex"); hash=${hash%% *}
input_dir="$out_dir/link-input/vndk-$vndk-$hash"
# "pronto" (ready) is the completion marker of already extracted inputs; name kept.
if [[ ! -f $input_dir/pronto ]]; then
    mkdir -p "$input_dir/fs"
    unzip -p "$apex" apex_payload.img > "$input_dir/payload.img"
    step extract-vndk debugfs -R "rdump /lib \"$input_dir/fs\"" "$input_dir/payload.img"
    [[ -f $input_dir/fs/lib/libhidlbase.so ]] || { printf 'Error: ARM32 VNDK libraries not extracted.\n' >&2; exit 1; }
    printf '%s\n' "$hash" > "$input_dir/pronto"
fi
samsung=''
for candidate in "$HYOS_OUT_DIR"/extract/samsung/SM-G986B/*; do
    [[ -d $candidate/fs/system/system/lib ]] || continue
    [[ -z $samsung || $candidate == "$samsung" ]] || {
        printf 'Error: ambiguous Samsung SM-G986B extraction.\n' >&2; exit 1;
    }
    samsung=$candidate
done
[[ -n $samsung ]] || {
    printf 'Error: Samsung SM-G986B extraction missing from the port base.\n' >&2; exit 1;
}
origins=("$input_dir/fs/lib" "$samsung/fs/vendor/lib" "$samsung/fs/vendor/lib/vndk"
    "$samsung/fs/system/system/lib" "$port/fs/vendor/lib" "$port/fs/vendor/lib/vndk"
    "$port/fs/system/system/lib")
first_origin() {
    local name=$1 dir
    for dir in "${origins[@]}"; do
        [[ -f $dir/$name ]] || continue
        printf '%s' "$dir/$name"
        return 0
    done
    return 1
}
selected=()
for name in "${HYOS_AUDIO_LINK_LIBRARIES[@]}"; do
    [[ $name != libbinder_ndk.so ]] || {
        printf 'Error: HIDL audio cannot link libbinder_ndk.so.\n' >&2; exit 1;
    }
    # The HIDL 6.0 implementation is API30: VNDK30 first, then the immutable Samsung
    # extraction; the mutable port area is only the last resort.
    if ! found=$(first_origin "$name"); then
        printf 'Error: ARM32 library missing from the base/VNDK: %s\n' "$name" >&2
        exit 1
    fi
    selected+=("$found")
done
digest=$(sha256sum "${selected[@]}" | sha256sum); digest=${digest%% *}
pool="$out_dir/link-input/pool-v2-$digest"
mkdir -p "$pool"
pool_inputs=()
for lib in "${selected[@]}"; do
    cp -L -- "$lib" "$pool/${lib##*/}"
    pool_inputs+=("$pool/${lib##*/}")
done
tc="$(readlink -m -- "$HYOS_AUDIO_NDK_DIR")/toolchains/llvm/prebuilt/linux-x86_64"
# Also closes the transitive dependencies in the pool, preferring the same immutable
# base. The closure still refuses Binder NDK.
declare -A pool_seen=()
pool_queue=("${pool_inputs[@]}")
for ((i=0; i<${#pool_queue[@]}; i++)); do
    while IFS= read -r name; do
        case $name in libc.so|libm.so|libdl.so|libdl_android.so) continue ;; esac
        [[ -z ${pool_seen[$name]+x} ]] || continue
        pool_seen[$name]=1
        [[ -f $pool/$name ]] && continue
        [[ $name != libbinder_ndk.so ]] || {
            printf 'Error: the HIDL closure cannot include libbinder_ndk.so (from %s).\n' "${pool_queue[i]}" >&2; exit 1;
        }
        if ! found=$(first_origin "$name"); then
            printf 'Error: transitive ARM32 dependency missing: %s (from %s)\n' "$name" "${pool_queue[i]}" >&2
            exit 1
        fi
        cp -L -- "$found" "$pool/$name"
        pool_inputs+=("$pool/$name")
        pool_queue+=("$pool/$name")
    done < <("$tc/bin/llvm-readelf" -d "${pool_queue[i]}" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
done
mkdir -p "$out_dir/patched-service" "$out_dir/patched-core"
cp -- "$sources/hardware/interfaces/audio/common/all-versions/default/service/service.cpp" "$out_dir/patched-service/service.cpp"
cp -- "$sources/hardware/interfaces/audio/core/all-versions/default/Device.cpp" "$out_dir/patched-core/Device.cpp"
git apply --unsafe-paths --directory="$out_dir/patched-service" "$root/patches/audio/0001-configure-pool-before-start.patch"
git apply --unsafe-paths --directory="$out_dir/patched-service" "$root/patches/audio/0002-strictly-hidl-service.patch"
git apply --unsafe-paths --directory="$out_dir/patched-service" "$root/patches/audio/0004-register-exynos-offload.patch"
git apply --unsafe-paths --directory="$out_dir/patched-core" "$root/patches/audio/0003-remove-mediautils-diagnostics.patch"
step configure-arm32 cmake -S "$root/configs/audio/device" -B "$out_dir/arm32" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER="$tc/bin/${HYOS_AUDIO_TARGET_TRIPLE}${HYOS_AUDIO_TARGET_API}-clang" \
    -DCMAKE_CXX_COMPILER="$tc/bin/${HYOS_AUDIO_TARGET_TRIPLE}${HYOS_AUDIO_TARGET_API}-clang++" \
    -DAUDIO_SOURCE_ROOT="$sources" -DAUDIO_GENERATED_DIR="$out_dir/generated"     -DAUDIO_LINK_DIR="$pool" \
    -DAUDIO_SERVICE_SOURCE="$out_dir/patched-service/service.cpp" \
    -DAUDIO_DEVICE_SOURCE="$out_dir/patched-core/Device.cpp"
step build-arm32 cmake --build "$out_dir/arm32" -j "$jobs"

# Publishes only after all targets build and the architecture checks pass.
published=$(mktemp -d "$out_dir/result.XXXXXX")
for relpath in "${HYOS_AUDIO_BUILD_ARTIFACTS[@]}"; do
    binary="$out_dir/arm32/${relpath##*/}"
    header=$("$tc/bin/llvm-readelf" -h "$binary")
    [[ $header == *'Class:'*'ELF32'* && $header == *'Machine:'*'ARM'* ]] || {
        printf 'Error: artifact is not ELF32/ARM: %s\n' "$binary" >&2; exit 1;
    }
    dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
    [[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *'Shared library: [/'* ]] || {
        printf 'Error: local paths in the linking of %s.\n' "$binary" >&2; exit 1;
    }
    if [[ $relpath == vendor/bin/hw/android.hardware.audio.service ]]; then
        [[ $dynamic != *'Shared library: [libbinder_ndk.so]'* ]] || {
            printf 'Error: the HIDL service cannot depend on libbinder_ndk.so.\n' >&2; exit 1;
        }
        ! "$tc/bin/llvm-readelf" -Ws "$binary" | grep -q 'UND.*ABinder' || {
            printf 'Error: the HIDL service still contains Binder NDK calls.\n' >&2; exit 1;
        }
    fi
    mkdir -p "$published/${relpath%/*}"
    cp -- "$binary" "$published/$relpath"
done
cp -- "$sources/hardware/interfaces/NOTICE" "$published/NOTICE-AOSP"
# ORIGEM.txt keeps its name: install_audio and already published results require it.
printf 'AOSP/LineageOS HIDL 6.0 audio, built for %s, API%s.\nOriginal sources and licenses preserved in the base.\n' \
    "$HYOS_AUDIO_TARGET_TRIPLE" "$HYOS_AUDIO_TARGET_API" > "$published/ORIGEM.txt"
printf 'HyOS990 adaptation: strictly HIDL 6.0 service, without Binder NDK/optional AIDL; audio patches preserved.\n' >> "$published/ORIGEM.txt"
printf '%s\n' "${HYOS_AUDIO_SOURCE_PROJECTS[@]}" >> "$published/ORIGEM.txt"
# The port is a mutable area: later modules or a resume may restore vendor/lib
# before installation. The manifest must point to the immutable copies that
# were actually used by CMake.
sha256sum "${pool_inputs[@]}" > "$published/LINK-INPUTS.sha256"
sha256sum "$root/scripts/audio_build.sh" "$root/configs/audio/host/CMakeLists.txt" \
    "$root/configs/audio/device/CMakeLists.txt" > "$published/BUILD-SCRIPTS.sha256"
sha256sum "$root/scripts/audio_build.sh" "$root/configs/audio/host/CMakeLists.txt" \
    "$root/configs/audio/device/CMakeLists.txt" "$root/patches/audio/0001-configure-pool-before-start.patch" \
    "$root/patches/audio/0002-strictly-hidl-service.patch" \
    "$root/patches/audio/0003-remove-mediautils-diagnostics.patch" \
    "$root/patches/audio/0004-register-exynos-offload.patch" \
    "$sources/hardware/interfaces/audio/common/all-versions/default/service/service.cpp" \
    "$sources/hardware/interfaces/audio/core/all-versions/default/Device.cpp" > "$published/BUILD-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
ln -sfn -- "${published##*/}" "$out_dir/current"
printf 'Build finished: %s\n' "$published"
if [[ $install == true ]]; then integrate_audio "$published"
else printf 'Result published; use --stage install to install into the port.\n'; fi
