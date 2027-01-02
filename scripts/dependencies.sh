#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990 central dependency catalog. Can also be loaded with source.

HYOS_LINEAGE_AUDIO_SOURCE_URL='https://github.com/LineageOS/android_hardware_interfaces'
HYOS_LINEAGE_AUDIO_SOURCE_COMMIT='91fa300c9e17925cd9e6a422f2590eb475d695a0'
HYOS_AUDIO_BUILD_TARGETS=(android.hardware.audio@6.0-impl android.hardware.audio.effect@6.0-impl
    android.hardware.audio.service hidl-gen)
HYOS_AUDIO_HIDL_PACKAGES=(android.hidl.base@1.0 android.hidl.manager@1.0
    android.hidl.manager@1.1 android.hidl.manager@1.2 android.hidl.memory@1.0
    android.hidl.safe_union@1.0 android.hardware.audio.common@6.0
    android.hardware.audio@6.0 android.hardware.audio.effect@6.0)
HYOS_AUDIO_AIDL_MODULES=(android.media.audio.common.types framework-permission-aidl
    audioclient-types-aidl shared-file-region-aidl)
declare -A HYOS_AUDIO_AIDL_FLAGS=([android.media.audio.common.types]='--stability=vintf --version=1')
HYOS_AUDIO_AIDL_INCLUDE_DIRS=(frameworks/base/media/aidl
    frameworks/av/media/libaudioclient/aidl frameworks/native/libs/permission/aidl
    frameworks/native/libs/binder/aidl)
HYOS_AUDIO_LINK_LIBRARIES=(liblog.so libutils.so libhidlbase.so libc++.so libbase.so
    libcutils.so libfmq.so libhardware.so libmedia_helper.so libaudiofoundation.so
    libmemunreachable.so libaudioutils.so libeffects.so libhidlmemory.so
    android.hidl.memory@1.0.so libbinder.so
    android.hardware.audio@6.0.so android.hardware.audio.common@6.0.so
    android.hardware.audio.effect@6.0.so)
HYOS_AUDIO_BUILD_ARTIFACTS=(vendor/lib/android.hardware.audio.common-util.so
    vendor/lib/android.hardware.audio.common@6.0-util.so
    vendor/lib/android.hardware.audio@6.0-util.so vendor/lib/android.hardware.audio.effect@6.0-util.so
    vendor/lib/hw/android.hardware.audio@6.0-impl.so vendor/lib/hw/android.hardware.audio.effect@6.0-impl.so
    vendor/bin/hw/android.hardware.audio.service)
HYOS_AUDIO_NDK_VERSION=r25c
HYOS_AUDIO_NDK_REVISION=25.2.9519653
HYOS_AUDIO_NDK_URL=https://dl.google.com/android/repository/android-ndk-r25c-linux.zip
# SHA-256 computed after checking the SHA-1 published by the Android NDK:
# https://github.com/android/ndk/wiki/Unsupported-Downloads
HYOS_AUDIO_NDK_SHA256=769ee342ea75f80619d985c2da990c48b3d8eaf45f48783a2d48870d04b46108
HYOS_AUDIO_TARGET_TRIPLE=armv7a-linux-androideabi
HYOS_AUDIO_TARGET_API=30
# AIDL graphics chain: reuses the pinned NDK/AIDL and the Binder headers from the
# sources already listed in HYOS_AUDIO_SOURCE_PROJECTS, without downloading another SDK.
HYOS_GRAPHICS_RUNTIME_LIBRARIES=(android.hardware.graphics.composer3-V5-ndk.so
    android.hardware.graphics.common-V7-ndk.so android.hardware.common-V2-ndk.so
    android.hardware.drm.common-V1-ndk.so)
HYOS_GRAPHICS_LINK_LIBRARIES=(libhardware.so libcutils.so libbinder_ndk.so liblog.so)
HYOS_GRAPHICS_API=33
HYOS_GRAPHICS_ALLOCATOR_HASH=9499fec09c544e9de5be3c87125721600f8ade66
# V5 hash present in the Composer3 runtime of the selected HyperOS base.
HYOS_GRAPHICS_COMPOSER_HASH=07c2ff93a65553c0f274ab0f688fd55f42402fac
HYOS_GRAPHICS_ARTIFACTS=(lib64/libexynos990_graphics_compat.so
    lib64/hw/mapper.exynos990_compat.so lib64/libexynos990_composer3_contract.so
    lib64/libcomposer3_cxxshim.so bin/hw/android.hardware.graphics.allocator-V2-service.exynos990
    bin/hw/android.hardware.graphics.composer3-service.exynos990)
# The chain over a gralloc 4 vendor (LineageOS nightlies since 28-29/11/2026: Arm's HIDL allocator
# and mapper 4.0, no gralloc1 module; modules/exynos990/graphics_aidl/src/gralloc4): the frozen
# HIDL .hal files for hidl-gen (the audio build's) at the boot control commit.
# path|URL|commit|directories (Apache-2.0).
HYOS_GRAPHICS4_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|graphics/mapper/4.0 graphics/allocator/4.0 graphics/common/1.0 graphics/common/1.1 graphics/common/1.2'
)
HYOS_GRAPHICS4_ARTIFACTS=(lib64/hw/mapper.exynos990_compat.so
    bin/hw/android.hardware.graphics.allocator-V2-service.exynos990)
HYOS_AUDIO_AIDL_VERSION=33.0.2
HYOS_AUDIO_AIDL_URL=https://dl.google.com/android/repository/build-tools_r33.0.2-linux.zip
HYOS_AUDIO_AIDL_SHA256=ff19ccbe3a5098b5dd10722063ebcd40218a30d23b50133e386fc39ea5240e79
HYOS_AUDIO_AIDL_ARCHIVE_ROOT=android-13
HYOS_AUDIO_SYSROOT_FILES=(usr/include/c++/v1/vector
    usr/lib/arm-linux-androideabi/30/libc.so usr/lib/arm-linux-androideabi/30/libm.so
    usr/lib/arm-linux-androideabi/30/libdl.so usr/lib/arm-linux-androideabi/libc++_shared.so)
# Selected source base; path|URL|commit|directories for a partial checkout.
# It is not a complete Android tree and does not install the binaries into the vendor.
HYOS_AUDIO_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|91fa300c9e17925cd9e6a422f2590eb475d695a0|audio/6.0 audio/common audio/core audio/effect graphics/bufferqueue graphics/common media/1.0'
    'frameworks/av|https://github.com/LineageOS/android_frameworks_av.git|be55f7f915014b3bb42664af0458fcfffa153404|include media/libaudiofoundation media/libaudioclient media/libaudioprocessing media/libaudiohal media/libeffects media/liberror media/libmedia media/libmediahelper media/libnbaio media/libshmem media/libstagefright/foundation media/libstagefright/include media/ndk/include media/utils'
    'frameworks/native|https://github.com/LineageOS/android_frameworks_native.git|e424b61ebd9ecc1adb2a23d2ee4f18c6a8edd624|headers libs/binder libs/nativebase libs/nativewindow libs/fakeservicemanager libs/gui/include libs/permission'
    'system/libhidl|https://github.com/LineageOS/android_system_libhidl.git|e4f4132ed6926d07d1945495deb732a79950c50a|base transport libhidlmemory'
    'system/libfmq|https://github.com/LineageOS/android_system_libfmq.git|ff605a50aac58180f9c3a2268ef999d82abc836c|include base'
    'system/core|https://github.com/LineageOS/android_system_core.git|c0500ffe2cc283d61f1e3db1b2c979bfbd9beb8c|libcutils libutils libsystem libvndksupport libprocessgroup'
    'system/media|https://github.com/LineageOS/android_system_media.git|41c2d1ab132fd5388d39418507263e77483fe987|audio audio_effects audio_utils audio_route alsa_utils'
    'hardware/libhardware|https://github.com/LineageOS/android_hardware_libhardware.git|0eb202d7ebd7d2410eb2f62c908c0341964a4829|include modules/audio modules/usbaudio modules/audio_remote_submix'
    'system/logging|https://github.com/LineageOS/android_system_logging.git|373d54e772f303c441faf2e584a2edf3601b4181|liblog'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8436e04cfaa6c21be86b37e9599184d77c67faef|include'
    'system/memory/libmemunreachable|https://android.googlesource.com/platform/system/memory/libmemunreachable|9be8268bfec3bb61100ef16da40d3189564f775a|include'
    'system/tools/hidl|https://android.googlesource.com/platform/system/tools/hidl|77f69ca4a1011dd79d9ce3a9637384bb218bc664|utils hashing host_utils'
    'frameworks/base|https://android.googlesource.com/platform/frameworks/base|292f896457b95d1d129a2d26d63335339d6dc326|media core/java/android/permission core/jni/include libs/androidfw/include'
    'system/libhwbinder|https://android.googlesource.com/platform/system/libhwbinder|bfbbb04c096deccf43ad1c52e80c399a7be985ed|include'
    'system/libprocinfo|https://android.googlesource.com/platform/system/libprocinfo|25a50956ed0afd7abde33cbb99d7dd56ee61511d|include'
    'system/unwinding|https://android.googlesource.com/platform/system/unwinding|ccff6ed95a00daf470bf14ef7461499685042361|libbacktrace/include libunwindstack/include'
    'external/fmtlib|https://android.googlesource.com/platform/external/fmtlib|1424396741302fb4722bdd63e19d84ab2475056d|include src'
    'external/jsoncpp|https://android.googlesource.com/platform/external/jsoncpp|22d33955e4c2525e659f729c9f02afe09183b107|include src/lib_json'
    'external/speex|https://android.googlesource.com/platform/external/speex|739b4a46e23c4f7ca524b7d933c49ff6e8b26657|include libspeexdsp'
    'external/tinyxml2|https://android.googlesource.com/platform/external/tinyxml2|85ff19dd086929bb58abe444c4dfe2f473494ecd|cmake'
    'external/googletest|https://android.googlesource.com/platform/external/googletest|1840bde20bfc67e7d00646ff1ac3906fd3838aa4|googletest/include googletest/src'
    'external/boringssl|https://android.googlesource.com/platform/external/boringssl|62fa09ed43a813d8ff8e89d08a5ecf91dfba2a0a|src/include src/crypto linux-arm/crypto linux-x86_64/crypto'
    'bionic|https://android.googlesource.com/platform/bionic|e2b2fd5475b5da5866e481bd5b72ef4333032792|libc libdl libm linker'
    'packages/modules/Bluetooth|https://android.googlesource.com/platform/packages/modules/Bluetooth|26115431ba81de998abaecdfafd802eb98a96f8b|system/types'
    'packages/modules/Permission|https://android.googlesource.com/platform/packages/modules/Permission|9b03c01d78cb8642b3ae8f4e9da9c5af7386242b|framework'
    'libnativehelper|https://android.googlesource.com/platform/libnativehelper|49ecc5f1e97e810d27e2c6558abdde49e875349b|include include_jni'
    'external/gwp_asan|https://android.googlesource.com/platform/external/gwp_asan|8d9aa99c490ec0c6b60f9c7a28b04ed6d23e392c|gwp_asan'
    'build/soong|https://android.googlesource.com/platform/build/soong|cef786fa78457bc0907650cc791d8f9fd1980504|cc/config'
)

# Group 1 — System: basic Linux utilities used by every script.
# sudo is used only by the deps stage (apt install on the first run); no other
# build stage may use sudo, so that the build can run unattended.
HYOS_SYSTEM=(bash curl mktemp cp rm md5sum mkdir mv flock uname chmod sha256sum unzip cat tee date)
# Group 3 — HyperOS: reading and filtering the ROM catalog.
HYOS_HYPEROS=(jq yq)
# Group 4 — Extraction: unpacking the firmwares and the partitions.
HYOS_EXTRACT=(lz4 simg2img lpunpack tar gzip head tail stat pgrep readlink sleep od fsck.erofs dump.erofs
    fuse2fs erofsfuse fusermount3 mountpoint getfattr find df du awk sort sed cut id tr sha256sum mktemp
    perl xz bzip2 nproc)
# Group 5 — Tests: tools used by the suites in tests/ and by device tests (heimdall: partitions written in
# Samsung Download mode, as Odin does with a package; the phone attached to WSL with usbipd-win).
HYOS_TESTS=(zip lpmake fsck.f2fs dump.f2fs debugfs e2fsck gcc g++ awk secilc heimdall)
# Group 6 — Kernel: ExtremeKRNL's original Android Clang/LLVM package and
# build utilities. The system clang does not replace android-clang.
HYOS_KERNEL=(android-clang ccache extreme-mkbootimg extreme-mkdtimg curl tar gzip xargs cpio zip date sed cmp
    bc flex bison make gcc g++ perl git nproc flock head tail stat readlink find sort cut tr grep
    cp rm mkdir mv chmod sha256sum sha1sum dd od cat mktemp dirname touch)
# Group 7 — Images and packages: images and package stages (EROFS with fs_config, super,
# Odin package and recovery zip). mkfs.erofs needs Android support
# (--fs-config-file), built by scripts/erofs_utils.sh; updater is the AOSP binary
# (bootable/deprecated-ota) prebuilt by UN1CA, written into the zip.
HYOS_PACKAGE=(mkfs.erofs lpmake lz4 brotli zip tar md5sum cpio gzip updater
    mkfs.f2fs sload.f2fs mke2fs img2simg truncate du stat cp mkdir rm cat chmod find sort cut sha256sum mktemp readlink flock
    od dd head xargs install)
# Group 8 — APK, APEX and signing: APK/JAR decompiling and rebuilding (apktool), alignment
# (zipalign) and signing (apksigner) with the keys in security/. Java 17 or newer.
# APEX: the ext4 payload is edited without mounting (debugfs, dumpe2fs, resize2fs and e2fsck, from e2fsprogs).
HYOS_APK=(java apktool apksigner zipalign debugfs dumpe2fs resize2fs e2fsck)
# Group 9 — AVB: hashtree (dm-verity) and hash footers, vbmeta signed with the
# project key and recursive verification (avbroot, Rust, no Python); openssl converts
# the .pk8 key to PEM.
HYOS_AVB=(avbroot openssl)
# Group 10 — Native HIDL audio build: host tools and Android ARM32 toolchain
# with sysroot. Android libraries come from the sources, never from apt.
HYOS_AUDIO_DEV_PACKAGES=(libssl-dev libjsoncpp-dev zlib1g-dev)
HYOS_AUDIO=(bash git perl cmake ninja pkg-config gcc g++ clang clang++ make bison flex dpkg-query
    curl unzip sha256sum find sort xargs cut mkdir mktemp cp mv rm chmod flock readlink tail grep debugfs
    sed awk grep ln brotli android-ndk android-aidl "${HYOS_AUDIO_DEV_PACKAGES[@]}")
HYOS_GRAPHICS=(bash git perl cmake ninja patchelf android-ndk android-aidl find sort xargs
    sha256sum cp mkdir mktemp rm mv ln chmod flock readlink tail sed awk grep touch
    unzip debugfs comm od fsck.erofs clang++)
# AOSP default boot control HAL (AIDL android.hardware.boot V1) for virtual A/B, built from the
# LineageOS tree with the NDK. libfstab left system/core after Android 15,
# so it comes from lineage-22.2. path|URL|commit|directories (Apache-2.0 sources).
HYOS_BOOTCTL_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|boot/aidl boot/1.0 boot/1.1'
    'bootable/recovery|https://github.com/LineageOS/android_bootable_recovery.git|1cdebe4061372e9abb5dc738002ad6c707f7c534|bootloader_message'
    'system/core|https://github.com/LineageOS/android_system_core.git|bcb8623207cf6e7a51876a891d8b7ad3d04fd8c2|fs_mgr/libfstab fs_mgr/include_fstab'
    'system/gsid|https://github.com/LineageOS/android_system_gsid.git|4e2b41f188908a2ae9d9a2089f1f10779d080021|include'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8f0ba417480079999ba552f1087ae592091b9d02|include'
)
HYOS_BOOTCTL_AIDL_VERSION=1
# Last line of boot/aidl/aidl_api/android.hardware.boot/1/.hash at the pinned commit.
HYOS_BOOTCTL_AIDL_HASH=2400346954240a5de495a1debc81429dd012d7b7
HYOS_BOOTCTL_API=33
HYOS_BOOTCTL=(bash git perl patch cpio cmake ninja android-ndk android-aidl find sort xargs sha256sum cp mkdir
    mktemp rm mv ln chmod flock readlink tail sed awk grep comm od unzip debugfs fsck.erofs)
# Group 16 — HyOS990 vibrator HAL (scripts/vibrator_build.sh, modules/exynos990/vibrator): AIDL
# android.hardware.vibrator V2 for the Cirrus CS40L25 (cs40l2x timed_output), built with the NDK of
# the audio group. The frozen V2 interface comes from the LineageOS hardware/interfaces tree, at the
# commit of the boot control sources; the HAL code starts from the LineageOS Samsung vibrator HAL.
HYOS_VIBRATOR_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|vibrator/aidl'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8f0ba417480079999ba552f1087ae592091b9d02|include'
)
HYOS_VIBRATOR_AIDL_VERSION=2
# Last line of vibrator/aidl/aidl_api/android.hardware.vibrator/2/.hash at the pinned commit.
HYOS_VIBRATOR_AIDL_HASH=ea8742d6993e1a82917da38b9938e537aa7fcb54
HYOS_VIBRATOR_API=33
HYOS_VIBRATOR=("${HYOS_BOOTCTL[@]}")
# Group 17 — HyOS990 fingerprint HAL (scripts/fingerprint_hal_build.sh, modules/exynos990/fingerprint):
# the LineageOS Samsung AIDL fingerprint HAL with the HyperOS finger events and the Xiaomi extension.
# Frozen AIDL interfaces (headers only; the vendor NDK libraries are linked) from LineageOS
# hardware/interfaces at the boot control commit; HAL sources copied from LineageOS hardware/samsung
# aidl/fingerprint at c2813c5373cf59a4d739df4dd6944d69c8e0de24.
HYOS_FPHAL_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|biometrics/fingerprint/aidl biometrics/common/aidl biometrics/common/util keymaster/aidl'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8f0ba417480079999ba552f1087ae592091b9d02|include'
)
# package|frozen api dir (under hardware/interfaces)|version|last line of its .hash
HYOS_FPHAL_AIDL=(
    'android.hardware.biometrics.fingerprint|biometrics/fingerprint/aidl/aidl_api/android.hardware.biometrics.fingerprint/4|4|41a730a7a6b5aa9cebebce70ee5b5e509b0af6fb'
    'android.hardware.biometrics.common|biometrics/common/aidl/aidl_api/android.hardware.biometrics.common/4|4|8a6cd86630181a4df6f20056259ec200ffe39209'
    'android.hardware.keymaster|keymaster/aidl/aidl_api/android.hardware.keymaster/4|4|d60ca1bb57f94508910cac7b8910c85e2a49a11f'
)
# Hash of the Xiaomi extension as the HyperOS client stub declares it (miui-services.jar).
HYOS_FPHAL_XIAOMI_HASH=1ed45089cc89154986c15fc1c591d72e9ac7ae0d
HYOS_FPHAL_API=33
HYOS_FPHAL=("${HYOS_BOOTCTL[@]}")
# Group 20 — HyOS990 face HAL (scripts/face_hal_build.sh, modules/exynos990/face/hal, docs/face-hal.md): an
# AIDL IFace V4 service that drives the Samsung libFaceService.so in process. Frozen AIDL interfaces from the
# LineageOS hardware/interfaces at the boot control commit (face V4 and the vendor's common V4, keymaster V4
# and hardware common V2); the face@1.0 HIDL definition for the Samsung callback base; the AOSP
# native_window_aidl.h (android.view.Surface in the NDK backend). V4's FaceEnrollOptions carries the preview as
# an android.view.Surface, which the SDK 33 AIDL generator does not know: android-aidl37 (build-tools 37.0.0).
HYOS_FACEHAL_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|biometrics/face/aidl biometrics/face/1.0 biometrics/common/aidl keymaster/aidl common/aidl'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8f0ba417480079999ba552f1087ae592091b9d02|include'
    'frameworks/native|https://github.com/LineageOS/android_frameworks_native.git|2366c0f273df2d37a667e96c1c267d3459bf4568|aidl/gui libs/nativewindow/include libs/arect/include libs/nativebase/include libs/binder/ndk/include_cpp libs/binder/ndk/include_ndk libs/binder/ndk/include_platform'
)
# package|frozen api dir (under hardware/interfaces)|version|last line of its .hash
HYOS_FACEHAL_AIDL=(
    'android.hardware.biometrics.face|biometrics/face/aidl/aidl_api/android.hardware.biometrics.face/4|4|c43fbb9be4a662cc9ace640dba21cccdb84c6c21'
    'android.hardware.biometrics.common|biometrics/common/aidl/aidl_api/android.hardware.biometrics.common/4|4|8a6cd86630181a4df6f20056259ec200ffe39209'
    'android.hardware.keymaster|keymaster/aidl/aidl_api/android.hardware.keymaster/4|4|d60ca1bb57f94508910cac7b8910c85e2a49a11f'
    'android.hardware.common|common/aidl/aidl_api/android.hardware.common/2|2|c32ddfdeb69c6e4a8a45519e6f9a39c4b66fd99f'
)
HYOS_FACEHAL_API=33
HYOS_FACEHAL=("${HYOS_BOOTCTL[@]}" android-aidl37)
# Group 18 — HyOS990 camera module wrapper (scripts/camera_build.sh, modules/exynos990/camera):
# camera.unihal, loaded first by the LineageOS Samsung camera provider, forwards to the Samsung HAL3
# module and adds the Xiaomi camera vendor tags of /vendor/etc/hyos_camera.conf. Headers: the
# LineageOS Samsung camera3 libhardware headers (hardware/samsung, fingerprint commit) and AOSP
# system/media camera metadata (android-15.0.0_r1).
HYOS_CAMERA_SOURCE_PROJECTS=(
    'hardware/samsung|https://github.com/LineageOS/android_hardware_samsung.git|c2813c5373cf59a4d739df4dd6944d69c8e0de24|aidl/camera/libhardware_headers'
    'system/media|https://android.googlesource.com/platform/system/media|0287f16fc74c607c04a9570ee3ae914e1285cd2c|camera/include'
    # Khronos OpenCL headers (Apache-2.0), tag v2026.05.29: the GPU Raw2Yuv of the MIVI hwproc
    # plugin, which loads the Mali vendor libOpenCL.so at run time (no link input).
    'opencl/headers|https://github.com/KhronosGroup/OpenCL-Headers.git|6fe718c31a45fe25151362a72ef041c3a1047cbd|CL'
    # nlohmann/json (Niels Lohmann, MIT), tag v3.11.2: the portrait capdepth plugin hands nezha's
    # libmiphone_capture_depth.so its parameters as this JSON type (the library's aisp_json is a
    # renamed nlohmann basic_json 3.11.0-3.11.2 with the default template arguments; same layout).
    'third_party/nlohmann_json|https://github.com/nlohmann/json.git|bc889afb4c5bf1c0d8ee29ef35eaaf4c8bef8a5d|single_include'
    # libjpeg-turbo 2.1.5.1 of AOSP android16-release (IJG and BSD-3-Clause), headers only (the root:
    # jpeglib.h, jconfig.h, jmorecfg.h): the libjpeg entry points of the hardware JPEG path of the
    # MIVI service (service/jpeg_compat.cpp) and the SMFC device test, against the vendor libjpeg.so
    # (the same libjpeg-turbo 2.1.5.1, API 62).
    'external/libjpeg-turbo|https://android.googlesource.com/platform/external/libjpeg-turbo|6cedbd6ff13946bef76a015693d02723b0d3226e|'
)
HYOS_CAMERA_API=33
# The same group builds the Exynos MIVI adapter (scripts/micam_adapter_build.sh,
# modules/exynos990/micam_adapter): headers above, the port vendor/system libraries, and the MIVI
# provider library of the rodin blobs (blobs/rodin, scripts/blobs.sh; MediaTek, used only as a link
# input). g++ runs the host test of the adapter ABI vtable slots.
# It also builds the EDEN NPU probe (scripts/npu_probe_build.sh, modules/exynos990/npu): NDK only,
# the Samsung EDEN libraries are loaded at run time.
# NPU model converter, outside the builder (owner's Python exception of 09/12/2026, AGENTS rule 5):
# modules/exynos990/npu/convert/setup.sh installs uv (astral-sh/uv, Apache-2.0 or MIT; SHA-256 from
# the release's .sha256) in $HYOS_TOOLS_DIR/npu-convert and lets it create a Python environment there
# from modules/exynos990/npu/convert/requirements.lock. Not checked by any build stage.
HYOS_NPU_UV_VERSION=0.13.13
HYOS_NPU_UV_URL="https://github.com/astral-sh/uv/releases/download/$HYOS_NPU_UV_VERSION/uv-x86_64-unknown-linux-gnu.tar.gz"
HYOS_NPU_UV_SHA256=f5721ccf97321af0b405ca7d615a830a332848e3dfb293bcd93e95c829ab37a9
HYOS_NPU_PYTHON=3.12
HYOS_CAMERA=("${HYOS_BOOTCTL[@]}" g++)
# Group splash: the boot splash of the Samsung bootloader (logo.jpg of up_param) and its tool
# (scripts/up_param_build.sh, modules/exynos990/up_param): SVG to PNG (librsvg), PNG to PPM (netpbm),
# baseline JPEG (libjpeg-turbo), the tool built for the host (gcc) and for arm64 (the audio NDK).
HYOS_SPLASH=(rsvg-convert pngtopnm cjpeg gcc android-ndk file sha256sum find sort xargs mktemp)
# The same group builds the secure face camera provider (scripts/seccam_build.sh, modules/exynos990/seccam):
# libhyos_secure_camera.so, loaded by hyos_micam_service, serves the Samsung secure front camera (HAL
# camera 5) as ICameraProvider/internal/1 for the Samsung face HAL. Device and session classes from
# LineageOS hardware/samsung aidl/camera (fingerprint commit); the AOSP camera common helpers and
# common/support from LineageOS hardware/interfaces (boot control commit, lineage-24.0); libfmq and the
# frameworks/native libui headers of lineage-24.0 (the vendor's); libbase (fingerprint commit). Frozen
# AIDL interfaces as headers only: the vendor NDK libraries are linked.
HYOS_SECCAM_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|camera/common/default camera/common/aidl camera/device/aidl camera/provider/aidl camera/metadata/aidl graphics/common/aidl common/aidl common/fmq/aidl common/support graphics/common/1.0 graphics/common/1.1 graphics/common/1.2'
    'hardware/samsung|https://github.com/LineageOS/android_hardware_samsung.git|c2813c5373cf59a4d739df4dd6944d69c8e0de24|aidl/camera'
    'system/libfmq|https://github.com/LineageOS/android_system_libfmq.git|f727482ff0c6a26b4c64c5106c62c176415b2d81|include base'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8f0ba417480079999ba552f1087ae592091b9d02|include'
    'frameworks/native|https://github.com/LineageOS/android_frameworks_native.git|2366c0f273df2d37a667e96c1c267d3459bf4568|libs/ui/include libs/ui/include_types libs/gralloc/types/include libs/nativebase/include libs/nativewindow/include libs/arect/include libs/math/include'
    'system/media|https://android.googlesource.com/platform/system/media|0287f16fc74c607c04a9570ee3ae914e1285cd2c|camera/include private/camera/include'
)
# package|frozen api dir (under hardware/interfaces)|version|last line of its .hash. Camera device and provider
# are V2, the versions rodin's libmicamera_aidl_* (loaded first by hyos_micam_service) link: the V1 and V2 NDK
# libraries export the same symbols, so the V2 parcelable code wins in the process, and V2 Stream (colorSpace)
# and StreamConfiguration (logId) are larger than V1. A session built against V1 walked off the stream vector.
HYOS_SECCAM_AIDL=(
    'android.hardware.common|common/aidl/aidl_api/android.hardware.common/2|2|c32ddfdeb69c6e4a8a45519e6f9a39c4b66fd99f'
    'android.hardware.common.fmq|common/fmq/aidl/aidl_api/android.hardware.common.fmq/1|1|6a780550f6e6965d6969fd7964c3ca81b6b0ccdf'
    'android.hardware.graphics.common|graphics/common/aidl/aidl_api/android.hardware.graphics.common/7|7|83e58c8276ecf8c32a567b3830cd4d1c0b43bfdb'
    'android.hardware.camera.common|camera/common/aidl/aidl_api/android.hardware.camera.common/1|1|d1a423213d80e15de2b10e54d908ac5c29644fef'
    'android.hardware.camera.metadata|camera/metadata/aidl/aidl_api/android.hardware.camera.metadata/2|2|634042390edccd6163f1ec2fb2ff56ff1befaad4'
    'android.hardware.camera.device|camera/device/aidl/aidl_api/android.hardware.camera.device/2|2|c03791dc9ced356c793cc487d0de3266dcb06ac9'
    'android.hardware.camera.provider|camera/provider/aidl/aidl_api/android.hardware.camera.provider/2|2|5c3de5da344a2cf7f68e1078a9ed9d6770e59136'
)
# The V1 interfaces of the LineageOS Samsung camera provider of the Exynos 9611 vendors (android.hardware.camera.*-V1-ndk),
# for scripts/camera_provider_build.sh (the Samsung face unlock of the M21s/F41, 27/12/2026); same sources as above.
HYOS_CAMERA_PROVIDER_AIDL=(
    'android.hardware.common|common/aidl/aidl_api/android.hardware.common/2|2|c32ddfdeb69c6e4a8a45519e6f9a39c4b66fd99f'
    'android.hardware.common.fmq|common/fmq/aidl/aidl_api/android.hardware.common.fmq/1|1|6a780550f6e6965d6969fd7964c3ca81b6b0ccdf'
    'android.hardware.graphics.common|graphics/common/aidl/aidl_api/android.hardware.graphics.common/7|7|83e58c8276ecf8c32a567b3830cd4d1c0b43bfdb'
    'android.hardware.camera.common|camera/common/aidl/aidl_api/android.hardware.camera.common/1|1|d1a423213d80e15de2b10e54d908ac5c29644fef'
    'android.hardware.camera.metadata|camera/metadata/aidl/aidl_api/android.hardware.camera.metadata/1|1|070719d32c4dd88360ee5ccc25f70280374a0a89'
    'android.hardware.camera.device|camera/device/aidl/aidl_api/android.hardware.camera.device/1|1|ef5889d8da1473ff5dfc481b9ce32a3f173ea048'
    'android.hardware.camera.provider|camera/provider/aidl/aidl_api/android.hardware.camera.provider/1|1|5904a53ea55472ca9b45b731cb148c65d1090ba5'
)
# Group 19 — HyOS990 Wi-Fi Display source session (scripts/wfd_build.sh, modules/exynos990/wfd):
# the vendor.qti.hardware.wifidisplaysession_aidl V1 service that the HyperOS wfdservice64 (Miracast
# / "Cast") needs, written for the Exynos 990 (RTSP source, MFC H.264 through V4L2, MPEG-TS over
# RTP). The interface is our own reconstruction (modules/exynos990/wfd/aidl); NativeHandle comes from
# LineageOS hardware/interfaces common/aidl V2 at the boot control commit (headers only, the vendor
# android.hardware.common-V2-ndk.so is linked).
HYOS_WFD_SOURCE_PROJECTS=(
    'hardware/interfaces|https://github.com/LineageOS/android_hardware_interfaces.git|a0221f11248a924532444fc7de85d41998b9fe1e|common/aidl'
    'system/libbase|https://android.googlesource.com/platform/system/libbase|8f0ba417480079999ba552f1087ae592091b9d02|include'
)
HYOS_WFD_AIDL_VERSION=1
# Interface hash the Qualcomm V1 NDK library of HyperOS (nezha) reports.
HYOS_WFD_AIDL_HASH=606e31c6ca1c8d4df8956058bf1423f19d3fe3f5
HYOS_WFD_COMMON_AIDL_VERSION=2
HYOS_WFD_API=33
HYOS_WFD=("${HYOS_BOOTCTL[@]}")
# Group ota-payload — payload.bin generator for virtual A/B OTA (update_engine): rhythmcache/payload_packer
# (Rust, Apache-2.0), pinned commit, HyOS990 patches and Cargo.lock in patches/ota/payload_packer/;
# built by scripts/payload_packer.sh with cargo --locked into out/tools/ota/ (CARGO_HOME inside).
HYOS_PAYLOAD_PACKER_URL=https://github.com/rhythmcache/payload_packer
HYOS_PAYLOAD_PACKER_COMMIT=1bbc92fc477bae7ae3cd508d3092733771dcaec3
HYOS_OTA_PAYLOAD=(git cargo rustc openssl base64 sha256sum cut stat flock install mkdir mktemp cp rm mv ln od head tr sed grep simg2img file zip unzip tail)

# Source of each tool, by priority: 1) apt package; 2) pinned local download
# (version and SHA-256); 3) build of android-tools pinned by commit.
declare -A HYOS_APT=(
    [bash]=bash [curl]=curl [flock]=util-linux [unzip]=unzip [zip]=zip
    [mktemp]=coreutils [cp]=coreutils [rm]=coreutils [md5sum]=coreutils [mkdir]=coreutils [tee]=coreutils [ln]=coreutils
    [mv]=coreutils [uname]=coreutils [chmod]=coreutils [sha256sum]=coreutils [cat]=coreutils
    [head]=coreutils [tail]=coreutils [stat]=coreutils [readlink]=coreutils [sleep]=coreutils
    [od]=coreutils [tar]=tar [gzip]=gzip [pgrep]=procps [lz4]=lz4 [jq]=jq
    [rsvg-convert]=librsvg2-bin [pngtopnm]=netpbm [cjpeg]=libjpeg-turbo-progs
    [simg2img]=android-sdk-libsparse-utils [fsck.erofs]=erofs-utils [dump.erofs]=erofs-utils
    [img2simg]=android-sdk-libsparse-utils [mkfs.f2fs]=f2fs-tools [sload.f2fs]=f2fs-tools
    [mke2fs]=e2fsprogs [truncate]=coreutils
    [fsck.f2fs]=f2fs-tools [dump.f2fs]=f2fs-tools
    [sudo]=sudo [fuse2fs]=fuse2fs [erofsfuse]=erofsfuse [fusermount3]=fuse3
    [mountpoint]=util-linux [getfattr]=attr [secilc]=secilc [heimdall]=heimdall-flash
    [xz]=xz-utils [bzip2]=bzip2
    [find]=findutils [df]=coreutils [du]=coreutils [awk]=mawk [sort]=coreutils [sed]=sed [comm]=coreutils
    [cut]=coreutils [id]=coreutils [tr]=coreutils [dirname]=coreutils [touch]=coreutils [uuidgen]=uuid-runtime
    [bc]=bc [flex]=flex [bison]=bison [make]=make [g++]=g++ [nproc]=coreutils
    [grep]=grep [sha1sum]=coreutils [dd]=coreutils [xargs]=findutils [date]=coreutils [cmp]=diffutils [clang++]=clang
    [cargo]=cargo [rustc]=rustc
    [brotli]=brotli [ccache]=ccache [cpio]=cpio [gcc]=gcc [perl]=perl [git]=git [clang]=clang [ld.lld]=lld [llvm-ar]=llvm [llvm-nm]=llvm
    [llvm-objcopy]=llvm [llvm-objdump]=llvm [llvm-readelf]=llvm [llvm-strip]=llvm
    [java]=openjdk-21-jre-headless [javac]=openjdk-21-jdk-headless
    [cmake]=cmake [ninja]=ninja-build [pkg-config]=pkg-config
    [dpkg-query]=dpkg
    [libssl-dev]=libssl-dev [libjsoncpp-dev]=libjsoncpp-dev [zlib1g-dev]=zlib1g-dev
    [openssl]=openssl [debugfs]=e2fsprogs [dumpe2fs]=e2fsprogs [resize2fs]=e2fsprogs [e2fsck]=e2fsprogs [patchelf]=patchelf [patch]=patch
    [adb]=adb [rg]=ripgrep
    [split]=coreutils [gh]=gh [go]=golang-go [aria2c]=aria2
)
# Local download: apt's yq is kislyuk's (Python),
# incompatible; jq uses the local download only when apt is not available.
declare -A HYOS_LOCAL=([android-clang]=kernel [extreme-mkbootimg]=kernel [extreme-mkdtimg]=kernel [yq]=hyperos [jq]=hyperos [updater]=package
    [apktool]=apk [apksigner]=apk [zipalign]=apk [android-aidl]=apk [android-aidl37]=apk [android-d8]=apk [android-ndk]=audio [avbroot]=avb
    [samloader]=blobs)
# lpunpack and lpmake have no apt package on Ubuntu: built by
# scripts/android_tools.sh (derived from UN1CA's make.sh), which declares its own
# dependencies (source pinned by commit and apt build packages).
declare -A HYOS_SOURCE=([lpunpack]=android-tools [lpmake]=android-tools [mkfs.erofs]=erofs-utils)

# The only place with versions, URLs and SHA-256 of the binaries distributed by the project.
# ExtremeKRNL by ExtremeXT, At30c fork. The original KernelSU-Next gitlink at the
# pinned commit is checked in the clone; the commit used for the build is
# v3.4.0-legacy (UAPI 4, pairs with Manager v3.4.0), requested by the user on 19/11/2026.
# LineageOS kernel for the LineageOS vendor base (docs/lineage-base.md); same commit as the
# official lineage-24.0 y2s boot.img of the pinned nightly (20261219: 4.19.325-cip126-st10-g1a781d0331ae;
# MFC Codec2 support and fixes since 97369af7bbd6, the commit of the 21/11 nightly).
# Official LineageOS 24.0 y2s nightly whose vendor is the LineageOS vendor base
# (scripts/lineage_vendor.sh). Nightlies leave the mirror after a few weeks: the local copy in
# out/downloads/lineage/y2s/ is the reference; the URL only serves while it is listed. When a nightly leaves
# the mirror, a copy can be kept as an asset of a draft release of At30c/HyOS990 (never published: proprietary
# Samsung files), which .github/workflows/build.yml downloads; the 21/11 one ("inputs-lineage-y2s-20261121") was
# deleted on 01/01/2027 and the 19/12 nightly has no such copy yet (still on the mirror). Newer nightlies (since 28-29/11/2026) moved to
# gralloc4 and Codec2, which the graphics, OMX and camera modules do not support yet.
HYOS_LINEAGE_VENDOR_VERSION=lineage-24.0-20261219-nightly-y2s-signed
HYOS_LINEAGE_VENDOR_URL=https://mirrorbits.lineageos.org/full/y2s/20261219/lineage-24.0-20261219-nightly-y2s-signed.zip
HYOS_LINEAGE_VENDOR_SHA256=6bc1a2a2720b3b754fbdb00695aa9478e205bc6b7550000e2d950ccdfdc728e5
# Official LineageOS 24.0 z3s nightly (Galaxy S20 Ultra, SM-G988B), the same week as the y2s one above: vendor base of
# devices/z3s (01/01/2027). Same mirror caveat as the y2s nightly.
HYOS_LINEAGE_VENDOR_Z3S_VERSION=lineage-24.0-20261220-nightly-z3s-signed
HYOS_LINEAGE_VENDOR_Z3S_URL=https://mirrorbits.lineageos.org/full/z3s/20261220/lineage-24.0-20261220-nightly-z3s-signed.zip
HYOS_LINEAGE_VENDOR_Z3S_SHA256=1c13fa5ab1ad1e5fdcf5112be50bbb70e12abcb9c15eb7a4ba574dc78653da24
# Official LineageOS 24.0 x1s nightly (Galaxy S20 5G, SM-G981B), the week of the y2s and z3s ones: vendor base of
# devices/x1s (02/01/2027). SHA-256 as download.lineageos.org publishes it. Same mirror caveat as the y2s nightly.
HYOS_LINEAGE_VENDOR_X1S_VERSION=lineage-24.0-20261218-nightly-x1s-signed
HYOS_LINEAGE_VENDOR_X1S_URL=https://mirrorbits.lineageos.org/full/x1s/20261218/lineage-24.0-20261218-nightly-x1s-signed.zip
HYOS_LINEAGE_VENDOR_X1S_SHA256=97a9b1316dac79542fd31ad80759698636b1ea7db5ec4769e7125715f8b93035
# LineageOS 24.0 of the Galaxy F41/M21s by Parbindar7 (unofficial build of 24/10/2026, release of Parbindar7/OTA): vendor and
# odm of the exynos9611 platform. SHA-256 computed on the first download (the release publishes none).
HYOS_LINEAGE_VENDOR_F41_VERSION=lineage-24.0-20261024-UNOFFICIAL-f41
HYOS_LINEAGE_VENDOR_F41_URL=https://github.com/Parbindar7/OTA/releases/download/LineageOS_24-10-2026/lineage-24.0-20261024-UNOFFICIAL-f41.zip
HYOS_LINEAGE_VENDOR_F41_SHA256=27f5924257e826d68b0b04894336feea45215f4f925881ebc7d39d87de8c9de5
HYOS_LINEAGE_KERNEL_URL=https://github.com/LineageOS/android_kernel_samsung_universal9830.git
HYOS_LINEAGE_KERNEL_COMMIT=1a781d0331ae4bf4dea6d99be05af1df8c333310
# Exynos 9611 (Galaxy F41/M21s) kernel 4.14, LineageOS 24.0 branch of Parbindar7 (scripts/exynos9611_kernel.sh).
# The commit is the last one before the move from ION to DMA-BUF heaps (03/11/2026): the f41 build above (24/10) has an ION
# vendor, and the newer kernel gives it no graphics memory.
HYOS_EXYNOS9611_KERNEL_URL=https://github.com/Parbindar7/android_kernel_samsung_universal9611
HYOS_EXYNOS9611_KERNEL_COMMIT=7fafbb053640cde78b55634bbbc3e9335f092243
HYOS_EXTREMEKRNL_URL=https://github.com/At30c/SSM_990v2BYEXTREME.git
HYOS_EXTREMEKRNL_COMMIT=50782bcd1df54149c72e2e75c48f0573885d7108
HYOS_EXTREMEKRNL_KSU_GITLINK=a54e4fa46c6cc25bcaa055cf14d790194beffed8
HYOS_EXTREMEKRNL_KSU_COMMIT=8af3d4fec33be32fa5d3f8dae4f380fac45bf2cd
# Original binary tools required by the imported build.sh (AOSP,
# shipped in the ExtremeKRNL commit); not replaced by the Python mkbootimg.
HYOS_EXTREME_MKBOOTIMG_SHA256=a6f6384b0f98eae1b2f8d7856fbfdc7f2c7c49905c228ccc7e23bc6098a3046c
HYOS_EXTREME_MKDTIMG_SHA256=fa6cdaa4eb6a6d99baabcac37799e4bc4f4a3ea7f2cb6acbabc33b1f4818e7ca
# Same package as ExtremeKRNL's original build.sh; apt's LLVM does not replace
# this Android distribution with its executables and runtime libraries.
HYOS_ANDROID_CLANG_VERSION=r450784d
HYOS_ANDROID_CLANG_URL=https://android.googlesource.com/platform/prebuilts/clang/host/linux-x86/+archive/refs/tags/android-13.0.0_r13/clang-r450784d.tar.gz
# googlesource builds +archive tarballs on request and their gzip bytes change between downloads
# (1700055d... on 15/11/2026, 4043d5ae... on 07/12/2026, same files). So the pin is the digest of
# the extracted tree (hyos_clang_digest: every file's SHA-256 and every link), checked in staging
# before anything is installed or run.
HYOS_ANDROID_CLANG_DIGEST=70f40583227b77c7b3a28fabd3bbf95eb9aea60ac0361934fdf00576f0b61d4c
HYOS_JQ_VERSION=1.8.1
HYOS_YQ_VERSION=4.54.3
# AOSP updater (lineage-23.2) prebuilt by UN1CA: salvogiangri/UN1CA, commit
# d421c37056fd ("fix libziparchive bug", 13/05/2026); arm64 binary for the device.
HYOS_UPDATER_COMMIT=d421c37056fd831ddbd75456cb7b35fb47f1427c
# apktool (iBotPeaches/Apktool, Apache-2.0): SHA-256 published in the GitHub release.
HYOS_APKTOOL_VERSION=3.0.3
# Android SDK build-tools 37.0.0 (apksigner and zipalign; Linux x86_64 only): SHA-1
# 70954e99f4c3d9d46ee70fa32624672fe7cd6ebe published in Google's repository2-3.xml.
HYOS_BUILD_TOOLS_VERSION=37.0.0
# avbroot (chenxiaolong/avbroot, GPL-3.0-only): SHA-256 published in the GitHub release.
# 3.37.1 (25/10/2026): the newest one published at least two weeks before 14/11/2026.
HYOS_AVBROOT_VERSION=3.37.1
# samloader-rs (topjohnwu/samloader-rs, Apache-2.0 OR MIT): Samsung firmware downloads (FUS) for the
# Samsung blob recipes (blobs/<device>/device-blob.conf with SOURCE=samsung, scripts/blobs.sh). The
# release zips carry no published checksum: hashed on the first download (25/12/2026), the same zip
# as the samloader used for the SM-G986B firmware on 13/11/2026.
HYOS_SAMLOADER_VERSION=2.2.0
# Group wsl — HyOS990 WSL distribution for Windows (scripts/wsl_image.sh, configs/wsl, docs/windows-wsl2.md):
# the official Ubuntu 26.04.1 WSL image (SHA-256 from releases.ubuntu.com/26.04/SHA256SUMS), repacked
# with tar (no root) with the passwordless hyos user; the Windows installer
# (modules/windows/wsl-installer) is built by the Go toolchain with GOOS=windows.
HYOS_WSL_BASE_URL=https://releases.ubuntu.com/26.04/ubuntu-26.04.1-wsl-amd64.wsl
HYOS_WSL_BASE_SHA256=48d56724b5c8e60f24893e83e73bbb58c60b3ca22fba3da977075420acd54104

HYOS_ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
# Everything downloaded, built or modified lives under out/ (separate partition).
# HYOS_OUT_DIR changes that root; HYOS_TOOLS_DIR changes only the tools.
HYOS_OUT_DIR=${HYOS_OUT_DIR:-"$HYOS_ROOT/out"}
HYOS_TOOLS_DIR=${HYOS_TOOLS_DIR:-"$HYOS_OUT_DIR/tools"}
HYOS_CLANG_DIR="$HYOS_TOOLS_DIR/kernel/clang-$HYOS_ANDROID_CLANG_VERSION"
HYOS_AUDIO_NDK_DIR="$HYOS_TOOLS_DIR/audio/ndk-$HYOS_AUDIO_NDK_VERSION"
# Private release keys (scripts/release_keys.sh), kept outside the project and out/; the signing
# scripts fall back to the public test keys of security/ when they are missing.
HYOS_KEYS_DIR=${HYOS_KEYS_DIR:-"$HOME/.hyos990-keys"}
export HYOS_OUT_DIR HYOS_TOOLS_DIR HYOS_KEYS_DIR
export PATH="$HYOS_TOOLS_DIR/blobs/bin:$HYOS_TOOLS_DIR/audio/bin:$HYOS_TOOLS_DIR/kernel/bin:$HYOS_TOOLS_DIR/erofs-utils/bin:$HYOS_TOOLS_DIR/hyperos/bin:$HYOS_TOOLS_DIR/android-tools/bin:$HYOS_TOOLS_DIR/package/bin:$HYOS_TOOLS_DIR/apk/bin:$HYOS_TOOLS_DIR/avb/bin:$PATH"

hyos_fail() { printf 'Error: %s\n' "$*" >&2; return 1; }

# hyos_download OUTPUT URL [URL...] (29/12/2026): one large file over HTTPS into OUTPUT, resumable.
# aria2c, when installed (HYOS_DOWNLOAD_ARIA2=0 turns it off), splits it over 16 connections and every
# URL given (mirrors of one file): a single connection is often throttled (the Xiaomi hosts: 5.8 MB/s
# probed, ~0.6 MB/s sustained). Without aria2c, or when it gives up, one curl stream takes the first URL
# (a curl partial is resumed; a partial aria2c wrote in pieces is dropped first). Only for files whose
# bytes never change: a server that rebuilds its archive on every request (Gitiles +archive, the Android
# Clang) needs one stream. aria2c writes its progress to stderr; the caller checks the hash.
hyos_download() {
    local out=$1 u; shift
    (($#)) || { hyos_fail 'hyos_download: no URL'; return 1; }
    for u in "$@"; do [[ $u == https://* ]] || { hyos_fail "hyos_download: not an HTTPS URL: $u"; return 1; }; done
    mkdir -p -- "$(dirname -- "$out")"
    if [[ ${HYOS_DOWNLOAD_ARIA2:-1} != 0 ]] && command -v aria2c > /dev/null; then
        aria2c --max-connection-per-server=16 --split=16 --min-split-size=16M --file-allocation=none \
            --continue=true --max-tries=10 --retry-wait=10 --connect-timeout=30 --console-log-level=warn \
            --summary-interval=30 --download-result=hide --auto-file-renaming=false --allow-overwrite=true \
            --dir="$(dirname -- "$out")" --out="$(basename -- "$out")" -- "$@" >&2 && return 0
        printf 'aria2c gave up on %s: one curl stream instead\n' "$(basename -- "$out")" >&2
    fi
    [[ ! -f $out.aria2 ]] || rm -f -- "$out" "$out.aria2"
    curl --fail --location --proto '=https' --proto-redir '=https' --retry 5 --retry-delay 10 \
        --connect-timeout 30 --continue-at - --output "$out" -- "$1"
}

hyos_dependencies_for() {
    local provider=$1 action=${2:-check} catalog=${3:-https://catalog}
    HYOS_REQUIRED=()
    case $provider in
        system) HYOS_REQUIRED=("${HYOS_SYSTEM[@]}") ;;
        repository) HYOS_REQUIRED=("${HYOS_SYSTEM[@]}" "${HYOS_HYPEROS[@]}" "${HYOS_EXTRACT[@]}" "${HYOS_TESTS[@]}" "${HYOS_KERNEL[@]}" "${HYOS_PACKAGE[@]}" "${HYOS_APK[@]}" "${HYOS_AVB[@]}" "${HYOS_AUDIO[@]}" "${HYOS_GRAPHICS[@]}") ;;
        package) HYOS_REQUIRED=("${HYOS_PACKAGE[@]}" "${HYOS_AVB[@]}" yq jq simg2img dump.erofs) ;;
        recovery-images) HYOS_REQUIRED=(mkfs.f2fs sload.f2fs mke2fs img2simg truncate stat cp mkdir rm cat chmod readlink mktemp mv flock) ;;
        apk) HYOS_REQUIRED=("${HYOS_APK[@]}" unzip zip) ;;
        fingerprint-test) HYOS_REQUIRED=("${HYOS_APK[@]}" adb mktemp javac android-d8) ;;
        adb-wifi) HYOS_REQUIRED=(adb awk sed mkdir) ;;
        device-check) HYOS_REQUIRED=(adb awk sed grep mkdir date diff) ;;
        ota-payload) HYOS_REQUIRED=("${HYOS_OTA_PAYLOAD[@]}") ;;
        ota-updater) HYOS_REQUIRED=("${HYOS_APK[@]}" unzip zip mktemp javac android-d8) ;;
        ota-publish) HYOS_REQUIRED=(unzip jq split md5sum stat ln mktemp gh) ;;
        # ota-base: scripts/ota_base.sh (the published full OTA of a version, joined and extracted with
        # scripts/payload_extract.pl into the base of an incremental).
        ota-base) HYOS_REQUIRED=(curl jq perl xz bzip2 md5sum sha256sum stat cut awk mktemp dump.erofs) ;;
        lpa-global) HYOS_REQUIRED=(tar gzip od simg2img lpunpack fsck.erofs sha256sum cut sed find mktemp jq) ;;
        wsl) HYOS_REQUIRED=(tar gzip curl sha256sum go awk sed mktemp) ;;
        # blobs: scripts/blobs.sh local fetch (download through the downloader, super.img -> simg2img ->
        # lpunpack -> fsck.erofs, no FUSE); blobs-remote: the same through the GitHub Actions workflow
        # .github/workflows/blobs.yml (gh CLI, authenticated).
        blobs) HYOS_REQUIRED=(tar gzip od simg2img lpunpack fsck.erofs sha256sum md5sum jq curl aria2c yq cut sed find mktemp flock) ;;
        blobs-remote) HYOS_REQUIRED=(gh jq sha256sum mktemp flock) ;;
        # windows-share: scripts/windows_share.sh under WSL (the Windows folder for packages and artifacts);
        # actions-artifact: scripts/actions_artifact.sh (an Actions artifact, aria2c on the signed URL).
        windows-share) HYOS_REQUIRED=(wslpath cmd.exe fsutil.exe tar.exe certutil.exe readlink mkdir cp mv mktemp awk sha256sum cut tr grep) ;;
        actions-artifact) HYOS_REQUIRED=(git gh jq curl aria2c awk tr cut unzip tar sha256sum mktemp) ;;
        # blobs-samsung: a Samsung recipe (SOURCE=samsung): samloader -> firmware zip -> AP tar ->
        # super.img.lz4 -> lz4 -> simg2img -> lpunpack -> debugfs (ext4) or fsck.erofs, no FUSE.
        blobs-samsung) HYOS_REQUIRED=(samloader unzip tar lz4 od simg2img lpunpack debugfs fsck.erofs sha256sum cut sed find mktemp flock) ;;
        avb) HYOS_REQUIRED=("${HYOS_AVB[@]}" yq jq simg2img) ;;
        apex) HYOS_REQUIRED=("${HYOS_APK[@]}" "${HYOS_AVB[@]}" yq jq unzip zip perl od) ;;
        images) HYOS_REQUIRED=(mkfs.erofs dump.erofs mke2fs debugfs find uuidgen du cut sort stat sha256sum cp "${HYOS_AVB[@]}" yq jq) ;;
        tests) HYOS_REQUIRED=("${HYOS_TESTS[@]}") ;;
        kernel) HYOS_REQUIRED=("${HYOS_KERNEL[@]}") ;;
        port) HYOS_REQUIRED=(cp find sort awk sed mktemp readlink dirname touch rm mkdir cat du cut pgrep) ;;
        cil-filter) HYOS_REQUIRED=(bash perl mktemp mkdir rm cat readlink chmod mv) ;;
        audio-sources) HYOS_REQUIRED=(bash git mkdir flock mv rm perl) ;;
        audio-audit) HYOS_REQUIRED=(bash perl) ;;
        audio) HYOS_REQUIRED=("${HYOS_AUDIO[@]}") ;;
        audio-build) HYOS_REQUIRED=("${HYOS_AUDIO[@]}") ;;
        graphics) HYOS_REQUIRED=("${HYOS_GRAPHICS[@]}") ;;
        bootctl) HYOS_REQUIRED=("${HYOS_BOOTCTL[@]}") ;;
        vibrator) HYOS_REQUIRED=("${HYOS_VIBRATOR[@]}") ;;
        fingerprint-hal) HYOS_REQUIRED=("${HYOS_FPHAL[@]}") ;;
        face-hal) HYOS_REQUIRED=("${HYOS_FACEHAL[@]}") ;;
        camera) HYOS_REQUIRED=("${HYOS_CAMERA[@]}") ;;
        splash) HYOS_REQUIRED=("${HYOS_SPLASH[@]}") ;;
        wfd) HYOS_REQUIRED=("${HYOS_WFD[@]}") ;;
        extract) HYOS_REQUIRED=("${HYOS_EXTRACT[@]}" unzip md5sum mkdir mv rm flock avbroot) ;;
        extract-hyperos) HYOS_REQUIRED=("${HYOS_EXTRACT[@]}" mkdir mv rm flock avbroot) ;;
        extract-lineage) HYOS_REQUIRED=("${HYOS_EXTRACT[@]}" unzip brotli perl curl sha256sum mkdir mv rm flock avbroot) ;;
        all) HYOS_REQUIRED=(curl "${HYOS_HYPEROS[@]}" mktemp cp rm md5sum mkdir mv flock) ;;
        hyperos)
            HYOS_REQUIRED=("${HYOS_HYPEROS[@]}" mktemp cp rm)
            if [[ $action != list || $catalog == https://* ]]; then HYOS_REQUIRED+=(curl); fi
            [[ $action == list ]] || HYOS_REQUIRED+=(md5sum mkdir mv flock)
            ;;
        *) hyos_fail "Unknown group: $provider"; return 1 ;;
    esac
}

hyos_check_dependencies_full() {
    local provider=$1 action=${2:-check} catalog=${3:-https://catalog}
    local dependency details missing=0 incompatible=0
    hyos_dependencies_for "$provider" "$action" "$catalog" || return 1
    local -A checked=()
    local -a unique=()
    for dependency in "${HYOS_REQUIRED[@]}"; do
        [[ -z ${checked[$dependency]:-} ]] || continue
        checked[$dependency]=1
        unique+=("$dependency")
    done
    HYOS_REQUIRED=("${unique[@]}")
    printf 'Checking %d dependencies (%s/%s):\n' "${#HYOS_REQUIRED[@]}" "$provider" "$action" >&2
    for dependency in "${HYOS_REQUIRED[@]}"; do
        if ! hyos_command_ok "$dependency"; then
            printf '  [MISSING] %s\n' "$dependency" >&2
            missing=$((missing + 1))
        elif [[ $dependency == android-clang ]] && ! hyos_clang_ok; then
            printf '  [INCOMPATIBLE] android-clang: an intact Android %s package is required, including LLVM and libraries.\n' "$HYOS_ANDROID_CLANG_VERSION" >&2
            incompatible=$((incompatible + 1))
        elif [[ $dependency == android-ndk ]] && ! hyos_audio_ndk_ok; then
            printf '  [INCOMPATIBLE] android-ndk: an intact NDK %s with the ARM32 sysroot is required.\n' "$HYOS_AUDIO_NDK_VERSION" >&2
            incompatible=$((incompatible + 1))
        elif [[ $dependency == android-aidl ]] && ! hyos_audio_aidl_ok; then
            printf '  [INCOMPATIBLE] android-aidl: an intact SDK %s generator and runtime are required.\n' "$HYOS_AUDIO_AIDL_VERSION" >&2
            incompatible=$((incompatible + 1))
        elif [[ $dependency == mkfs.erofs ]] && ! hyos_tool_ok mkfs.erofs; then
            printf '  [INCOMPATIBLE] mkfs.erofs: erofs-utils with Android support is required (scripts/erofs_utils.sh).\n' >&2
            incompatible=$((incompatible + 1))
        elif [[ $dependency == yq ]]; then
            if details=$(yq --version 2>/dev/null) &&
                [[ $details == *mikefarah/yq* && $details == *'version v4.'* ]]; then
                printf '  [OK] %s\n' "$dependency" >&2
            else
                printf '  [INCOMPATIBLE] yq: v4 by Mike Farah (Go) is required.\n' >&2
                incompatible=$((incompatible + 1))
            fi
        else
            printf '  [OK] %s\n' "$dependency" >&2
        fi
    done
    printf 'Summary: %d checked, %d missing, %d incompatible.\n' "${#HYOS_REQUIRED[@]}" "$missing" "$incompatible" >&2
    if (( missing + incompatible > 0 )); then
        printf 'Run scripts/dependencies.sh install for the local tools; system prerequisites are listed in README.md.\n' >&2
        return 1
    fi
}

hyos_dependencies_key() {
    local digest location
    command -v sha256sum >/dev/null || return 1
    [[ -r $HYOS_ROOT/scripts/dependencies.sh ]] || return 1
    digest=$(sha256sum < "$HYOS_ROOT/scripts/dependencies.sh")
    location=$(printf '%s' "$HYOS_TOOLS_DIR" | sha256sum)
    HYOS_DEPS_CACHE="$HYOS_OUT_DIR/.cache/dependencies/${location%% *}"
    HYOS_DEPS_SHA=${digest%% *}
}
hyos_dependencies_cached() {
    [[ ${HYOS_DEPS_FORCE:-0} != 1 ]] || return 1
    hyos_dependencies_key || return 1
    local group=$1 file
    for file in "$HYOS_DEPS_CACHE/repository.done" "$HYOS_DEPS_CACHE/$group.done"; do
        [[ -f $file && $(< "$file") == "$HYOS_DEPS_SHA" ]] && return 0
    done
    return 1
}
hyos_check_dependencies() {
    local group=$1 details temporary
    # Before building/assembling, validate the whole catalog once.
    case "$group/${2:-}" in
        kernel/build|audio-build/build|graphics/build|bootctl/build|vibrator/build|fingerprint-hal/build|face-hal/build|camera/build|wfd/build)
            set -- repository build
            group=repository ;;
    esac
    hyos_dependencies_cached "$group" && return 0
    if details=$(hyos_check_dependencies_full "$@" 2>&1); then
        if [[ -n ${HYOS_RUN_LOG:-} ]]; then printf '%s\n' "$details" >> "$HYOS_RUN_LOG";
        else printf '%s\n' "$details" >&2; fi
        hyos_dependencies_key || return 0
        mkdir -p -- "$HYOS_DEPS_CACHE"
        temporary=$(mktemp "$HYOS_DEPS_CACHE/.check.XXXXXX")
        printf '%s\n' "$HYOS_DEPS_SHA" > "$temporary"
        mv -- "$temporary" "$HYOS_DEPS_CACHE/$group.done"
        [[ -z ${HYOS_RUN_LOG:-} ]] || printf 'Dependencies checked: %s.\n' "$group" >&2
    else
        printf '%s\n' "$details" >&2
        if hyos_dependencies_key; then
            rm -f -- "$HYOS_DEPS_CACHE/$group.done" "$HYOS_DEPS_CACHE/repository.done" "$HYOS_DEPS_CACHE/installed.done"
        fi
        return 1
    fi
}

hyos_dependency_asset() {
    local tool=$1 arch=$2 asset
    HYOS_ASSET_HASH='' HYOS_ASSET_URL=''
    case "$tool/$arch" in
        android-ndk/x86_64) HYOS_ASSET_HASH=$HYOS_AUDIO_NDK_SHA256 ;;
        android-ndk/*) hyos_fail 'The audio NDK requires a Linux x86_64 host.'; return 1 ;;
        android-clang/x86_64) HYOS_ASSET_HASH=$HYOS_ANDROID_CLANG_DIGEST ;;
        extreme-mkbootimg/x86_64) HYOS_ASSET_HASH=$HYOS_EXTREME_MKBOOTIMG_SHA256 ;;
        extreme-mkdtimg/x86_64) HYOS_ASSET_HASH=$HYOS_EXTREME_MKDTIMG_SHA256 ;;
        extreme-mkbootimg/*|extreme-mkdtimg/*) hyos_fail 'The original ExtremeKRNL tools require Linux x86_64.'; return 1 ;;
        android-clang/*) hyos_fail 'The original ExtremeKRNL Android Clang requires Linux x86_64.'; return 1 ;;
        updater/x86_64|updater/aarch64) HYOS_ASSET_HASH=28378c9dcae8a0e6035e5f90e66c2a128eab3cce2982e43aa33424542507664a ;;
        jq/x86_64) HYOS_ASSET_HASH=020468de7539ce70ef1bceaf7cde2e8c4f2ca6c3afb84642aabc5c97d9fc2a0d ;;
        jq/aarch64) HYOS_ASSET_HASH=6bc62f25981328edd3cfcfe6fe51b073f2d7e7710d7ef7fcdac28d4e384fc3d4 ;;
        yq/x86_64) HYOS_ASSET_HASH=129534601871538efe0ba4c5e62a34fb1d5f469bcb975c4fddeb467d82974973 ;;
        yq/aarch64) HYOS_ASSET_HASH=89f69310b61b68d1245065a1241d1fc843f7a36cd6103ffd77ad987613bd1b67 ;;
        samloader/x86_64) HYOS_ASSET_HASH=f6029dcce75b8a66acc1975529085c53903f7cdb35505e0ac0a973f2652480ff ;;
        samloader/aarch64) HYOS_ASSET_HASH=c17addb7693adc4a5f6b52eb2aa27a3398433ded980319b9dcd3cd9f7a6d267e ;;
        avbroot/x86_64) HYOS_ASSET_HASH=ca8e1e02bc33f5569d5228f312ce1351d0244fecd2d2163cb5a3c1a283a6e4a3 ;;
        avbroot/aarch64) HYOS_ASSET_HASH=d000788f403f2e51df81de5e0e7130559fd68b66e8832e60e344e31d123e69d6 ;;
        apktool/x86_64|apktool/aarch64) HYOS_ASSET_HASH=dbf930b076c6b9be08d57c449cacefc3bdd6b71ebd59b3066fc0e1f5b14f9423 ;;
        apksigner/x86_64|zipalign/x86_64|android-aidl37/x86_64) HYOS_ASSET_HASH=01af179347cbcd9c208b7f8171f7b21f6dd1d2f85bcd15e88caa51d5d7b86060 ;;
        android-aidl/x86_64|android-d8/x86_64) HYOS_ASSET_HASH=$HYOS_AUDIO_AIDL_SHA256 ;;
        apksigner/aarch64|zipalign/aarch64|android-aidl37/aarch64|android-aidl/aarch64|android-d8/aarch64) hyos_fail "The Android SDK build-tools only exist for Linux x86_64 ($tool)."; return 1 ;;
        *) hyos_fail "Binary not in the catalog: $tool/$arch"; return 1 ;;
    esac
    case $tool in
        android-ndk) HYOS_ASSET_URL=$HYOS_AUDIO_NDK_URL ;;
        android-clang) HYOS_ASSET_URL=$HYOS_ANDROID_CLANG_URL ;;
        extreme-mkbootimg|extreme-mkdtimg)
            HYOS_ASSET_URL="https://raw.githubusercontent.com/At30c/SSM_990v2BYEXTREME/$HYOS_EXTREMEKRNL_COMMIT/toolchain/${tool#extreme-}" ;;
        jq)
            [[ $arch == x86_64 ]] && asset=amd64 || asset=arm64
            HYOS_ASSET_URL="https://github.com/jqlang/jq/releases/download/jq-$HYOS_JQ_VERSION/jq-linux-$asset" ;;
        yq)
            [[ $arch == x86_64 ]] && asset=amd64 || asset=arm64
            HYOS_ASSET_URL="https://github.com/mikefarah/yq/releases/download/v$HYOS_YQ_VERSION/yq_linux_$asset" ;;
        updater)
            HYOS_ASSET_URL="https://raw.githubusercontent.com/salvogiangri/UN1CA/$HYOS_UPDATER_COMMIT/prebuilts/bootable/deprecated-ota/updater" ;;
        avbroot)
            asset="avbroot-$HYOS_AVBROOT_VERSION-$arch-unknown-linux-gnu.zip"
            HYOS_ASSET_URL="https://github.com/chenxiaolong/avbroot/releases/download/v$HYOS_AVBROOT_VERSION/$asset" ;;
        samloader)
            HYOS_ASSET_URL="https://github.com/topjohnwu/samloader-rs/releases/download/$HYOS_SAMLOADER_VERSION/samloader-v$HYOS_SAMLOADER_VERSION-linux-$arch.zip" ;;
        apktool)
            HYOS_ASSET_URL="https://github.com/iBotPeaches/Apktool/releases/download/v$HYOS_APKTOOL_VERSION/apktool_$HYOS_APKTOOL_VERSION.jar" ;;
        android-aidl|android-d8) HYOS_ASSET_URL=$HYOS_AUDIO_AIDL_URL ;;
        apksigner|zipalign|android-aidl37)
            HYOS_ASSET_URL="https://dl.google.com/android/repository/build-tools_r${HYOS_BUILD_TOOLS_VERSION%%.*}_linux.zip" ;;
    esac
}

hyos_install_tool() {
    local tool=$1 group=$2 arch=$3 destination staging checksum
    if [[ $tool == android-clang ]]; then hyos_install_android_clang "$arch"; return; fi
    if [[ $tool == android-ndk ]]; then hyos_install_audio_ndk "$arch"; return; fi
    local -a members=()
    hyos_dependency_asset "$tool" "$arch"
    destination="$HYOS_TOOLS_DIR/$group/bin/$tool"
    # The receipt identifies the version and architecture. Also checks the local binary.
    if [[ -x $destination && -f $destination.receipt ]]; then
        checksum=$(sha256sum < "$destination")
        if [[ $(< "$destination.receipt") == "$HYOS_ASSET_HASH ${checksum%% *}" ]]; then
            printf '[OK] %s already installed and verified at %s\n' "$tool" "$destination"
            return 0
        fi
    fi
    staging=$(mktemp -d "$HYOS_TOOLS_DIR/.install.XXXXXX")
    HYOS_STAGING=$staging
    # A package already downloaded to out/tools/downloads/<tool>/ is reused if its SHA-256 matches.
    local cached="$HYOS_TOOLS_DIR/downloads/$tool/${HYOS_ASSET_URL##*/}"
    checksum=$( [[ -f $cached ]] && sha256sum < "$cached" || true)
    if [[ ${checksum%% *} == "$HYOS_ASSET_HASH" ]]; then
        printf 'Reusing %s (SHA-256 verified)\n' "$cached"
        cp -- "$cached" "$staging/asset"
    else
        printf 'Downloading %s: %s\n' "$tool" "$HYOS_ASSET_URL"
        hyos_download "$staging/asset" "$HYOS_ASSET_URL"
    fi
    checksum=$(sha256sum < "$staging/asset")
    [[ ${checksum%% *} == "$HYOS_ASSET_HASH" ]] || { hyos_fail "Wrong SHA-256 for $tool."; return 1; }
    if [[ $tool == avbroot || $tool == samloader ]]; then
        # Extracts only the executable, without reproducing the ZIP file paths.
        mapfile -t members < <(unzip -Z1 "$staging/asset")
        local member found=''
        for member in "${members[@]}"; do
            if [[ ${member##*/} == "$tool" ]]; then
                [[ -z $found ]] || { hyos_fail 'ZIP contains duplicate executables.'; return 1; }
                found=$member
            fi
        done
        [[ -n $found ]] || { hyos_fail "Executable $tool missing from the ZIP."; return 1; }
        unzip -p "$staging/asset" "$found" > "$staging/binary"
    else
        mv -- "$staging/asset" "$staging/binary"
    fi
    chmod +x "$staging/binary"
    # The updater is arm64 (runs in the device's recovery), not on this computer.
    [[ $tool == updater || $tool == extreme-mkbootimg || $tool == extreme-mkdtimg ]] || "$staging/binary" --version
    checksum=$(sha256sum < "$staging/binary")
    printf '%s %s\n' "$HYOS_ASSET_HASH" "${checksum%% *}" > "$staging/receipt"
    mkdir -p -- "$HYOS_TOOLS_DIR/$group/bin"
    mv -- "$staging/binary" "$destination"
    mv -- "$staging/receipt" "$destination.receipt"
    rm -rf -- "$staging"
    HYOS_STAGING=''
}

# The package must be validated as a whole: clang.real, LLVM, libc++ and links.
hyos_clang_digest() {
    (cd -- "$1" && {
        find . -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
        find . -type l -printf '%P -> %l\n' | LC_ALL=C sort
    }) | sha256sum | cut -c1-64
}

hyos_clang_ok() {
    local receipt="$HYOS_TOOLS_DIR/kernel/bin/android-clang.receipt" asset digest tool
    [[ -f $receipt && -d $HYOS_CLANG_DIR ]] || return 1
    # Receipt: "<archive or pin> <tree digest>"; only the tree digest decides (installs from before
    # 07/12/2026 carry the old archive hash in the first field).
    read -r asset digest < "$receipt"
    [[ $digest == "$HYOS_ANDROID_CLANG_DIGEST" ]] || return 1
    for tool in clang clang++ ld.lld llvm-ar llvm-nm llvm-objcopy llvm-objdump llvm-readelf llvm-strip; do
        [[ -x $HYOS_CLANG_DIR/bin/$tool ]] || return 1
    done
    [[ -f $HYOS_CLANG_DIR/lib64/libc++.so.1 ]] || return 1
    [[ $(hyos_clang_digest "$HYOS_CLANG_DIR") == "$digest" ]]
}

hyos_install_android_clang() {
    local arch=$1 cached checksum staging digest
    hyos_dependency_asset android-clang "$arch" || return 1
    if hyos_clang_ok; then printf '[OK] Android Clang %s intact at %s\n' "$HYOS_ANDROID_CLANG_VERSION" "$HYOS_CLANG_DIR"; return 0; fi
    cached="$HYOS_TOOLS_DIR/downloads/android-clang/${HYOS_ASSET_URL##*/}"
    mkdir -p -- "${cached%/*}"
    # A cached archive is reused when it is a complete gzip; its content is checked below anyway.
    if ! { [[ -f $cached ]] && gzip -t -- "$cached" 2>/dev/null; }; then
        curl --fail --location --proto '=https' --proto-redir '=https' --retry 3 \
            --connect-timeout 30 --output "$cached.part" "$HYOS_ASSET_URL" || return 1
        gzip -t -- "$cached.part" 2>/dev/null ||
            { hyos_fail 'Corrupted android-clang download (not a complete gzip archive).'; return 1; }
        mv -- "$cached.part" "$cached"
    fi
    staging=$(mktemp -d "$HYOS_TOOLS_DIR/.install.XXXXXX")
    HYOS_STAGING=$staging
    tar -xzf "$cached" -C "$staging" || return 1
    # Content check before running anything from the package.
    digest=$(hyos_clang_digest "$staging")
    if [[ $digest != "$HYOS_ANDROID_CLANG_DIGEST" ]]; then
        rm -f -- "$cached"
        hyos_fail "Wrong content for android-clang (tree digest $digest, expected $HYOS_ANDROID_CLANG_DIGEST)."
        return 1
    fi
    [[ -f $staging/lib64/libc++.so.1 ]] || { hyos_fail 'libc++ runtime missing from the Clang package.'; return 1; }
    "$staging/bin/clang" --version || return 1
    mkdir -p -- "$HYOS_TOOLS_DIR/kernel/bin"
    [[ ! -e $HYOS_CLANG_DIR ]] || mv -- "$HYOS_CLANG_DIR" "$staging/previous-install"
    mv -- "$staging" "$HYOS_CLANG_DIR"
    # The previous install is not part of the new package nor of its receipt.
    [[ ! -d $HYOS_CLANG_DIR/previous-install ]] || rm -rf -- "$HYOS_CLANG_DIR/previous-install"
    HYOS_STAGING=''
    printf '#!/usr/bin/env bash\nexec "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/clang-%s/bin/clang" "$@"\n' \
        "$HYOS_ANDROID_CLANG_VERSION" > "$HYOS_TOOLS_DIR/kernel/bin/android-clang"
    chmod +x "$HYOS_TOOLS_DIR/kernel/bin/android-clang"
    printf '%s %s\n' "$HYOS_ASSET_HASH" "$digest" > "$HYOS_TOOLS_DIR/kernel/bin/android-clang.receipt"
    hyos_clang_ok || { hyos_fail 'Clang installation does not match.'; return 1; }
}

hyos_audio_ndk_ok() {
    local receipt="$HYOS_TOOLS_DIR/audio/bin/android-ndk.receipt" asset digest file
    local tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
    [[ -f $receipt && -x $tc/bin/${HYOS_AUDIO_TARGET_TRIPLE}${HYOS_AUDIO_TARGET_API}-clang++ &&
       -f $tc/sysroot/usr/lib/arm-linux-androideabi/$HYOS_AUDIO_TARGET_API/libc.so &&
       -f $tc/sysroot/usr/include/c++/v1/vector ]] || return 1
    for file in "${HYOS_AUDIO_SYSROOT_FILES[@]}"; do [[ -f $tc/sysroot/$file ]] || return 1; done
    read -r asset digest < "$receipt"
    [[ $asset == "$HYOS_AUDIO_NDK_SHA256" &&
       $(hyos_clang_digest "$HYOS_AUDIO_NDK_DIR") == "$digest" ]]
}

hyos_install_audio_ndk() {
    local arch=$1 cache staging digest
    hyos_dependency_asset android-ndk "$arch" || return 1
    if hyos_audio_ndk_ok; then printf '[OK] Audio NDK intact.\n'; return 0; fi
    [[ ! -e $HYOS_AUDIO_NDK_DIR ]] || {
        hyos_fail "Existing mismatching NDK preserved: $HYOS_AUDIO_NDK_DIR"; return 1;
    }
    cache="$HYOS_TOOLS_DIR/downloads/android-ndk/${HYOS_ASSET_URL##*/}"
    mkdir -p -- "$HYOS_TOOLS_DIR/audio/bin" "${cache%/*}"
    staging=$(mktemp -d "$HYOS_TOOLS_DIR/.ndk.XXXXXX"); HYOS_STAGING=$staging
    digest=$( [[ -f $cache ]] && sha256sum < "$cache" || true)
    if [[ ${digest%% *} != "$HYOS_ASSET_HASH" ]]; then
        hyos_download "$staging/asset.zip" "$HYOS_ASSET_URL"
        digest=$(sha256sum < "$staging/asset.zip")
        [[ ${digest%% *} == "$HYOS_ASSET_HASH" ]] || { hyos_fail 'Wrong SHA-256 for the audio NDK.'; return 1; }
        mv -- "$staging/asset.zip" "$cache"
    fi
    # Only toolchain/sysroot and metadata; does not install ndk-build or Python scripts.
    unzip -q "$cache" "android-ndk-$HYOS_AUDIO_NDK_VERSION/toolchains/llvm/prebuilt/linux-x86_64/*" \
        "android-ndk-$HYOS_AUDIO_NDK_VERSION/source.properties" \
        "android-ndk-$HYOS_AUDIO_NDK_VERSION/NOTICE*" -d "$staging"
    mv -- "$staging/android-ndk-$HYOS_AUDIO_NDK_VERSION" "$HYOS_AUDIO_NDK_DIR"
    digest=$(hyos_clang_digest "$HYOS_AUDIO_NDK_DIR")
    printf '#!/usr/bin/env bash\nexec "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/ndk-%s/toolchains/llvm/prebuilt/linux-x86_64/bin/%s%s-clang++" "$@"\n' \
        "$HYOS_AUDIO_NDK_VERSION" "$HYOS_AUDIO_TARGET_TRIPLE" "$HYOS_AUDIO_TARGET_API" \
        > "$HYOS_TOOLS_DIR/audio/bin/android-ndk"
    chmod +x "$HYOS_TOOLS_DIR/audio/bin/android-ndk"
    printf '%s %s\n' "$HYOS_ASSET_HASH" "$digest" > "$HYOS_TOOLS_DIR/audio/bin/android-ndk.receipt"
    rm -rf -- "$staging"; HYOS_STAGING=''
    hyos_audio_ndk_ok || { hyos_fail 'Audio NDK does not match after installing.'; return 1; }
}

# Group 8: tools made of more than one file (jar + launcher script; zipalign with the
# build-tools libc++, found through RUNPATH $ORIGIN/lib64). Layout in
# out/tools/apk/: lib/ (jars), build-tools-<version>/ (partial SDK copy) and bin/
# (launcher scripts). The downloaded package stays in out/tools/downloads/apk-tools/ and is
# reused if its SHA-256 matches (apksigner and zipalign come from the same zip).
hyos_apk_files() { # installed files of each tool (base: out/tools/apk)
    case $1 in
        apktool) printf '%s\n' "lib/apktool_$HYOS_APKTOOL_VERSION.jar" bin/apktool ;;
        apksigner) printf '%s\n' "build-tools-$HYOS_BUILD_TOOLS_VERSION/lib/apksigner.jar" bin/apksigner ;;
        zipalign) printf '%s\n' "build-tools-$HYOS_BUILD_TOOLS_VERSION/zipalign" \
            "build-tools-$HYOS_BUILD_TOOLS_VERSION/lib64/libc++.so" bin/zipalign ;;
        android-aidl) printf '%s\n' "build-tools-$HYOS_AUDIO_AIDL_VERSION/aidl" \
            "build-tools-$HYOS_AUDIO_AIDL_VERSION/lib64/libc++.so" bin/android-aidl ;;
        android-aidl37) printf '%s\n' "build-tools-$HYOS_BUILD_TOOLS_VERSION/aidl" \
            "build-tools-$HYOS_BUILD_TOOLS_VERSION/lib64/libc++.so" bin/android-aidl37 ;;
        android-d8) printf '%s\n' "build-tools-$HYOS_AUDIO_AIDL_VERSION/lib/d8.jar" bin/android-d8 ;;
    esac
}
hyos_apk_digest() { # SHA-256 of the set of installed files
    local base=$1 tool=$2 file
    while read -r file; do [[ -f $base/$file ]] || return 1; sha256sum < "$base/$file"; done < <(hyos_apk_files "$tool") |
        sha256sum | cut -c1-64
}
hyos_audio_aidl_ok() {
    local digest receipt="$HYOS_TOOLS_DIR/apk/bin/android-aidl.receipt"
    [[ -f $receipt ]] || return 1
    digest=$(hyos_apk_digest "$HYOS_TOOLS_DIR/apk" android-aidl) || return 1
    [[ $(< "$receipt") == "$HYOS_AUDIO_AIDL_SHA256/$HYOS_APK_LAYOUT $digest" ]]
}
# Version of the installed layout (launcher scripts); changing it forces a reinstall.
HYOS_APK_LAYOUT=2
hyos_install_apk_tool() {
    local tool=$1 arch=$2 base="$HYOS_TOOLS_DIR/apk" cache="$HYOS_TOOLS_DIR/downloads/apk-tools"
    local staging asset digest checksum bt="build-tools-$HYOS_BUILD_TOOLS_VERSION" member
    local archive_root="android-${HYOS_BUILD_TOOLS_VERSION%%.*}.0"
    if [[ $tool == android-aidl || $tool == android-d8 ]]; then
        bt="build-tools-$HYOS_AUDIO_AIDL_VERSION"
        archive_root=$HYOS_AUDIO_AIDL_ARCHIVE_ROOT
    fi
    hyos_dependency_asset "$tool" "$arch" || return 1
    if [[ -f $base/bin/$tool.receipt ]] && digest=$(hyos_apk_digest "$base" "$tool") &&
        [[ $(< "$base/bin/$tool.receipt") == "$HYOS_ASSET_HASH/$HYOS_APK_LAYOUT $digest" ]]; then
        printf '[OK] %s already installed and verified at %s\n' "$tool" "$base/bin/$tool"
        return 0
    fi
    asset="$cache/${HYOS_ASSET_URL##*/}"
    mkdir -p -- "$cache"
    checksum=$( [[ -f $asset ]] && sha256sum < "$asset" || true)
    if [[ ${checksum%% *} == "$HYOS_ASSET_HASH" ]]; then
        printf 'Reusing %s (SHA-256 verified)\n' "$asset"
    else
        staging=$(mktemp -d "$HYOS_TOOLS_DIR/.install.XXXXXX"); HYOS_STAGING=$staging
        printf 'Downloading %s: %s\n' "$tool" "$HYOS_ASSET_URL"
        hyos_download "$staging/asset" "$HYOS_ASSET_URL"
        checksum=$(sha256sum < "$staging/asset")
        [[ ${checksum%% *} == "$HYOS_ASSET_HASH" ]] || { hyos_fail "Wrong SHA-256 for $tool."; return 1; }
        mv -- "$staging/asset" "$asset"
        rm -rf -- "$staging"; HYOS_STAGING=''
    fi
    staging=$(mktemp -d "$HYOS_TOOLS_DIR/.install.XXXXXX"); HYOS_STAGING=$staging
    mkdir -p -- "$staging/bin"
    case $tool in
        apktool)
            mkdir -p -- "$staging/lib"
            cp -- "$asset" "$staging/lib/apktool_$HYOS_APKTOOL_VERSION.jar"
            printf '#!/usr/bin/env bash\n# apktool %s (HyOS990, scripts/dependencies.sh)\nexec java -Xmx4g -jar "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/lib/apktool_%s.jar" "$@"\n' \
                "$HYOS_APKTOOL_VERSION" "$HYOS_APKTOOL_VERSION" > "$staging/bin/apktool" ;;
        apksigner|zipalign|android-aidl|android-aidl37|android-d8)
            # Extracts only the needed members, without reproducing the zip paths.
            for member in $(hyos_apk_files "$tool" | grep -v '^bin/'); do
                mkdir -p -- "$staging/${member%/*}"
                unzip -p "$asset" "$archive_root/${member#"$bt/"}" > "$staging/$member" ||
                    { hyos_fail "Member missing from build-tools: $member"; return 1; }
            done
            if [[ $tool == apksigner ]]; then
                printf '#!/usr/bin/env bash\n# apksigner from build-tools %s (HyOS990, scripts/dependencies.sh)\n# Java 22+: allows Conscrypt native access (avoids warnings on every run).\nopts=(); v=$(java -version 2>&1 | sed -n %s); [[ $v =~ ^[0-9]+$ ]] && (( v >= 22 )) && opts=(--enable-native-access=ALL-UNNAMED)\nexec java "${opts[@]}" -jar "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/%s/lib/apksigner.jar" "$@"\n' \
                    "$HYOS_BUILD_TOOLS_VERSION" "'1s/.*version \"\\([0-9]*\\).*/\\1/p'" "$bt" > "$staging/bin/apksigner"
            elif [[ $tool == zipalign ]]; then
                chmod +x "$staging/$bt/zipalign"
                printf '#!/usr/bin/env bash\n# zipalign from build-tools %s (HyOS990, scripts/dependencies.sh)\nexec "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/%s/zipalign" "$@"\n' \
                    "$HYOS_BUILD_TOOLS_VERSION" "$bt" > "$staging/bin/zipalign"
            elif [[ $tool == android-d8 ]]; then
                printf '#!/usr/bin/env bash\n# d8 from build-tools %s (HyOS990, scripts/dependencies.sh)\nexec java -cp "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/%s/lib/d8.jar" com.android.tools.r8.D8 "$@"\n' \
                    "$HYOS_AUDIO_AIDL_VERSION" "$bt" > "$staging/bin/android-d8"
            else
                chmod +x "$staging/$bt/aidl"
                printf '#!/usr/bin/env bash\n# AIDL generator from the SDK pinned in the catalog.\nexec "$(cd -- "${BASH_SOURCE[0]%%/*}/.." && pwd)/%s/aidl" "$@"\n' \
                    "$bt" > "$staging/bin/$tool"
            fi ;;
    esac
    chmod +x "$staging/bin/$tool"
    case $tool in
        apktool) "$staging/bin/apktool" --version ;;
        apksigner) "$staging/bin/apksigner" --version ;;
        android-aidl|android-aidl37)
            # --version sets the interface version; it does not query the compiler's.
            checksum=$("$staging/bin/$tool" --help 2>&1 || true)
            [[ $checksum == *'--lang={java|cpp|ndk|rust}'* ]] || {
                hyos_fail 'The AIDL generator does not run or is incompatible.'; return 1;
            } ;;
        android-d8)
            checksum=$("$staging/bin/android-d8" --version 2>&1 || true)
            [[ $checksum == *D8* ]] || { hyos_fail 'd8 does not run.'; return 1; } ;;
        zipalign) # without arguments, shows usage and exits with code 2
            checksum=$("$staging/bin/zipalign" 2>&1 || true)
            [[ $checksum == *'Zip alignment utility'* ]] || { hyos_fail 'zipalign does not run.'; return 1; } ;;
    esac
    digest=$(hyos_apk_digest "$staging" "$tool")
    mkdir -p -- "$base"
    (cd -- "$staging" && find . -type f) | while read -r member; do
        mkdir -p -- "$base/$(dirname -- "$member")"; mv -f -- "$staging/$member" "$base/$member"
    done
    printf '%s %s\n' "$HYOS_ASSET_HASH/$HYOS_APK_LAYOUT" "$digest" > "$base/bin/$tool.receipt"
    rm -rf -- "$staging"; HYOS_STAGING=''
}

hyos_group_tools() {
    local group
    case $1 in
        system) printf '%s\n' "${HYOS_SYSTEM[@]}" ;;
        hyperos) printf '%s\n' "${HYOS_HYPEROS[@]}" aria2c ;;
        extract) printf '%s\n' "${HYOS_EXTRACT[@]}" ;;
        tests) printf '%s\n' "${HYOS_TESTS[@]}" ;;
        kernel) printf '%s\n' "${HYOS_KERNEL[@]}" ;;
        package) printf '%s\n' "${HYOS_PACKAGE[@]}" ;;
        apk) printf '%s\n' "${HYOS_APK[@]}" ;;
        avb) printf '%s\n' "${HYOS_AVB[@]}" ;;
        audio) printf '%s\n' "${HYOS_AUDIO[@]}" ;;
        graphics) printf '%s\n' "${HYOS_GRAPHICS[@]}" ;;
        bootctl) printf '%s\n' "${HYOS_BOOTCTL[@]}" ;;
        vibrator) printf '%s\n' "${HYOS_VIBRATOR[@]}" ;;
        fingerprint-hal) printf '%s\n' "${HYOS_FPHAL[@]}" ;;
        face-hal) printf '%s\n' "${HYOS_FACEHAL[@]}" ;;
        camera) printf '%s\n' "${HYOS_CAMERA[@]}" ;;
        splash) printf '%s\n' "${HYOS_SPLASH[@]}" ;;
        wfd) printf '%s\n' "${HYOS_WFD[@]}" ;;
        fingerprint-test) printf '%s\n' "${HYOS_APK[@]}" adb mktemp javac android-d8 ;;
        adb-wifi) printf '%s\n' adb awk sed mkdir ;;
        device-check) printf '%s\n' adb awk sed grep mkdir date diff ;;
        ota-payload) printf "%s\n" "${HYOS_OTA_PAYLOAD[@]}" ;;
        ota-updater) printf '%s\n' "${HYOS_APK[@]}" unzip zip mktemp javac android-d8 ;;
        ota-publish) printf '%s\n' unzip jq split md5sum stat ln mktemp gh ;;
        ota-base) printf '%s\n' curl jq perl xz bzip2 md5sum sha256sum stat cut awk mktemp dump.erofs ;;
        lpa-global) printf '%s\n' tar gzip od simg2img lpunpack fsck.erofs sha256sum cut sed find mktemp jq ;;
        wsl) printf '%s\n' tar gzip curl sha256sum go awk sed mktemp ;;
        blobs) printf '%s\n' tar gzip od simg2img lpunpack fsck.erofs sha256sum md5sum jq curl aria2c yq cut sed find mktemp flock ;;
        blobs-remote) printf '%s\n' gh jq sha256sum mktemp flock ;;
        windows-share) printf '%s\n' wslpath cmd.exe fsutil.exe tar.exe certutil.exe readlink mkdir cp mv mktemp awk sha256sum cut tr grep ;;
        actions-artifact) printf '%s\n' git gh jq curl aria2c awk tr cut unzip tar sha256sum mktemp ;;
        blobs-samsung) printf '%s\n' samloader unzip tar lz4 od simg2img lpunpack debugfs fsck.erofs sha256sum cut sed find mktemp flock ;;
        images) printf '%s\n' mkfs.erofs dump.erofs mke2fs debugfs find uuidgen du cut sort stat sha256sum cp "${HYOS_AVB[@]}" yq jq ;;
        all) for group in system hyperos extract tests kernel package apk avb audio graphics bootctl vibrator fingerprint-hal face-hal camera wfd images ota-updater ota-payload ota-base lpa-global blobs splash; do hyos_group_tools "$group"; done ;;
    esac
}

# LLVM tools are also accepted with a version suffix (llvm-ar-21, ld.lld-21),
# as Ubuntu installs them with clang-NN/lld-NN; the highest suffix is used.
hyos_llvm_versioned() {
    local tool=$1 dir candidate best=''
    [[ $tool == llvm-* || $tool == ld.lld || $tool == clang ]] || return 1
    local IFS=:
    for dir in $PATH; do
        for candidate in "$dir/$tool"-[0-9]*; do
            [[ -x $candidate && ${candidate##*-} =~ ^[0-9]+$ ]] || continue
            [[ -n $best && ${best##*-} -ge ${candidate##*-} ]] || best=$candidate
        done
    done
    [[ -n $best ]] && printf '%s' "$best"
}

hyos_command_ok() {
    if [[ " ${HYOS_AUDIO_DEV_PACKAGES[*]} " == *" $1 "* ]]; then
        [[ $(dpkg-query -W -f='${Status}' "$1" 2>/dev/null) == 'install ok installed' ]]
    else
        command -v "$1" >/dev/null || hyos_llvm_versioned "$1" >/dev/null
    fi
}

hyos_apt_available() { command -v apt-get >/dev/null && command -v dpkg-query >/dev/null; }

# Tool present and compatible (yq must be Mike Farah's v4).
hyos_tool_ok() {
    local details
    if [[ $1 == android-clang ]]; then hyos_clang_ok; return; fi
    if [[ $1 == android-ndk ]]; then hyos_audio_ndk_ok; return; fi
    if [[ $1 == android-aidl ]]; then hyos_audio_aidl_ok; return; fi
    hyos_command_ok "$1" || return 1
    # apt's mkfs.erofs lacks Android support; only the one from scripts/erofs_utils.sh counts.
    if [[ $1 == mkfs.erofs ]]; then mkfs.erofs --help 2>&1 | grep -q -- '--fs-config-file'; return; fi
    # apktool 3 requires Java 17 or newer.
    if [[ $1 == java ]]; then
        details=$(java -version 2>&1 | sed -n '1s/.*version "\([0-9]*\).*/\1/p')
        [[ $details =~ ^[0-9]+$ ]] && (( details >= 17 )); return
    fi
    [[ $1 != yq ]] && return 0
    details=$(yq --version 2>/dev/null) && [[ $details == *mikefarah/yq* && $details == *'version v4.'* ]]
}

# Effective source: apt:<package>, local:<group>, source:<project> or manual:<package>.
# Windows built-ins reached through WSL interop (scripts/windows_share.sh, scripts/actions_artifact.sh):
# nothing to install; the windows-share group is only checked under WSL.
declare -A HYOS_WINDOWS=(
    [wslpath]="WSL (wslpath)" [cmd.exe]=Windows [fsutil.exe]=Windows [tar.exe]="Windows (1803 or later)" [certutil.exe]=Windows
)

hyos_tool_origin() {
    local tool=$1
    if [[ -n ${HYOS_APT[$tool]:-} ]] && hyos_apt_available; then
        printf 'apt:%s' "${HYOS_APT[$tool]}"
    elif [[ -n ${HYOS_SOURCE[$tool]:-} ]]; then
        printf 'source:%s' "${HYOS_SOURCE[$tool]}"
    elif [[ -n ${HYOS_LOCAL[$tool]:-} ]]; then
        printf 'local:%s' "${HYOS_LOCAL[$tool]}"
    else
        printf 'manual:%s' "${HYOS_APT[$tool]:-${HYOS_WINDOWS[$tool]:-?}}"
    fi
}

hyos_add_unique() {
    local -n list=$1
    [[ " ${list[*]} " == *" $2 "* ]] || list+=("$2")
}

# Works out what the group is missing and where it will come from, without changing anything.
hyos_plan() {
    local tool origin package
    local -A seen=()
    HYOS_PLAN_AUDIO=0
    [[ $1 != audio && $1 != all ]] || HYOS_PLAN_AUDIO=1
    HYOS_PLAN_APT=() HYOS_PLAN_SOURCE=() HYOS_PLAN_MANUAL=() HYOS_PLAN_LOCAL=() HYOS_PLAN_MISSING=()
    while read -r tool; do
        [[ -n $tool && -z ${seen[$tool]:-} ]] || continue
        seen[$tool]=1
        origin=$(hyos_tool_origin "$tool")
        # Local tools are always checked against their receipt, even when present.
        [[ $origin != local:* ]] || hyos_add_unique HYOS_PLAN_LOCAL "$tool"
        hyos_tool_ok "$tool" && continue
        HYOS_PLAN_MISSING+=("$tool")
        case $origin in
            apt:*) hyos_add_unique HYOS_PLAN_APT "${origin#apt:}" ;;
            source:*) hyos_add_unique HYOS_PLAN_SOURCE "${origin#source:}" ;;
            manual:*) hyos_add_unique HYOS_PLAN_MANUAL "$tool (package ${origin#manual:})" ;;
        esac
    done < <(hyos_group_tools "$1")
    local -a build_apt=()
    if [[ " ${HYOS_PLAN_SOURCE[*]} " == *' erofs-utils '* ]]; then
        mapfile -t build_apt < <("$HYOS_ROOT/scripts/erofs_utils.sh" --build-deps)
        for package in "${build_apt[@]}"; do
            if hyos_apt_available; then
                dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || \
                    hyos_add_unique HYOS_PLAN_APT "$package"
            fi
        done
    fi
    if [[ " ${HYOS_PLAN_SOURCE[*]} " == *' android-tools '* ]]; then
        # Build packages declared by the android-tools script itself.
        local -a build_apt=()
        mapfile -t build_apt < <("$HYOS_ROOT/scripts/android_tools.sh" --build-deps)
        for package in "${build_apt[@]}"; do
            if hyos_apt_available; then
                dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || \
                    hyos_add_unique HYOS_PLAN_APT "$package"
            fi
        done
    fi
}

hyos_print_plan() {
    printf 'Missing or incompatible: %s\n' "${HYOS_PLAN_MISSING[*]:-none}"
    printf 'apt packages to install: %s\n' "${HYOS_PLAN_APT[*]:-none}"
    printf 'Local tools to check or download: %s\n' "${HYOS_PLAN_LOCAL[*]:-none}"
    printf 'Projects to build: %s\n' "${HYOS_PLAN_SOURCE[*]:-none}"
    if (( ${HYOS_PLAN_AUDIO:-0} )); then
        printf 'Audio sources to prepare and audit: %d partial projects, with pinned commits.\n' "${#HYOS_AUDIO_SOURCE_PROJECTS[@]}"
    fi
    if (( ${#HYOS_PLAN_MANUAL[@]} )); then
        printf 'No automatic installation (apt unavailable): %s\n' "${HYOS_PLAN_MANUAL[*]}"
    fi
}

hyos_install_apt() {
    (( $# )) || return 0
    local -a sudo=()
    if (( EUID != 0 )); then
        command -v sudo >/dev/null || { hyos_fail 'sudo missing: run as root to install the apt packages.'; return 1; }
        sudo=(sudo)
        # Run without a terminal (e.g. automation): sudo -A with SUDO_ASKPASS.
        [[ -z ${SUDO_ASKPASS:-} ]] || sudo=(sudo -A)
    fi
    printf 'Installing with apt (may ask for the sudo password): %s\n' "$*"
    "${sudo[@]}" env DEBIAN_FRONTEND=noninteractive apt-get update
    "${sudo[@]}" env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "$@"
}

# The android-tools build lives in scripts/android_tools.sh, derived from
# UN1CA's external/make.sh (author and GPL-3.0-or-later license preserved).
hyos_build_android_tools() {
    "$HYOS_ROOT/scripts/android_tools.sh"
}

hyos_dependencies_main() {
    local action=${1:---help} group=${2:-all} os arch tool check_group
    [[ $# -le 2 ]] || { hyos_fail 'Too many arguments.'; return 1; }
    case $group in all|system|hyperos|extract|tests|kernel|package|apk|avb|audio|graphics|bootctl|vibrator|fingerprint-hal|face-hal|camera|wfd|fingerprint-test|adb-wifi|device-check|ota-payload|ota-updater|ota-publish|ota-base|lpa-global|blobs|blobs-remote|blobs-samsung|wsl|images|splash) ;; *) hyos_fail "Unknown group: $group"; return 1 ;; esac
    check_group=$group
    [[ $group != all ]] || check_group=repository
    case $action in
        check-build)
            hyos_check_dependencies repository build
            return ;;
        --help|-h)
            printf 'Usage: scripts/dependencies.sh <list|check|plan|install> [all|system|hyperos|extract|tests|kernel|package|apk|avb|audio|graphics|bootctl|vibrator|fingerprint-hal|face-hal|camera|wfd|fingerprint-test|adb-wifi|device-check|ota-payload|ota-updater|ota-publish|ota-base|lpa-global|blobs|blobs-remote|blobs-samsung|wsl|images|splash]\n'
            printf 'install uses apt (with sudo) first; yq, updater, apktool, apksigner, zipalign and avbroot come from pinned downloads into out/tools/;\n'
            printf 'lpunpack and lpmake are built from the pinned android-tools. HYOS_OUT_DIR or HYOS_TOOLS_DIR change the destination.\n'
            return 0 ;;
        list)
            local name
            local -a listed_groups=(system hyperos extract tests kernel package apk avb audio graphics bootctl vibrator fingerprint-hal face-hal camera wfd)
            [[ $group == all ]] || listed_groups=("$group")
            for name in "${listed_groups[@]}"; do
                case $name in
                    system) printf 'Group 1 — System:\n' ;;
                    hyperos) printf 'Group 3 — HyperOS:\n' ;;
                    extract) printf 'Group 4 — Extraction:\n' ;;
                    tests) printf 'Group 5 — Tests:\n' ;;
                    kernel) printf 'Group 6 — Kernel:\n' ;;
                    package) printf 'Group 7 — Images and packages:\n' ;;
                    apk) printf 'Group 8 — APK and signing:\n' ;;
                    avb) printf 'Group 9 — AVB:\n' ;;
                    audio) printf 'Group 10 — HIDL audio build:\n' ;;
                    graphics) printf 'Group 11 — AIDL graphics chain:\n' ;;
                    bootctl) printf 'Group 15 — AOSP boot control HAL:\n' ;;
                    vibrator) printf 'Group 16 — HyOS990 vibrator HAL:\n' ;;
                    fingerprint-hal) printf 'Group 17 — HyOS990 fingerprint HAL:\n' ;;
                    face-hal) printf 'Group 20 — HyOS990 face HAL:\n' ;;
                    camera) printf 'Group 18 — HyOS990 camera module wrapper:\n' ;;
                    wfd) printf 'Group 19 — HyOS990 Wi-Fi Display source session:\n' ;;
                esac
                while read -r tool; do
                    printf '  - %s (%s)\n' "$tool" "$(hyos_tool_origin "$tool")"
                done < <(hyos_group_tools "$name")
            done
            return 0 ;;
        check)
            local HYOS_DEPS_FORCE=1
            hyos_check_dependencies "$check_group" check-deps
            return ;;
        plan)
            hyos_plan "$group"
            hyos_print_plan
            return 0 ;;
        install) ;;
        *) hyos_fail "Unknown action: $action"; return 1 ;;
    esac
    if hyos_dependencies_key && [[ $group == all && ${HYOS_DEPS_FORCE:-0} != 1 && -f $HYOS_DEPS_CACHE/installed.done &&
          $(< "$HYOS_DEPS_CACHE/installed.done") == "$HYOS_DEPS_SHA" ]]; then
        printf 'Dependencies already checked for this catalog.\n'
        return 0
    fi
    hyos_plan "$group"
    hyos_print_plan
    if (( ${#HYOS_PLAN_MANUAL[@]} )); then
        hyos_fail "Install manually with the distribution package manager: ${HYOS_PLAN_MANUAL[*]}"
        return 1
    fi
    hyos_install_apt "${HYOS_PLAN_APT[@]}"
    if (( ${#HYOS_PLAN_LOCAL[@]} )); then
        os=$(uname -s) arch=$(uname -m)
        [[ $os == Linux && ( $arch == x86_64 || $arch == aarch64 ) ]] || {
            hyos_fail "Unsupported platform: $os/$arch. Use Linux x86_64 or aarch64."; return 1;
        }
        mkdir -p -- "$HYOS_TOOLS_DIR"
        exec {HYOS_INSTALL_LOCK}> "$HYOS_TOOLS_DIR/.install.lock"
        flock -n "$HYOS_INSTALL_LOCK" || { hyos_fail 'Another installer is running.'; return 1; }
        for tool in "${HYOS_PLAN_LOCAL[@]}"; do
            if [[ ${HYOS_LOCAL[$tool]} == apk ]]; then hyos_install_apk_tool "$tool" "$arch"
            else hyos_install_tool "$tool" "${HYOS_LOCAL[$tool]}" "$arch"; fi
        done
    fi
    [[ " ${HYOS_PLAN_SOURCE[*]} " != *' android-tools '* ]] || hyos_build_android_tools
    [[ " ${HYOS_PLAN_SOURCE[*]} " != *' erofs-utils '* ]] || "$HYOS_ROOT/scripts/erofs_utils.sh"
    hyos_check_dependencies "$check_group" install || return 1
    if [[ $group == audio || $group == graphics || $group == bootctl || $group == vibrator || $group == fingerprint-hal || $group == face-hal || $group == camera || $group == wfd || $group == all ]]; then
        if [[ -n ${HYOS_RUN_LOG:-} ]]; then
            printf 'Preparing and checking audio sources...\n'
            if ! bash "$HYOS_ROOT/scripts/audio_sources.sh" prepare >> "$HYOS_RUN_LOG" 2>&1 ||
               ! bash "$HYOS_ROOT/scripts/audio_dependencies.sh" >> "$HYOS_RUN_LOG" 2>&1; then
                hyos_fail "Audio preparation failed; see $HYOS_RUN_LOG"; return 1
            fi
        else
            bash "$HYOS_ROOT/scripts/audio_sources.sh" prepare || return 1
            bash "$HYOS_ROOT/scripts/audio_dependencies.sh" || return 1
        fi
    fi
    if [[ $group == all ]]; then
        hyos_dependencies_key
        mkdir -p -- "$HYOS_DEPS_CACHE"
        printf '%s\n' "$HYOS_DEPS_SHA" > "$HYOS_DEPS_CACHE/installed.done"
    fi
    printf 'Dependencies ready. Local tools in %s\n' "$HYOS_TOOLS_DIR"
}

HYOS_ENTRY="$HYOS_ROOT/scripts/${0##*/}"
if [[ ${HYOS_LOG_DISABLE:-0} != 1 && -f $HYOS_ENTRY && $0 -ef $HYOS_ENTRY && ${HYOS_LOG_WRAPPED:-} != "$HYOS_ENTRY" ]]; then
    source "$HYOS_ROOT/scripts/logging.sh"
    if hyos_log_run "$HYOS_ENTRY" "${0##*/}" "$@"; then exit 0; else exit $?; fi
fi
unset HYOS_ENTRY
if [[ ${BASH_SOURCE[0]} == "$0" ]]; then
    set -Eeuo pipefail
    HYOS_STAGING=''
    trap '[[ -z $HYOS_STAGING ]] || rm -rf -- "$HYOS_STAGING"' EXIT
    hyos_dependencies_main "$@"
fi
