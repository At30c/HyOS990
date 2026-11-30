# Extended audit of the graphics contracts

This sweep compares the original Exynos 990/y2s binaries with the S26+
(SM-S947B_EUX) vendor. The goal is to find contracts that must be
preserved before making the AIDL allocator global. No S26+ binary
was installed on the y2s during this audit.

## Samples checked

| Layer | File | SHA-256 |
| --- | --- | --- |
| Old Gralloc1/Mali | out/target/y2s/work_dir/vendor/lib64/hw/gralloc.exynos990.so | 1dd0cd1c9d20b224f63f780bfc647f828203e3fb2b5654172aa6d86aed9b70e7 |
| Old HIDL mapper | out/target/y2s/work_dir/vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so | b80b5e191750144137eb1e85b761dd7b4cc144c5f42b04a74810c254f6d4e022 |
| Mapper used by the camera | out/target/y2s/work_dir/vendor/lib64/libGrallocMapperCamera.so | 2d4fd0175db7be753a8802bea85e057fd4bb727f5ed255429d78ff860d6eb482 |
| Old HWC2 | out/target/y2s/work_dir/vendor/lib64/hw/hwcomposer.exynos990.so | a5e643d67fe17d183c8fc4b8e214d73dcbc06f05949b84a444933fd86612ee17 |
| SGR Stable-C mapper | out/fw/SM-S947B_EUX/vendor/lib64/hw/mapper.stableC-impl-sgr.so | e7e8acdcf18025b0939e6c4cb32189d6d1dd50a43d18c1fd5a0f6017d964eaea |
| SGR AIDL allocator | out/fw/SM-S947B_EUX/vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr | f6ebbc7cf27e59335f4fce833bcc3a1300d9fda1a3f0581ea3aa7857241eeed3 |
| SGR Composer3 | out/fw/SM-S947B_EUX/vendor/bin/hw/android.hardware.graphics.composer3-service.exynos | 18ee8f19d392d481ca5918fd9094f9023e35a33dae38bb38df1e91bbaeb54d1e |

The old files were read from the y2s workdir; the last three were
read directly from the extracted S26+ vendor. The hashes allow repeating
the comparison when a new firmware is extracted.

## Contracts of the old driver

gralloc.exynos990.so is an ARM64 ELF built for Android 30 and exports the
Gralloc1/Mali family: mali_gralloc_allocate,
mali_gralloc_reference_retain/release, mali_gralloc_lock,
mali_gralloc_lock_ycbcr, mali_gralloc_lock_flex_async,
mali_gralloc_unlock and the ION sync routines. The ownership contract
is based on native_handle_clone and a per-process reference count;
the last release frees ION and destroys the clone.

The driver's strings and symbols confirm these limits:

* compatible YUV formats need LOCK_FLEX; lock_ycbcr is used for the
  specific YCbCr formats;
* AFBC buffers cannot be converted to android_flex_layout;
* a negative region, a region larger than the allocation, overflow and an invalid
  handle are rejected;
* the camera layout uses the offsets and strides of the Mali private_handle_t, not
  the SGR handle fields.

The old android.hardware.graphics.mapper@2.0-impl-2.1.so is a HIDL
passthrough wrapper that exports HIDL_FETCH_IMapper and uses
GrallocImportedBufferPool. libGrallocMapperCamera.so calls the same
Mali/ION callbacks directly, and also depends on
android.hardware.graphics.mapper@2.0.so. This explains why changing the global
mapper changes the camera's ImageReader path.

hwcomposer.exynos990.so is its own HWC2 backend. It exports the display,
layer, validate/present, client target, readback, active configuration,
callbacks, color modes, HDR metadata and release fence operations. It depends
on libexynosdisplay.so, libacryl.so, libExynosHWCService.so and libion.so,
so Composer3 must call this HWC2 ABI; it cannot call the S26+ internal
classes.

### Format table and `internal_format` extracted from the y2s

The static extraction of `gralloc.exynos990.so` confirmed that the y2s itself
provides the points needed for a future modifier conversion, without
copying S26+ values:

* `formats` is in `.rodata` at address `0x5d60`, with 1,652 bytes;
* `num_formats` is at `0x63d8` and contains `0x3b` (59 entries);
* `formats_ip_support` starts at `0x63e0` and takes 944 bytes;
* `get_internal_format(unsigned int, bool)` walks the 59 entries and applies
  the IP/usage support policy;
* `get_format_ext(unsigned long, unsigned long)` keeps or shifts the high
  bits of the format according to the usage extension bit;
* `mali_gralloc_get_format_internal(native_handle_t*, int*)` is exported and reads
  `private_handle_t + 0x30`. The audit of `libexynosgraphicbuffer.so`
  separated the fields: `+0x30` is `frameworkFormat`, `+0x48` is the
  Exynos metadata `internal_format` and `+0x50` is the `alloc_format` used by
  `mali_gralloc_lock_flex_async()`. The symbol name must not be used to
  infer the private field without this distinction.

This makes it possible to query the exported function per buffer for diagnostics, but it
returns `frameworkFormat` in this version. The bridge reads the `internal_format` from
`+0x48` through a validated route before generating `DRM_FORMAT_MOD_ARM_AFBC(...)`. The
correlation of the bits with the AFBC layout is isolated in the y2s decoder and covered
by a probe; runtime acceptance stays conditional on the gralloc itself
producing an AFBC handle. The value `0` is the only confirmed result for the
current linear allocations. The camera private format `0x11d` must not
receive an invented DRM modifier.

### Validation of the modifier decoder on the y2s (2026-10-24)

The decoder was implemented in `include/exynos990/y2s_modifier.h` and is used
only after `mali_gralloc_get_format_internal()`. It accepts only the
AFBC bits observed in the y2s 32-bit representation; unknown
combinations return a Stable-C error instead of being advertised to the HWC.
`prebuilts/exynos990/graphics_aidl/test/y2s_modifier_probe` was also added; it ran on the
device and passed the linear, basic AFBC RGB/YUV and split+wide+tiled cases and
the rejections of invalid bits.

The test against the device's original gralloc (`internal_format_probe`) gave
values for the exported accessor (which reads `frameworkFormat` at `+0x30`), not
for the `internal_format` at `+0x48`:

* `mali_gralloc_select_format()` selected
  `0x0000000100000001` (basic AFBC in its 64-bit representation);
* the RGBA handle actually allocated returned `frameworkFormat=0x00000001`;
* the camera YUV handle returned `frameworkFormat=0x00000023`;
* requests with the AFBC wrappers were refused by the allocator (`error=5`).

Finally, `mapper_modifier_probe` imported a real RGBA handle through the Stable-C
mapper and got `DRM_FORMAT_MOD_LINEAR` (`0x0`), with `freeBuffer()` and the
Gralloc1 release completing without error. This validates ownership/import and the
linear result of that test. The updated path reads and validates `+0x48`
directly (version, `numFds + numInts == 65`, magic, size and high word); even so, this does not
validate AFBC at runtime. The bridge must not force AFBC nor replace the global mapper
because of this probe.

Hashes of the artifacts built against the y2s's own libraries:

| Artifact | SHA-256 |
| --- | --- |
| `libexynos990_graphics_compat.so` | `5fa564c68d7fede2e81995132b9392aab6beb7b6d86e301c76109ff9c796dd12` |
| `mapper.exynos990_compat.so` | `b9c43c56875583b06043c26c46d8908f9e8f3000131075e70ce090a98d1f09fa` |
| `android.hardware.graphics.allocator-V2-service.exynos990` | `c2c53e24ab98331de7acd25ad9fa7fe380d6e249588adf79dcf3d692895c2b13` |
| `y2s_modifier_probe` | `ca721d73126101e4e448c917302e81db0331b6dadc1f982f4cd451d47137dacc` |
| `mapper_modifier_probe` | `b79b6160f4cb024557ea33c8319357232ff1fde750945bc625ff7e8515bd5d1a` |

## Contracts observed on the S26+

mapper.stableC-impl-sgr.so is an ARM64 ELF built for Android 36. It
exports AIMapper_loadIMapper and ANDROID_HAL_MAPPER_VERSION, but the handle is
SGR. The symbols found include:

* MetadataManager for dimensions, layer count, usage, requested format,
  FourCC, modifier, size, protection, crop, dataspace, blend mode,
  PLANE_LAYOUTS, compression, interlaced, chroma siting and HDR;
* CameraFormatManager, CpuFormatManager, VideoFormatManager,
  HwcFormatManager, LinearLayoutManager, SbwcLayoutManager and
  DccLayoutManager;
* ExynosIonMemoryManager for alloc/import/map/unmap and
  sync_start/sync_end/sync_partial;
* validate_buffer_size, validate_lock_input_parameters,
  flush_locked_buffer, reread_locked_buffer, lock/unlock and the
  sgr_intf_get_* accessors of the private handle.

The SGR AIDL allocator depends directly on mapper.stableC-impl-sgr.so,
libeis_utils.so, libgralloctypes.so,
android.hardware.graphics.allocator-V2-ndk.so and libbinder_ndk.so. The y2s
target has neither libeis_utils.so nor the SGR mapper. Therefore, copying the executable
or just renaming the mapper would produce a linker failure and, if the linker were
bypassed, an incompatible handle.

The SGR Composer3 also depends on
vendor.samsung_slsi.hardware.graphics.extension.composer3-V5-ndk.so,
libbinder.so, libbinder_ndk.so, libjsoncpp.so, libprocessgroup.so,
libexynosdisplay.so and libExynosHWCService.so. Besides the dependencies, its
undefined references call ExynosDevice, ExynosDisplay, ExynosLayer and the
S26+ Composer extensions. These classes are not the ABI of
hwcomposer.exynos990.so.

## VINTF, init and SELinux

The y2s still declares:

* HIDL allocator 2.0 at @2.0::IAllocator/default;
* HIDL Composer 2.3 at @2.3::IComposer/default;
* HIDL mapper 2.1 passthrough.

The S26+ donor declares the AIDL allocator
android.hardware.graphics.allocator.IAllocator/default, the native mapper
@5.0/stableC-impl-sgr and AIDL Composer3 IComposer/default. Its init services
 have their own domains, groups and task_profiles. The S26+ also labels the SGR
mapper as same_process_hal_file, the allocator service as
hal_graphics_allocator_default_exec and publishes mapper/stableC-impl-sgr as
hal_graphics_mapper_service.

On the target, the static label of mapper.exynos990_compat.so appears in
out/target/y2s/work_dir/configs/file_context-vendor and the runtime
vendor_file_contexts also contains the entry after the modules are fully
applied. Although the mapper is a Stable-C passthrough loaded
as a library, the framework looks up the declared name
`mapper/exynos990_compat` in servicemanager. That is why it also needs
`mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0` in
`vendor_service_contexts`; without that line the name falls into
`default_android_service` and SELinux denies SurfaceFlinger's `find`. The
allocator AIDL service_context should only be added when global mode is
explicitly enabled.

## Compatibility conclusion

The S26+ donor is useful as a map of the Stable-C/AIDL contract, metadata, fences,
layouts and VINTF/SELinux policy. It is not a binary donor for the y2s:

1. the y2s native_handle_t layout, formats and offsets are
   Mali/Gralloc1;
2. SGR expects managers, metadata and SBWC/DCC modifiers that do not exist in the
   Exynos 990 Gralloc1;
3. the S26+ services have different dependencies and private symbols;
4. switching the global backend before migrating camera, MediaCodec, ImageReader,
   protected buffers and fences would cause exactly the green image,
   null YUV planes or black screen crashes observed before.

The current bridge must keep forwarding execution to the original Gralloc1/HWC2.
The next safe step is to fill in the tests for isSupported(),
YUV/RAW formats, protected buffers, fences and metadata using the observed
contracts, and only then make an experimental build with
EXYNOS990_AIDL_GRAPHICS=1. The default stays EXYNOS990_AIDL_GRAPHICS=0,
with the global HIDL allocator and the Stable-C mapper private to Composer3.

## Repeating the sweep

The ELF checks were done with file, readelf -d,
readelf -Ws --dyn-syms, strings -a and sha256sum. The audit of the installed
stack remains available at:

    platform/exynos990/patches/graphics_aidl/audit_graphics_stack.sh

This analysis is read-only; it does not change the workdir nor start a new
build.

## Possibility of replacing the camera mapper (2026-10-24)

The original `libGrallocMapperCamera.so` directly calls the Mali/ION routines
exported by `gralloc.exynos990.so`; therefore the shim must keep the
SONAME, the C++ class and the original `private_handle_t`. The first attempt,
which used separate Gralloc1 callbacks, was rejected on the device because
it changed the combined `usage` and caused `REQUEST ERROR`.

The adapter in `prebuilts/exynos990/graphics_aidl/test/libGrallocMapperCamera.compat.so` now resolves,
in the already loaded module, the symbols `mali_gralloc_lock_async`,
`mali_gralloc_get_num_flex_planes`, `mali_gralloc_lock_flex_async` and
`mali_gralloc_unlock`, exactly like the stock mapper. The ABI audit against
`libexynoscamera3.so` confirms the three required C++ symbols. On the device,
preview and still capture worked with the shim; video mode started
`MediaWriter`/`VideoStabilizer` without a fatal error, but MP4 persistence still
needs a manual session. `dumpsys media.camera` advertises RAW and
`PRIVATE_REPROCESSING`; `NonBlockingImageReader` and `FenceTime` fences were
observed without a crash. Protected buffers were not exercised yet.

The shim stays separate from the production prebuilt and from the global AIDL allocator.
`EXYNOS990_AIDL_GRAPHICS=0` stays the default until the tests of
persistent video, effective RAW, ImageReader and protected buffers are done.

### Revalidation in a clean session (2026-10-24)

After rebooting the `m2s`/`G985FXXSNHYB1`, the temporary module was mounted
again by KernelSU and the active artifacts were checked:

* `libGrallocMapperCamera.so`: SHA-256
  `4df052b12b426149caa7f1fff871706c789c19c4ee32a056eb055f81828fda43`;
* `libexynos990_graphics_compat.so`: SHA-256
  `6fbe0dfefc788ba31daf88ea8a540669917ac114260021a1eb3f874b6dbc54cf`.

The front preview showed a real image, a photo was saved as
`20261024_192820.jpg` (1,230,267 bytes) and a video session of
about 4.4 s was finalized as `20261024_192927.mp4` (9,488,610
bytes). The log confirmed `MPEG4Writer` with H.264 and AAC tracks, plus
`VideoStabilizer`, without `CANNOT LINK`, `SIGSEGV` or `SIGBUS`. The two
`RESULT ERROR` entries logged right after opening happened during the recovery of the
first stream, before capture; they did not prevent the following photo and video.

I still do not consider the following validated, so I do not promote the shim to the global vendor:
effective RAW capture (the capability only appears in the metadata), protected
buffers and the mapping of private DRM modifiers. The global AIDL allocator
stays off.

In the Stable-C metadata, `NAME` derives from `backingStore` and dynamic HDR 2094-40/
2094-10 is stored and returned as bytes. The DRM modifier stays zero
when Gralloc1 does not expose a verifiable value; no SGR or S26+ AFBC value
is used as a substitute.
