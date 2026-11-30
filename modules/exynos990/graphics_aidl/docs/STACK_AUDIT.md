# Exynos 990 graphics stack audit

This audit separates the interfaces by layer. The module keeps the
`disable` file while real composition has not been validated in a long test.
No S26+, R11s or other SoC binary is installed as the Mali backend.

| Layer | State on y2s | Decision |
| --- | --- | --- |
| Gralloc1 / Mali | working in the original vendor | keep `gralloc.exynos990.so` |
| HIDL allocator 2.0 | working | keep for legacy clients |
| HIDL mapper 2.1 | working | keep as fallback |
| AIDL allocator v2 | registered when `EXYNOS990_AIDL_GRAPHICS=1` | use as the global path; keep HIDL for legacy clients |
| Stable-C mapper 5 | loaded by `Gralloc5` after the correct SELinux context | use globally, preserving the Mali/Gralloc1 handle |
| HWC2 query backend | ARM64 library built, only in `prebuilts/exynos990/graphics_aidl/test` | use to validate the backend before the Binder adapter |
| HIDL Composer 2.3 / HWC2 | current path on the device | keep until a complete bridge exists |
| AIDL Composer3 | service loaded by SurfaceFlinger; the physical backend is still HWC2 | keep the bridge under test until long composition is validated |

## First stack: global AIDL allocator and Stable-C mapper

The artifacts are built by
`platform/exynos990/patches/graphics_aidl/build.sh` against the
libraries in `out/target/y2s/work_dir/system/system/lib64`. The check must
confirm:

- ARM64 ELF and a valid dynamic table;
- the `AIMapper_loadIMapper` export and Stable-C version;
- the private mapper SELinux context;
- the allocate/import/lock/unlock/flush/reread/free cycle, including double-free;
- valid fences and DMA-BUF/Mali accounting without continuous growth.

To run the audit without modifying the tree:

```sh
platform/exynos990/patches/graphics_aidl/audit_graphics_stack.sh
```

The script requires the ARM64 mapper and its exports, plus the allocator VINTF
fragment and SELinux context. With global mode active, `libui` queries
`IAllocator/default`, receives the Stable-C suffix and loads
`mapper.exynos990_compat.so` into the process. The backend keeps using
`gralloc.exynos990.so` and its original `private_handle_t`; there is no S26+
SGR handle. The camera still keeps its own Gralloc1/HIDL client until the
`libGrallocMapperCamera.so` adapter is promoted after validating RAW, fences and
protected buffers.

The passthrough name must also be in
`vendor_service_contexts`:

```text
mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0
```

Without that line, `servicemanager` applies `default_android_service`, denies
SurfaceFlinger's `find` and the framework falls back to `Gralloc4/3/2`.

## Second stack: AIDL Composer3

The target has the AIDL Composer3 V4/V5 type libraries in system, but the
active service is still
`android.hardware.graphics.composer@2.3-service`, linked to
`hwcomposer.exynos990.so`. The presence of `composer3-V*-ndk.so` does not make
a HAL: they are only Binder types and parcelables.

A safe bridge must implement, at a minimum, client creation, hotplug, panel
configurations and modes, layer commands, acquire/release fences,
validate/present, power mode and callbacks. These commands must be
converted to the Samsung HWC2 while keeping the Gralloc1 layout and the Mali
synchronization. Registering a service that only answers `UNSUPPORTED` would make
SurfaceFlinger lose composition; that is why this layer was not enabled.

The `framework_compat` patch keeps preventing the Watchdog from monitoring the
AIDL Composer3 probe missing on the target until that bridge exists. SurfaceFlinger
still keeps its normal HIDL fallback. The next step is to implement and test the
HWC2→Composer3 adapter in a separate module, with an activation property and
simple rollback; only then can it enter the VINTF matrix.

As an intermediate step, `build_composer_backend.sh` produces
`prebuilts/exynos990/graphics_aidl/test/libexynos990_hwc2_backend.so` and the executable
`prebuilts/exynos990/graphics_aidl/test/hwc2_backend_probe`. The library opens the
`hwcomposer.exynos990.so` module through the HWC2 contract and queries the active
display/configuration, resolution, vsync period, DPI, type and name. It is not copied
to the vendor and registers no service; it serves to confirm that the future bridge
talks to the proprietary backend without going through the HIDL Composer.

## Joint audit before enabling any layer

1. Validate VINTF without duplicating the HIDL `default` instance.
2. Check `service list`, `lshal` and the service's SELinux domain.
3. Confirm in the SurfaceFlinger map which mapper was loaded.
4. Exercise camera, video, rotation, suspend/resume and prolonged gaming.
5. Compare `mali*/gpu_memory`, DMA-BUF and `vmm num_map` before and after.
6. Collect invalid fences, `Gralloc`, `SurfaceFlinger` and `lmkd` in the same
   test interval.
7. Only remove `disable` after all items stay stable across more than
   one boot cycle.
## Generated Composer3 contract and HWC2 controls

`build_composer_aidl.sh` generates the 90 AIDL files of the Composer3 V5 contract and
builds the ARM64 artifact `prebuilts/exynos990/graphics_aidl/test/libexynos990_composer3_contract.so`. The library
uses the V5 runtime present in the y2s system and keeps C++ static so as not to
mix in the base `libc++` ABI. The test class already covers the queries for
configuration, name, resolution, DPI, vsync, orientation, color mode and the
power/vsync controls through a persistent HWC2 session.

The binary is not an installed service. The adapter already converts the
hotplug, refresh, vsync, period change and seamless callbacks, plus per-slot
buffers, acquire fences, client target, `validate`, composition changes,
`acceptDisplayChanges`, `present`, the present fence and the per-layer release
fences. This is exercised by
build and symbols; registering the service at this phase would replace the working
HIDL Composer before on-device validation.
The `disable` file and the absence of Composer3 VINTF/SELinux must be
kept until these items are implemented and tested in real composition.

The `V5-ndk.so` extracted from the target also exports compatibility symbols that
do not appear in the public AIDL V5 used to generate this module, including
`getDisplayKnownVsyncSample`. That deviation must be mapped against the
base SurfaceFlinger before promising binary compatibility; the bridge does not
invent that method nor register it as if it were part of the AOSP contract.
The HWC2 backend now also exports the transaction primitives used by the
bridge: layer creation and destruction, layer buffer and properties, client
target, `validate`, reading composition changes, accepting changes,
`present` and callback registration. The bridge duplicates the acquire fences before
handing them to HWC2 and returns the present fence and release fences as
`ParcelFileDescriptor`.
They are exercised by symbol and build at this step; they are not yet
exposed in the vendor.

The Binder contract already uses `createLayer`, `destroyLayer`, `setActiveConfig`,
`registerCallback` and `executeCommands` to call these primitives when the
class is tested. Still pending: on-device synchronization proof, batched
CREATE/DESTROY lifecycle, color/metadata commands and
the mapping of display modes before enabling VINTF.

### Interface coverage

`src/composer3_contract.cpp` now explicitly declares **50/50 methods of
`IComposerClient` V5**. The 33 methods without a safe HWC2 equivalent were
implemented for the audit: they return an empty capability/identity/zero
when the contract allows it, or `EX_UNSUPPORTED` when the operation would require a
missing resource. This way, no new method depends on the silent AIDL default
behavior. The audit still keeps Composer3 out of VINTF
until batched lifecycle, advanced commands and on-device validation are
completed.
