# AIDL graphics chain technical details

Technical content that used to live in the module README. The links are relative to
`docs/`.

## Consolidated decoding (25/10/2026)

The most recent inventory, with explicit evidence levels, is in
[`GRAPHICS_CONTRACTS_DECODING_20261025.md`](GRAPHICS_CONTRACTS_DECODING_20261025.md).
It covers Gralloc1/Mali, `private_handle_t`, formats/modifiers, locks/fences,
mapper/allocator, HIDL clients, HWC2/Composer, VINTF/SELinux and the structural
comparison with the S26+ SGR. When a historical record diverges, do not assume
semantics for the private format `0x11d`: follow the evidence and the hashes of that
document.

To repeat the static read without modifying an image:

```sh
platform/exynos990/patches/graphics_aidl/decode_graphics_contracts.sh --brief
```

This module keeps `gralloc.exynos990.so` and its native handle layout.
On top of it, it builds an AIDL v2 allocator facade and an IMapper Stable-C v5 facade
for the new framework. On y2s, the AIDL allocator is registered globally by
default, so the framework's `GraphicBufferAllocator`/`GraphicBufferMapper` clients
leave the HIDL path. The original HIDL allocator stays only as a compatibility
point for proprietary vendor HALs whose ABI is not AIDL yet
(today, the Exynos camera HAL). The Stable-C mapper translates the layout of the
Exynos private YUV handle into the `PLANE_LAYOUTS` metadata read by the framework;
Android's `GraphicBufferMapper` builds the `android_ycbcr` view from it.

The v5 mapper follows the Gralloc1 ownership contract: import clones and retains the
handle, and release drops the driver's reference before closing the clone,
when needed. The AIDL allocator queries the original gralloc in
`isSupported()` and refuses usage bits it cannot represent. A test
of 100 allocator/mapper cycles finished without a black screen, a mapper crash or an
ownership error; the contract recovered from the driver is documented in
[`docs/DRIVER_RE.md`](DRIVER_RE.md).

To build the two arm64 artifacts without building the ROM:

```sh
platform/exynos990/patches/graphics_aidl/build.sh
```

The script checks the ELF architecture, the mandatory exports and the
unresolved runtime dependencies. The result goes to
`prebuilts/exynos990/graphics_aidl/vendor/`, at the root of the repository.

The image with the global allocator registers its `.rc` and VINTF, and can be
tested with `monitor_test.sh [iterations]`. The test varies the buffer
dimensions and exercises allocation, import, lock, unlock and release. Keep the
HIDL allocator active until the camera adapter removes the direct HIDL
dependency; the framework's allocator stops using it as soon as the AIDL instance
becomes visible.

The allocator service is registered in the target image. The Android 17
framework clients resolve `IAllocator/default` and the Stable-C suffix, and
`EXYNOS990_AIDL_GRAPHICS=0` remains the explicit rollback mode. Do not
use `EXYNOS990_DISABLE_HIDL_ALLOCATOR=1` before the camera adapter is
installed: `camera.exynos990.so` is still linked against the HIDL
allocator/mapper ABI. Registering the AIDL one together with the Stable-C mapper makes
`GraphicBufferMapper` choose the compatibility mapper for the whole process.
The YUV lock gets the Y base pointer from the native driver's `LOCK_FLEX` result
and returns it through the Stable-C `void**` contract. Plane offsets,
chroma stride and pixel stride go separately in `PLANE_LAYOUTS`; writing an
`android_ycbcr` struct into `void**` would corrupt the caller's stack. The
Composer3 contract also opens `mapper.exynos990_compat.so` directly.

Before trying to remove HIDL for good, run
`audit_hidl_retirement.sh [work_dir]`. It distinguishes a real, still unresolved HIDL
`getService()` call from a type-only `DT_NEEDED` dependency.
The build refuses `EXYNOS990_DISABLE_HIDL_ALLOCATOR=1` while there is a
direct caller, so a partial removal does not leave the camera or the
framework without a provider. The current y2s result is in
[`docs/HIDL_AIDL_DRIVER_AUDIT_20261024.md`](HIDL_AIDL_DRIVER_AUDIT_20261024.md)
and in the dated audit log in `out/target/y2s/`.

The mapper uses the platform's `libc++.so`; the bridge neither replaces nor adds
a C++ runtime for the whole vendor.

The mapper and the allocator share
`prebuilts/exynos990/graphics_aidl/vendor/lib64/libexynos990_graphics_compat.so`.
That umbrella library owns the Gralloc1 callback table and opens the
original `gralloc.exynos990.so` through `hw_get_module`; it contains no S26+
blobs nor replacement implementations of `libc`, Binder or `libhardware`. The
Stable-C mapper remains a thin public entry point in `lib64/hw/`,
and the allocator remains a separate init service, both linked against
the same library. It uses only the normal Android platform libraries; the
allocator also needs `libbinder_ndk.so` for its Binder process.

The build also generates
`prebuilts/exynos990/graphics_aidl/test/libGrallocMapperCamera.compat.so`. It
keeps the original SONAME `libGrallocMapperCamera.so` and exports the three exact
C++ symbols requested by `libexynoscamera3.so` (`lock`, YCbCr `lock` and
`unlock`). The methods delegate to the same Gralloc1 backend and translate the flex
planes into the HIDL `YCbCrLayout`. It stays in
`prebuilts/exynos990/graphics_aidl/test/` until preview, capture, video, RAW,
fences and protected buffers are exercised on the device; the production module
still installs the vendor mapper unchanged.

The Stable-C surface is complete for the metadata that can be represented
without changing the 2020 native handle. `flushLockedBuffer` and `rereadLockedBuffer`
validate the lock state and issue the standard DMA-BUF cache barrier when the
kernel exposes it. The standard metadata list includes every mandatory
getter, among them format, allocation size, protection, plane layout,
crop and stride. Dataspace, blend mode and both static HDR metadata types
can be set and are propagated between imports that point to the
same storage.

The legacy backend has a conservative y2s modifier decoder and only reads
`private_handle_t + 0x48` after validating version, the 65-field handle,
magic and size. A non-zero high word is only accepted for a low32 value
proven to be linear; the exported accessor with a similar name reads `+0x30`
(`frameworkFormat`) and is used only for diagnostics. Only the known low32 AFBC
bits are mapped; unknown or private combinations and non-linear high words
return `UNSUPPORTED`, instead of a guess. The vendor metadata class
reads `+0x50` as `alloc_format`. The dynamic HDR payloads
2094-40/2094-10 are stored and returned byte for byte, but interpreting them
remains the responsibility of the vendor camera and framework.
Before considering the composition stable, repeat the test in longer gaming
sessions and keep the IOVMM mapping count below the kernel's
warning limit.

The camera SONAME shim was tested in a clean session on 24/10/2026:
preview, photo capture and a 4.4-second H.264/AAC video were saved
successfully. It stays in `prebuilts/exynos990/graphics_aidl/test/`; actual RAW
capture, protected buffers and private DRM modifiers are not yet enough to
promote it, nor the Stable-C mapper, to the vendor's global path.

## Layered audit

The state of each contract can be checked without changing the image:

```sh
platform/exynos990/patches/graphics_aidl/audit_graphics_stack.sh
```

The report is in [`docs/STACK_AUDIT.md`](STACK_AUDIT.md). The Stable-C 5 mapper is now the global
path selected by `Gralloc5`, but it still sits on the original Gralloc1 and
its Mali handle. The HIDL 2.0/2.1 allocator and mapper remain as
compatibility for proprietary clients, mainly the camera. The
physical Composer is still HIDL 2.3/HWC2 under the AIDL bridge; the bridge should only be
promoted after covering commands, fences, hotplug, modes and
`validate/present` in a long test.

The Stable-C name also needs to be labeled in
`vendor_service_contexts`:

```text
mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0
```

Without that context, servicemanager returns `default_android_service`, denies
SurfaceFlinger's `find` and makes `Gralloc5` fall back to the HIDL path.

The extended comparison of the old drivers with the S26+ is in
[`docs/DRIVER_CONTRACT_AUDIT_20261024.md`](DRIVER_CONTRACT_AUDIT_20261024.md). It records ELF dependencies, ownership
and lock symbols, YUV/AFBC formats, SGR metadata, VINTF, init and SELinux. The S26+
is a contract reference; its binaries are not compatible with the y2s
Mali/Gralloc1 handle.

The camera-specific split is in
[`docs/CAMERA_DRIVER_SPLIT.md`](CAMERA_DRIVER_SPLIT.md). To check that the HIDL facade, the S20+
Gralloc1 backend and the AIDL adapter stay independent, run:

```sh
platform/exynos990/patches/graphics_aidl/audit_camera_driver_split.sh
```

That audit rejects runtime references to the SGR mapper or to the S26+ camera
HAL inside the y2s code. The donor is consulted only as a
logic reference for metadata, planes and fences.

The proposal to consolidate the bridge into a native shared library is
in [`docs/UMBRELLA_SHIM_ANALYSIS_20261024.md`](UMBRELLA_SHIM_ANALYSIS_20261024.md). It can bring together the mapper, metadata and the
y2s Gralloc1/HWC2 adapters. It must not be used to mask the
SONAMEs or the SGR handles of the S26+.

As an intermediate step, the HWC2 library can be built without a ROM
build:

```sh
platform/exynos990/patches/graphics_aidl/build_composer_backend.sh
```

The result goes to `prebuilts/exynos990/graphics_aidl/test/`. `libexynos990_hwc2_backend.so` only
queries the original `hwcomposer.exynos990.so` through the HWC2 contract; the
`hwc2_backend_probe` allows validating display, configuration, resolution, vsync,
DPI and name. These files are not installed in the vendor and do not register an
AIDL service.

## y2s contract update on 22/10/2026

The bridge now uses a common contract in
`include/exynos990/graphics_contract.h`. The conversion between AIDL `BufferUsage`
and Gralloc1 explicitly separates producer and consumer. That keeps
`CAMERA_OUTPUT` on the producer side, `CAMERA_INPUT` on the consumer side and does not
confuse `SENSOR_DIRECT_DATA` (producer bit 23) with `GPU_DATA_BUFFER` (legacy consumer
bit 23).

The plane offsets were not chosen from the S26+. They were
confirmed by disassembly of y2s's own `gralloc.exynos990.so`: the driver
reads the allocation format at `private_handle_t + 0x50`, `ystride` at `+0x5c`, chroma at
`+0x68/+0x6c` and the second YV12 plane at `+0x78`. The Cb/Cr order was checked
in `mali_gralloc_lock_ycbcr()`. The Stable-C mapper only translates that contract;
it does not introduce an SGR handle nor copy the S26+ mapper.

For NV12/NV21/YV12, the mapper reads from the native handle the format, strides and
chroma offsets the Exynos 990 already exposes. That avoids deriving the camera
geometry from the legacy flexible callback, which on this vendor reports 2x2 for some
luma planes. For an unknown flexible format, the mapper falls back to the vendor's
own `mali_gralloc_lock_flex_async()`, copies the returned geometry
and calls `unlock()` immediately; on that path, luma is
normalized to the full buffer width and height. If the driver cannot
describe the buffer, the bridge returns `UNSUPPORTED` instead of fabricating offsets.

`build.sh` rebuilds both artifacts against the y2s system libraries
and the `bridge_test.cpp` test includes a YUV allocation with `CAMERA_OUTPUT`, besides
the import, metadata, flexible lock, fence and release checks.
That test must be run on the device with the matching image; cross
compilation alone does not prove preview, capture or the front camera.

The goal of this step is to retire first the HIDL allocator and
mapper interfaces used by the framework. The Mali/Gralloc1 backend stays as the
execution layer until there is an equivalent source implementation for AFBC formats,
ION, fences and every camera format. Removing it before that equivalence
would leave the `camera.exynos990.so` HAL without the contract it calls directly.

## Composer3 AIDL contract and HWC2 session

`build_composer_aidl.sh` generates the 90 Composer3 V5 AIDL files and builds
`prebuilts/exynos990/graphics_aidl/test/libexynos990_composer3_contract.so` against the y2s runtime. The
test implementation queries the original HWC2 display and forwards
configuration, name, resolution, DPI, vsync, orientation, color mode, power mode
and vsync enabling through a persistent session. The C++ runtime is static in the
artifact, avoiding introducing another `libc++` ABI into the vendor.

In the validation phase, the contract was not yet an installable HAL: the service
stayed outside the VINTF, and the probe and the test library live in
`prebuilts/exynos990/graphics_aidl/test/`.
The HWC2 backend also exposes, only for the validation step, primitives for
layer creation/destruction, buffer properties, client target,
`validate`, accepting changes and `present`. Those callbacks keep the
fence descriptors and are not registered as a service; the bridge needs
validation on the device before installation.

In the Binder contract, `createLayer`, `destroyLayer` and `setActiveConfig` already
forward to the HWC2 session. `registerCallback` registers hotplug, refresh,
vsync, period change and seamless in HWC2 and delivers them to the AIDL
`IComposerCallback`. `executeCommands` converts per-slot buffers,
acquire fences, client target, basic attributes, `validate`, composition
changes, `acceptDisplayChanges`, `present`, the present fence and the per-layer release
fences. The path
still returns `EX_UNSUPPORTED` for batched CREATE/DESTROY lifecycle and
advanced attributes that have no safe equivalent in the available HWC2
interface.

The contract audit now explicitly covers the **50/50 methods of
`IComposerClient` V5**. The 33 methods that had no direct HWC2
implementation were added as real methods of the class: queries without a capability
return an empty list, identity or zero when the contract allows it,
and operations without an equivalent return `EX_UNSUPPORTED` with a clear message.
That closes the interface audit without declaring capabilities that
`hwcomposer.exynos990.so` does not offer. The report can be reproduced with
`audit_graphics_stack.sh`.

The installable service is in this same module (step 2 of `customize.sh`). It
registers the AIDL service, installs the VINTF fragment and keeps the original HIDL
Composer for rollback. The service is built by `build_composer_service.sh`;
the stack audit also checks the installable executable and library.

## Compatibility of the y2s camera private format

The original y2s `gralloc.exynos990.so` and `libGrallocMapperCamera.so`
were used as the source of the contract. The private format `0x11d` that the HAL
delivers for post-processing is semi-planar, but its planes live in
separate DMA-BUFs. The Android 17 code that calls `produceFrameWithYuv420`
writes as if the return of `lock()` were a Y block followed by contiguous UV;
returning the first DMA-BUF directly causes a write past the end of the mapping.

The mapper recognizes only that value confirmed in the original driver, uses
`LOCK_FLEX` to get Y/Cb/Cr, provides a temporary linear scratch buffer to the
caller and copies the Y and UV lines back to the original planes on
`unlock`. The lock list accepts nested calls from the framework and releases the
matching scratch buffer in reverse order. The Mali driver, the native handle and
`libGrallocMapperCamera.so` are not replaced.

The S26+ was consulted only for the AIDL surface and the behavior of
`mapper.stableC`; no SGR binary or offset is used in this adaptation. On the
device identified by `G985FXXSNHYB1`/`y2s - y2slte`, the AVB test image was
installed through TWRP and the camera stayed open without `SIGSEGV`, `SIGBUS`,
`Gralloc5 lock failed` or `Function not implemented`. The capture test was
run with format `0x11d` and returned a normal `unlock`; the post-processing
latency warnings are still only 10 ms timeouts.
