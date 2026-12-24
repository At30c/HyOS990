#!/usr/bin/env bash
# HyOS990: builds the Exynos MIVI adapter (modules/exynos990/micam_adapter): libmicamera_adapter.so,
# the platform library of the Xiaomi MIVI camera framework taken from the MediaTek rodin HyperOS,
# the provider service hyos_micam_service and hyos_misys_service (a minimal Xiaomi
# IMiSysImpl confined to /data/vendor/camera, for the watermark layouts of the camera app).
# Built with the pinned NDK against the platform libc++ (std::__1) and the libraries of the port;
# the rodin libmicamera_aidl_provider.so is only a link input. ABI and plan: docs/micam-adapter.md.
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2slte jobs=4 port='' out_dir=''
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --port-dir|--output|--jobs)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/micam_adapter_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            echo '  The port defaults to out/port/DEVICE-lineage, else out/port/DEVICE.'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies camera build
if [[ -z $port ]]; then
    port="$HYOS_OUT_DIR/port/$device-lineage"
    [[ -d $port ]] || port="$HYOS_OUT_DIR/port/$device"
fi
port=$(readlink -m -- "$port")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/micam-adapter/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/micam_adapter"
# Our fusion pass-through plugins for the seamless zoom camera 20 (built with the adapter).
fusion_src="$root/modules/exynos990/camera/fusion"
media="$HYOS_TOOLS_DIR/camera-hyos/src/system/media/camera/include"
camhw="$HYOS_TOOLS_DIR/camera-hyos/src/hardware/samsung/aidl/camera/libhardware_headers/include"
opencl="$HYOS_TOOLS_DIR/camera-hyos/src/opencl/headers"
nlohmann="$HYOS_TOOLS_DIR/camera-hyos/src/third_party/nlohmann_json/single_include"
jpegturbo="$HYOS_TOOLS_DIR/camera-hyos/src/external/libjpeg-turbo"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
# The rodin files (blobs/rodin recipe, copied into out/blobs/rodin by scripts/blobs.sh fetch rodin).
rodin=$(bash "$root/scripts/blobs.sh" path rodin 2>/dev/null) || {
    echo 'Error: rodin blobs missing or outdated: run bash scripts/blobs.sh fetch rodin.' >&2; exit 1;
}
rodin_version=$(sed -n 's/^HYPEROS=//p' "$rodin/device-blob.conf")
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_CAMERA_API"
mkdir -p "$out_dir/logs" "$objects"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: MIVI adapter build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}

# 1. Inputs: the pinned camera3 and camera metadata headers (fetched by scripts/camera_build.sh), the
# libhardware, liblog and binder NDK headers of the audio base, the port and the rodin blobs.
# The header sources are fetched here when missing (camera_build.sh --sources-only), so a clean machine
# does not need the camera.unihal wrapper build first.
if [[ ! -f $media/system/camera_metadata.h || ! -f $camhw/hardware/camera_common.h || ! -f $opencl/CL/cl.h ||
      ! -f $nlohmann/nlohmann/json.hpp || ! -f $jpegturbo/jpeglib.h ]]; then
    bash "$root/scripts/camera_build.sh" "$device" --sources-only --port-dir "$port" ||
        { echo 'Error: fetching the camera header sources failed.' >&2; exit 1; }
fi
[[ -f $media/system/camera_metadata.h && -f $camhw/hardware/camera_common.h && -f $opencl/CL/cl.h &&
   -f $nlohmann/nlohmann/json.hpp && -f $jpegturbo/jpeglib.h && -f $jpegturbo/jconfig.h ]] || {
    echo 'Error: camera headers missing; run scripts/camera_build.sh first.' >&2; exit 1;
}
for header in "$base/system/logging/liblog/include/log/log.h" \
              "$base/hardware/libhardware/include/hardware/hardware.h" \
              "$base/system/core/libsystem/include/system/camera.h" \
              "$base/system/core/libcutils/include/cutils/compiler.h" \
              "$base/frameworks/native/libs/binder/ndk/include_platform/android/binder_manager.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
[[ -d $vendorlib && -d $system/lib64 ]] || { echo "Error: port not found: $port" >&2; exit 1; }
[[ -f $rodin/vendor/lib64/libmicamera_aidl_provider.so ]] || {
    echo "Error: libmicamera_aidl_provider.so missing in $rodin (blobs/rodin/proprietary-files.txt)." >&2; exit 1;
}

# 2. Host tests: virtual slot order of the ABI header against the rodin vtables, and the
# configuration parser on the shipped hyos_micam.conf.
step host-test g++ -std=c++20 -Wall -Werror -I "$module/include" -o "$out_dir/vtable_slots" \
    "$module/tests/vtable_slots.cpp"
step host-test-run "$out_dir/vtable_slots"
step config-test g++ -std=c++20 -Wall -Wextra -Werror -Wno-unused-parameter -I "$media" \
    -I "$base/system/core/libcutils/include" -I "$base/system/logging/liblog/include" \
    -o "$out_dir/config_test" "$module/tests/config_test.cpp" "$module/src/config.cpp"
step config-test-run "$out_dir/config_test" "$module/hyos_micam.conf" "$out_dir/config_test.conf"
step misys-test g++ -std=c++20 -Wall -Wextra -Werror -o "$out_dir/misys_files_test" \
    "$module/tests/misys_files_test.cpp" "$module/service/misys_files.cpp"
rm -rf -- "${out_dir:?}/misys-scratch"
step misys-test-run "$out_dir/misys_files_test" "$out_dir/misys-scratch"
rm -rf -- "${out_dir:?}/misys-scratch"
# The hwproc multi-frame merge on synthetic bursts (alignment, noise gain, no ghost).
step mfnr-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/mfnr_test" \
    "$module/tests/mfnr_test.cpp" "$module/plugins/hwproc/mfnr.cpp"
step mfnr-test-run "$out_dir/mfnr_test"
# The tone of the YUV HDR photo (plugins/hwproc/yuvtone.h): an underexposed scene with shadows and
# highlights given its light back: the shadows recovered, the highlights not clipped, the hue kept.
step yuvtone-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/yuvtone_test" \
    "$module/tests/yuvtone_test.cpp" "$module/plugins/hwproc/yuvtone.cpp"
step yuvtone-test-run "$out_dir/yuvtone_test"
# The GPU MFNR kernels (plugins/hwproc/mfnr_kernels.cl): OpenCL C syntax with the host clang, then the
# same file compiled as C++ and driven as an accelerator, which must give the CPU merge byte for byte.
step mfnr-cl-syntax clang -x cl -cl-std=CL1.2 -fsyntax-only -Xclang -finclude-default-header \
    "$module/plugins/hwproc/mfnr_kernels.cl"
step mfnr-cl-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/mfnr_cl_test" \
    "$module/tests/mfnr_cl_test.cpp" "$module/plugins/hwproc/mfnr.cpp"
step mfnr-cl-test-run "$out_dir/mfnr_cl_test"
# The RAW16 burst merge of the super night node on a synthetic dark Bayer burst (same checks, plus
# the colour filter phase).
step rawmerge-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/rawmerge_test" \
    "$module/tests/rawmerge_test.cpp" "$module/plugins/hwproc/rawmerge.cpp"
step rawmerge-test-run "$out_dir/rawmerge_test"
# The RAW16 super resolution of a zoomed photo on a synthetic shifted Bayer burst: detail against a
# single frame, the shifts, a tripod burst, noise, a moving object, an exposure outlier, neutrality.
step rawsr-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/rawsr_test" \
    "$module/tests/rawsr_test.cpp" "$module/plugins/hwproc/rawsr.cpp"
step rawsr-test-run "$out_dir/rawsr_test"
step bokeh-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/bokeh_test" \
    "$module/tests/bokeh_test.cpp" "$module/plugins/bokeh/bokeh.cpp"
step bokeh-test-run "$out_dir/bokeh_test"
# The RAW to YUV development (CPU reference) on a synthetic scene sent backwards through a camera.
step raw2yuv-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -o "$out_dir/raw2yuv_test" \
    "$module/tests/raw2yuv_test.cpp" "$module/plugins/hwproc/raw2yuv_cpu.cpp" "$module/plugins/hwproc/localtone.cpp"
step raw2yuv-test-run "$out_dir/raw2yuv_test"
# Host tool: a developed frame against the Samsung ISP's YUV of the same moment (docs/micam-raw2yuv.md).
step raw2yuv-compare g++ -std=c++17 -O2 -Wall -Wextra -Werror -o "$out_dir/raw2yuv_compare" \
    "$module/tests/raw2yuv_compare.cpp"
# The hardware JPEG stream and table helpers: zig-zag order against the SMFC default tables, the
# libjpeg quality scaling, and the part of a stream that follows its SOI and application segments.
step jpeg-stream-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -o "$out_dir/jpeg_stream_test" \
    "$module/tests/jpeg_stream_test.cpp"
step jpeg-stream-test-run "$out_dir/jpeg_stream_test"
# The descriptor of a buffer found from its mapped address (src/dmabuf_find.h, for the MSCL mirror of
# rodin's swflip), on ordinary files.
step dmabuf-find-test g++ -std=c++17 -O2 -Wall -Wextra -Werror -o "$out_dir/dmabuf_find_test" \
    "$module/tests/dmabuf_find_test.cpp"
step dmabuf-find-test-run "$out_dir/dmabuf_find_test"

# 3. Link inputs.
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
# libjpeg.so (link input of hyos_smfc_test only): rodin's, the copy the MIVI stack installs in the vendor
# later in the same module (scripts/micam_stack.sh), so a port rebuilt from its base has none yet
# (22/12/2026: "link input missing" in the apps stage).
inputs=("$vendorlib/libc++.so" "$rodin/vendor/lib64/libjpeg.so" "$vendorlib/libhardware.so" "$vendorlib/libcutils.so" "$system/lib64/libcamera_metadata.so"
    "$system/lib64/liblog.so" "$system/lib64/libnativewindow.so"
    "$system/lib64/libbinder_ndk.so" "$rodin/vendor/lib64/libmicamera_aidl_provider.so"
    "$rodin/vendor/lib64/libcom.xiaomi.metadatautils.so" "$rodin/vendor/lib64/libcom.xiaomi.pluginutils.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
# rodin's libui for the service (its GraphicBuffer layout; installed in /vendor/lib64/mivi).
mkdir -p "$link/rodin-libui"
cp -p -- "$rodin/vendor/lib64/libui.so" "$link/rodin-libui/"
sha256sum "${inputs[@]}" "$rodin/vendor/lib64/libui.so" > "$out_dir/logs/link-inputs.sha256"

# 4. Build.
# The LineageOS camera3 headers first: they replace the AOSP hardware/camera_common.h.
includes="$camhw;$media;$base/hardware/libhardware/include;$base/system/core/libsystem/include"
includes+=";$base/system/logging/liblog/include;$base/system/core/libcutils/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_platform;$opencl;$nlohmann;$jpegturbo"
# A CMake cache made from another checkout path (the move from Ubuntu to WSL, 08/12/2026) refuses
# to configure: the object directory starts again.
if [[ -f $objects/CMakeCache.txt ]] && \
   ! grep -qxF "CMAKE_HOME_DIRECTORY:INTERNAL=$root/configs/micam-adapter" "$objects/CMakeCache.txt"; then
    rm -rf -- "${objects:?}"; mkdir -p "$objects"
fi
step configure cmake -S "$root/configs/micam-adapter" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_CAMERA_API-clang++" \
    -DMICAM_SOURCE_DIR="$module" -DMICAM_FUSION_DIR="$fusion_src" -DMICAM_LINK_DIR="$link" "-DMICAM_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
library="$objects/libmicamera_adapter.so"
service="$objects/hyos_micam_service"
probe="$objects/hyos_micam_probe"
mscl_test="$objects/hyos_mscl_test"
gdc_test="$objects/hyos_gdc_test"
smfc_test="$objects/hyos_smfc_test"
custom="$objects/libmialgoengine_custom.so"
misys="$objects/hyos_misys_service"
hwproc="$objects/com.xiaomi.plugin.hwproc.so"
capbokeh="$objects/com.xiaomi.plugin.capbokeh.so"
capdepth="$objects/com.xiaomi.plugin.capdepth.so"
raw2yuv="$objects/hyos_raw2yuv"
mfnr_tool="$objects/hyos_mfnr"
neuron="$objects/libneuron_runtime.8.so"
nezha_adapter="$objects/libhyos_nezha.so"
fusions=("$objects/libtriplepreview_interface.so" "$objects/libtriplecapture_interface.so")
stubs=("$objects/libmtkcam_metadata.so" "$objects/libgralloc_extra.so")
# The MediaTek stubs carry their SONAME and no symbol (stubs/empty.cpp).
for stub in "${stubs[@]}"; do
    "$tc/bin/llvm-readelf" -d "$stub" | grep -qF "Library soname: [${stub##*/}]" || {
        echo "Error: wrong SONAME in $stub." >&2; exit 1;
    }
    [[ -z $("$tc/bin/llvm-nm" -D --defined-only "$stub") ]] || { echo "Error: $stub defines symbols." >&2; exit 1; }
done

# 5. Static audit: architecture, no NDK runtime or search path, the exact exports the framework
# looks up, and every platform symbol exported by the port (or the rodin provider library).
for binary in "$library" "$service" "$probe" "$mscl_test" "$gdc_test" "$smfc_test" "$misys" "$custom" "$hwproc" "$raw2yuv" "$mfnr_tool" "$neuron" \
              "$nezha_adapter" "$capbokeh" "$capdepth" "${fusions[@]}"; do
    header=$("$tc/bin/llvm-readelf" -h "$binary")
    [[ $header == *ELF64* && $header == *AArch64* ]] || { echo "Error: $binary is not ARM64." >&2; exit 1; }
    dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
    # The service alone has a RUNPATH: the directory of rodin's libui.
    [[ $binary == "$service" ]] && dynamic=$(grep -v 'Library runpath: \[/vendor/lib64/mivi\]$' <<< "$dynamic")
    [[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
        echo "Error: NDK shared runtime or search path in $binary." >&2; exit 1;
    }
done
"$tc/bin/llvm-readelf" -d "$library" | grep -q 'Library soname: \[libmicamera_adapter.so\]' || {
    echo 'Error: wrong SONAME.' >&2; exit 1;
}
exports=$("$tc/bin/llvm-nm" -D --defined-only "$library" | awk '{print $3}')
core_import=$("$tc/bin/llvm-nm" -D --undefined-only "$rodin/vendor/lib64/libmicamera_hal_core.so" | \
    awk '{print $2}' | grep -E '^_Z.*getAdapterProviderInstance' | sed 's/@.*//')
for symbol in GetInstance "$core_import"; do
    grep -qxF -- "$symbol" <<< "$exports" || { echo "Error: $symbol not exported." >&2; exit 1; }
done
# Anything else exported would be a hidden-visibility mistake, except hyos_micam_fusion_zoom
# (the requested Samsung zoom, read by our fusion plugins in the same process) and
# hyos_micam_fusion_crop (the zoom past the HAL crop per buffer, read by the service scaler) and
# hyos_micam_anchor_copy (the preview the ISP wrote for a buffer's frame, copied by the service scaler) and
# hyos_micam_yuv_copy (the core's copies between stream buffers by layout, service/streambuffer_compat.cpp).
extra=$(grep -vxE "GetInstance|hyos_micam_fusion_zoom|hyos_micam_fusion_crop|hyos_micam_anchor_copy|hyos_micam_yuv_copy|$core_import" <<< "$exports" || true)
[[ -z $extra ]] || { echo "Error: unexpected exports:" >&2; echo "$extra" >&2; exit 1; }
# The service loads rodin's libui first (NEEDED order), so every libui.so in the process is it.
"$tc/bin/llvm-readelf" -d "$service" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | head -n 1 | grep -qx libui.so || {
    echo 'Error: libui.so is not the first NEEDED of hyos_micam_service.' >&2; exit 1;
}
# The service carries the rodin libprocessgroup entry point that libcameraopt.so imports.
"$tc/bin/llvm-nm" -D --defined-only "$service" | awk '{print $3}' | grep -qx SetTaskProfiles || {
    echo 'Error: hyos_micam_service does not export SetTaskProfiles.' >&2; exit 1;
}
# The hardware JPEG path: the service defines the libjpeg entry points every library binds to
# (service/jpeg_compat.cpp) and reaches the vendor libjpeg.so at run time only.
service_exports=$("$tc/bin/llvm-nm" -D --defined-only "$service" | awk '{print $3}')
for symbol in jpeg_start_compress jpeg_write_raw_data jpeg_finish_compress jpeg_abort_compress jpeg_destroy_compress; do
    grep -qx "$symbol" <<< "$service_exports" || { echo "Error: hyos_micam_service does not export $symbol." >&2; exit 1; }
done
if grep -qF 'Shared library: [libjpeg.so]' <<< "$("$tc/bin/llvm-readelf" -d "$service")"; then
    echo 'Error: hyos_micam_service must not link libjpeg.so.' >&2; exit 1
fi
# The front camera mirror on the MSCL: the service replaces rodin's MiSwFlipPlugin::process
# (service/swflip_compat.cpp), which the swflip plugin calls through its PLT; checked in the blob too.
swflip_process=_ZN14MiSwFlipPlugin7processEPN7mialgo213MiImageBufferES2_i
grep -qx "$swflip_process" <<< "$service_exports" || {
    echo "Error: hyos_micam_service does not export $swflip_process." >&2; exit 1;
}
swflip_so="$rodin/odm/lib64/camera/plugins/capture/com.xiaomi.plugin.swflip.so"
if [[ -f $swflip_so ]] && ! grep -q "JUMP_SLOT.* $swflip_process" <<< "$("$tc/bin/llvm-readelf" -r "$swflip_so")"; then
    echo "Error: rodin's swflip no longer calls $swflip_process through its PLT (another rodin build?)." >&2; exit 1
fi
# The copies between the photo nodes on the MSCL: the service replaces PluginUtils::miCopyBuffer
# (service/copy_compat.cpp), which the capture plugins (filter, watermark, swflip...) call through their PLT.
micopy=_ZN7mialgo211PluginUtils12miCopyBufferEPNS_13MiImageBufferES2_
grep -qx "$micopy" <<< "$service_exports" || { echo "Error: hyos_micam_service does not export $micopy." >&2; exit 1; }
filter_so="$rodin/odm/lib64/camera/plugins/capture/com.xiaomi.plugin.filter.so"
if [[ -f $filter_so ]] && ! grep -q "JUMP_SLOT.* $micopy" <<< "$("$tc/bin/llvm-readelf" -r "$filter_so")"; then
    echo "Error: rodin's filter no longer calls $micopy through its PLT (another rodin build?)." >&2; exit 1
fi
# The engine customization library exports GetInstance only.
[[ $("$tc/bin/llvm-nm" -D --defined-only "$custom" | awk '{print $3}') == GetInstance ]] || {
    echo "Error: libmialgoengine_custom.so must export GetInstance only." >&2; exit 1;
}
# The nezha-layout adapter exports GetInstance only, under its own SONAME (the main adapter keeps
# libmicamera_adapter.so in the process).
[[ $("$tc/bin/llvm-nm" -D --defined-only "$nezha_adapter" | awk '{print $3}') == GetInstance ]] || {
    echo "Error: libhyos_nezha.so must export GetInstance only." >&2; exit 1;
}
"$tc/bin/llvm-readelf" -d "$nezha_adapter" | grep -q 'Library soname: \[libhyos_nezha.so\]' || {
    echo 'Error: wrong SONAME of libhyos_nezha.so.' >&2; exit 1;
}
# The engine plugins export miviconnect only (the engine's plugin entry point).
for plugin in "$hwproc" "$capbokeh" "$capdepth"; do
    [[ $("$tc/bin/llvm-nm" -D --defined-only "$plugin" | awk '{print $3}') == miviconnect ]] || {
        echo "Error: ${plugin##*/} must export miviconnect only." >&2; exit 1;
    }
done
# The fusion plugins export create_plugin_handle only (the libuniplugin entry point), under their
# own SONAME.
for fusion in "${fusions[@]}"; do
    [[ $("$tc/bin/llvm-nm" -D --defined-only "$fusion" | awk '{print $3}') == create_plugin_handle ]] || {
        echo "Error: ${fusion##*/} must export create_plugin_handle only." >&2; exit 1;
    }
    "$tc/bin/llvm-readelf" -d "$fusion" | grep -qF "Library soname: [${fusion##*/}]" || {
        echo "Error: wrong SONAME of ${fusion##*/}." >&2; exit 1;
    }
done
# The Neuron stand-in exports the NeuronRuntime_* entry points only, all 28 that ArcSoft looks up.
neuron_exports=$("$tc/bin/llvm-nm" -D --defined-only "$neuron" | awk '{print $3}')
[[ $(grep -c '^NeuronRuntime_' <<< "$neuron_exports") == 28 && -z $(grep -v '^NeuronRuntime_' <<< "$neuron_exports") ]] || {
    echo "Error: libneuron_runtime.8.so must export the 28 NeuronRuntime_* entry points only." >&2; exit 1;
}
# libc/libm/libdl: the API stubs of the NDK sysroot (the runtime APEX of the port stays packed);
# the probe also takes the adapter exports.
bionic="$tc/sysroot/usr/lib/aarch64-linux-android/$HYOS_CAMERA_API"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$link"/*.so "$library" "$bionic"/lib{c,m,dl}.so | \
    awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-available.txt"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$library" "$service" "$probe" "$mscl_test" "$gdc_test" "$smfc_test" "$custom" "$misys" "$hwproc" "$raw2yuv" "$mfnr_tool" "$neuron" \
    "$nezha_adapter" "$capbokeh" "$capdepth" "${fusions[@]}" | \
    awk '$7 == "UND" && ($5 == "GLOBAL" || $5 == "WEAK") && $8 != "" { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-required.txt"
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" \
    > "$out_dir/logs/symbols-missing.txt"
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the port/rodin libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 6. Publication (not installed by any port module yet: the device test is manual, see the doc).
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/lib64" "$published/vendor/bin/hw" "$published/vendor/etc"
cp -- "$library" "$custom" "$published/vendor/lib64/"
# The fusion plugins of camera 20, where libuniplugin dlopens them (vendor/lib64).
cp -- "${fusions[@]}" "$published/vendor/lib64/"
# The engine loads its plugins from /odm/lib64/camera/plugins (scripts/micam_stack.sh installs it).
mkdir -p "$published/odm/lib64/camera/plugins/capture"
# The rear portrait nodes with rodin's ABI, in place of nezha's (scripts/micam_stack.sh).
cp -- "$hwproc" "$capbokeh" "$capdepth" "$published/odm/lib64/camera/plugins/capture/"
# The empty MediaTek SONAMEs of rodin's RAW plugins (on /odm/lib64, next to rodin's ArcSoft
# libraries).
cp -- "${stubs[@]}" "$published/odm/lib64/"
# The nezha-layout adapter (scripts/micam_stack.sh points the nezha plugins at it).
cp -- "$nezha_adapter" "$published/odm/lib64/"
cp -- "$service" "$misys" "$published/vendor/bin/hw/"
# The session probe, the MSCL and SMFC tests, the Raw2Yuv test and the Neuron stand-in (copied into the
# kit's /odm/lib64 for the ArcSoft super night test) are test tools: outside vendor/, never
# installed by the port.
mkdir -p "$published/test"
cp -- "$probe" "$mscl_test" "$gdc_test" "$smfc_test" "$raw2yuv" "$mfnr_tool" "$neuron" "$published/test/"
cp -- "$module/hyos_micam.conf" "$published/vendor/etc/"
{
    printf 'libmicamera_adapter.so, libmialgoengine_custom.so, com.xiaomi.plugin.hwproc.so,\n'
    printf 'com.xiaomi.plugin.capbokeh.so, com.xiaomi.plugin.capdepth.so, hyos_micam_service,\n'
    printf 'hyos_misys_service, libhyos_nezha.so: HyOS990 Exynos MIVI adapter\n'
    printf '(modules/exynos990/micam_adapter, At30c), GPL-3.0-or-later, written from the binary analysis\n'
    printf 'of the Xiaomi MIVI framework of the rodin HyperOS %s (docs/micam-adapter.md).\n' "$rodin_version"
    printf 'Headers: AOSP system/media camera metadata, liblog and binder NDK (Apache-2.0), libjpeg-turbo\n'
    printf '(IJG and BSD-3-Clause; libjpeg-turbo Project, Independent JPEG Group):\n'
    for project in "${HYOS_CAMERA_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'libtriplepreview_interface.so, libtriplecapture_interface.so: HyOS990 pass-through for the\n'
    printf 'Samsung triple fusion UniPlugins (modules/exynos990/camera/fusion, At30c), GPL-3.0-or-later,\n'
    printf 'written from the binary analysis of libuniplugin.so and libexynoscamera3.so (no Samsung code).\n'
    printf 'Built by scripts/micam_adapter_build.sh against the port libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/micam_adapter_build.sh" "$root/scripts/dependencies.sh" \
        "$root/configs/micam-adapter/CMakeLists.txt"
    find "$module" -type f -not -path '*/tools/*' -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
    find "$fusion_src" -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor odm -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'MIVI adapter built: %s\n' "$published"
