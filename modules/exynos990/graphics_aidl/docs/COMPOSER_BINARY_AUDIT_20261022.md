# Audit of the Exynos 990 Composer binaries

Audit performed on **2026-10-22** over the artifacts in
`out/target/y2s/work_dir`. The goal was to find out, from the ELF interface and
the binaries' strings, where the physical resolution is controlled and which part
of the bridge can be reused without replacing the Mali gralloc or mapper.

## Samples and integrity

| File | Identified role | SHA-256 |
| --- | --- | --- |
| `vendor/bin/hw/android.hardware.graphics.composer3-service.exynos990` | Candidate AIDL Composer3 service | `eb0c45a88f31e3d295830077ed351c6be0c4de0418491cea10bd4674ed58c494` |
| `vendor/lib64/libexynos990_composer3_contract.so` | Composer3 contract and HWC2 adapter | `397f9dac4bd396082d3e8ec050dabbb6f8ee22b9363b23948270a24e64660a7d` |
| `vendor/lib64/hw/hwcomposer.exynos990.so` | Proprietary HIDL Composer/HWC2 | `a5e643d67fe17d183c8fc4b8e214d73dcbc06f05949b84a444933fd86612ee17` |
| `vendor/lib64/libexynosdisplay.so` | ExynosDisplay objects and panel interface | `e5f9f143e20b66408a8df179df88346fab4f0c1692918ab6096e71e562600a2b` |
| `vendor/lib64/hw/gralloc.exynos990.so` | Mali/ION Gralloc1 | `1dd0cd1c9d20b224f63f780bfc647f828203e3fb2b5654172aa6d86aed9b70e7` |
| `vendor/lib64/hw/mapper.exynos990_compat.so` | Bridge private Stable-C mapper | `c321bab54e24fdbed9bd9f966ec729c12c6a977f3ab34b24eef21945576a99ab` |

The Composer3 service and the contract use the ARM64 ABI. The service depends on
`libexynos990_composer3_contract.so`; the contract depends on the runtime
`android.hardware.graphics.composer3-V5-ndk.so`, `libbinder_ndk.so`,
`libhardware.so`, `libcutils.so` and `libexynosdisplay.so`.

## What the proprietary HWC2 already offers

`hwcomposer.exynos990.so` exports the callbacks needed for a mode
switch:

- `exynos_getDisplayConfigs`;
- `exynos_getDisplayAttribute`;
- `exynos_getActiveConfig`;
- `exynos_setActiveConfig`;
- `exynos_SetActiveConfigWithConstraints`;
- `exynos_getDisplayVsyncPeriod`;
- hotplug, refresh and vsync registration;
- `validateDisplay`, `acceptDisplayChanges` and `presentDisplay`;
- acquire, present and release fences.

`libexynosdisplay.so` confirms the same chain in C++ symbols:

- `ExynosDisplay::getDisplayConfigs()`;
- `ExynosDisplay::getDisplayAttribute()`;
- `ExynosDisplay::getActiveConfig()`;
- `ExynosDisplay::setActiveConfig()`;
- `ExynosDisplay::setActiveConfigWithConstraints()`;
- `ExynosDisplay::setDisplayVsyncPeriod()`;
- `ExynosPrimaryDisplayFbInterface::setScaledResolution()`;
- `ExynosDisplayFbInterface::setActiveConfig()`.

The strings also reveal the paths used by the driver:

- `EXYNOS_GET_DISPLAY_MODE` and `EXYNOS_GET_DISPLAY_MODE_NUM`;
- `HWC_CTL_DDI_RESOLUTION_CHANGE`;
- `HWC_CTL_DISPLAY_MODE`;
- `PANEL_IOC_SET_DISPLAY_MODE`;
- the `decon_f`, `decon_s`, `decon_t` and `vsync` nodes.

This confirms that the physical switch must go through HWC2/`ExynosDisplay` and
end at the panel ioctl. Gralloc, mapper and Vulkan are not responsible for
enumerating or selecting the panel resolutions.

## What the current bridge already does

The built contract exports the required HWC2 session, including:

`get_display_configs`, `get_display_attribute`, `set_active_config`,
`set_active_config_with_constraints`, layer creation/destruction,
`validate`, `present`, hotplug/vsync callbacks and release fences.

When selecting a configuration, the bridge calls the HWC2 `setActiveConfig` and
then tries to sync the panel with `setScaledResolution` and
`ExynosDisplayFbInterface::setActiveConfig`. That is the right direction to
eliminate the mode synthesis in `SecSettings`.

## Critical limitation found

The bridge's current sync path retrieves internal Composer objects through
private offsets:

- `ExynosDevice` from `hwc2_device + 0x88`;
- `ExynosDisplay` through `getDisplay(0)`;
- `ExynosDisplayFbInterface` from `ExynosDisplay + 0x3cd0`.

These offsets are not part of a public ABI. They may change with another
version of `hwcomposer.exynos990.so` and cause corruption, a black screen or a bootloop.
The presence of the symbols does not prove these offsets stay valid in all
firmwares.

That is why this bridge must stay experimental. The final implementation
should prefer, in this order:

1. using only the public HWC2 callbacks to get and activate configurations;
2. finding an exported `ExynosPrimaryDisplayFbInterface` API that accepts
   the physical switch without accessing private offsets;
3. only if there is no public API, creating a shim specific to the exact hash
   of `hwcomposer.exynos990.so`, with version checking and rollback.

## Audit state

`audit_graphics_stack.sh` finished with **0 failures and 2 warnings**. The warnings are
expected: AIDL Composer3 is not yet registered in the running system's VINTF,
and on-device validation of batched lifecycle and advanced commands is still
missing. The audit was done with the device disconnected; therefore, it
validates the ELF contract and the code flow, but does not replace a test of
SurfaceFlinger at runtime.

The earlier `SecSettings` test already showed that the panel accepts
`720x1600`, `1080x2400` and `1440x3200`. The next safe test is to make the bridge
only query the HWC2 configurations and log the IDs, without registering an
AIDL instance or changing the active Composer. After that, we can compare the
HWC2 ID with the physical mode observed in the kernel and gradually remove the
Settings fallback.

## Comparison with the S26+ Composer

The S26+ was used as an interface reference, but the binaries are not from the same
backend.

| Item | y2s / Exynos 990 | S26+ / donor base |
| --- | --- | --- |
| Service | 5.9 KiB experimental bridge | 238 KiB `composer3-service.exynos` |
| Interface | proprietary HWC2, exposed by the HIDL 2.3 service | native AIDL Composer3 V4 |
| VINTF | HIDL Composer active; AIDL still experimental | `android.hardware.graphics.composer3.IComposer/default`, version 4 |
| Backend | `hwcomposer.exynos990.so` + `libexynosdisplay.so` | Samsung Composer3 integrated into `libexynosdisplay.so` |
| Mapper | Mali/ION Gralloc1 and private compatible mapper | `mapper.stableC-impl-sgr.so` / SGR Mapper 4.0 |
| Composer runtime | system V5 used by the bridge | vendor V4 + Samsung Composer3 V5 extension |
| GPU/metadata | Mali formats, AFBC and `private_handle_t` | SGR/Stable-C, private metadata and a different GPU backend |

The S26+ service depends on, among others,
`vendor.samsung_slsi.hardware.graphics.extension.composer3-V5-ndk.so`,
`libjsoncpp.so`, `libprocessgroup.so`, `libdrm.so`, `libdrmresource.so`,
`libdisplaycolor_default.so` and `libdisplaycolorwrapper.so`. These dependencies
do not exist in the same Exynos 990 contract and must not be copied into the
y2s vendor.

### What can be reused from the S26+

What is useful as a reference is the contract design:

- `getDisplayConfigurations` and `getDisplayAttribute` come from the same
  Composer3 model;
- `setActiveConfig` and `setActiveConfigWithConstraints` are the entry
  points for the physical mode;
- `registerCallback`, hotplug, refresh and vsync follow the Composer3 cycle;
- `validate`, `present` and release fences stay in the Composer, while the
  mapper only takes care of buffers;
- `setBootDisplayConfig`, `setFrameIntervalNs` and refresh change callbacks
  show how a complete implementation keeps the logical mode and the
  physical mode in sync.

### What cannot be transplanted

The S26+ `composer3-service.exynos` must not replace the y2s service. It
uses its own `ExynosDevice`/`ExynosDisplay`, the SGR `GraphicBufferMapper` and
metadata that the Exynos 990 Mali Gralloc1 does not provide. The same goes for
`mapper.stableC-impl-sgr.so`: the Binder API is similar, but the handle layout,
modifiers, alignment, cache and fences are different.

The correct bridge for the y2s must copy only the S26+ control flow and
keep forwarding buffers to `hwcomposer.exynos990.so`. The resolution part
must be implemented on top of the IDs returned by the original HWC2,
with a validation table for `720x1600`, `1080x2400` and `1440x3200`, instead
of importing S26+ mode tables.

The bridge received an adjustment compatible with that model: when HWC2 does not
provide `HWC2_ATTRIBUTE_CONFIG_GROUP`, the modes are grouped by the
same width and height. This way, the 48/60/96/120 Hz variants of the same
resolution share the group, as in the S26+ Composer3, without inventing IDs or
copying another device's mode table.

The contract was rebuilt and propagated to the installable module. The
current artifact `prebuilts/exynos990/graphics_aidl/vendor/lib64/libexynos990_composer3_contract.so`
has SHA-256
`ab027df0d035a9707daa5a5a50f6f982fb611d0fa477c6308789d216881cac45`.

### Conclusion of the comparison

The S26+ confirms that the final solution must be in the Composer, but also shows
why we cannot port the binary directly. The safe base is:

1. keep the y2s Gralloc1/Mali and `hwcomposer.exynos990.so`;
2. use the S26+ only for the design of Composer3 calls and callbacks;
3. replace the bridge's private offsets with an HWC2/exported API or with
   a versioned adapter for the exact backend hash;
4. validate on the device the mode switch, FOD, camera, suspend and fences before
   registering Composer3 in VINTF.

## Camera situation and full migration to AIDL/HWC3

The current camera fix did not replace its graphics path. The vendor
keeps using:

- the original Mali Gralloc1;
- the legacy HIDL allocator;
- the HIDL 2.1/passthrough mapper;
- the original HIDL Composer/HWC2 for the production path.

The compatible Stable-C mapper is loaded only by the Composer3 bridge. It is not
registered in the global VINTF and does not replace the mapper the camera gets through
`GraphicBufferMapper`. That separation was necessary because the camera expects the
Gralloc1 `private_handle_t`, YUV layouts and metadata; the S26+ SGR mapper
produces another layout and left the `ImageReader` planes invalid during the
tests.

Therefore, the current state is a Composer3 bridge over the HWC2 backend, not a
full migration to AIDL. To remove HIDL for good and reach
HWC3, the sequence must be:

1. port `getDisplayConfigurations`, attributes, groups, active modes,
   hotplug/refresh/vsync callbacks, `validate`, `present` and fences to
   Composer3;
2. implement an AIDL allocator and a Stable-C Mapper that preserve the Exynos 990
   Mali/ION handles, without importing the S26+ SGR mapper;
3. keep compatible the `lock`, `unlock`, `flush`, `reread`, YUV plane layouts,
   stride, crop, protection and metadata used by the camera;
4. register the AIDL interfaces in VINTF, init and SELinux only after
   SurfaceFlinger, camera, video and FOD use the same contract without fallback;
5. retire the HIDL Composer and HIDL mapper only after validating two boot
   cycles, suspend/resume, resolution switch and photo/video capture.

Composer3/HWC3 can replace the HIDL service before the mapper migration,
but the camera will still depend on the legacy allocator/mapper at that stage. Removing
the three components at the same time, using the S26+ SGR binaries, is not an
interface conversion: it would change the buffer layout and bring back the camera
crash. The final goal is full AIDL, but the current bridge must not yet
disable HIDL until that second part is implemented and tested.
