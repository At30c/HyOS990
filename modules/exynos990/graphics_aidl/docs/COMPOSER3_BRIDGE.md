# AIDL Composer3 → HWC2 for y2s/y2slte

This module registers `android.hardware.graphics.composer3.IComposer/default`
with an AIDL V5 implementation that forwards the supported operations to the
original `hwcomposer.exynos990.so`. The service applies to all Exynos 990
targets and installs the VINTF fragment, the `init.rc`, the ARM64 executable and
the bridge library. Since the Android 17 vendor linker namespace does not
export the AIDL Composer3 V5 runtime nor the `common`/`drm` contracts to
vendor processes, the module also installs those four NDK libraries in the
same `vendor/lib64` directory.

Build the artifacts without running the full ROM build:

```sh
platform/exynos990/patches/graphics_aidl/build_composer_service.sh
```

The module does not replace or remove the existing HIDL Composer. This allows a
simple rollback: removing the module from the image restores the original HIDL
path. Before using an image in production, validate boot, SurfaceFlinger, rotation,
camera, video, suspend and prolonged gaming. Methods without a safe equivalent in
HWC2 return `EX_UNSUPPORTED` explicitly.
