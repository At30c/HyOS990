# Reverse engineering of the graphics allocator and mapper

Analysis performed on 2026-10-17. The goal is to identify which parts of the
Samsung graphics stack can guide the Exynos 990 bridge without replacing the
target device's proprietary buffer backend.

## Samples analyzed

| Sample | Graphics ABI | Relevant binary | SHA-256 |
| --- | --- | --- | --- |
| y2s / S20+ donor (`out/fw/SM-G986B_AUT`) | Gralloc1 + HIDL mapper 2.1, allocator 2.0, Composer 2.3 | `vendor/lib64/hw/gralloc.exynos990.so` | `1dd0cd1c9d20b224f63f780bfc647f828203e3fb2b5654172aa6d86aed9b70e7` |
| y2s / S20+ donor | HIDL mapper passthrough wrapper | `vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so` | `b80b5e191750144137eb1e85b761dd7b4cc144c5f42b04a74810c254f6d4e022` |
| R11s dump, Android 15 | Samsung SGR mapper 4.0, allocator 4.0, Composer 2.4 | `vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl-sgr.so` | `5d41ddf2933ccf34b23320a71e8d64c1277d7b12e8ab5f85c52cb3cd3218c27f` |
| R11s dump, Android 15 | SGR HWC2 backend | `vendor/lib64/hw/hwcomposer.s5e9925.so` | `a1e7eab46fadacb2c0f24f02863b1f0f752c4380ffcd7c48e64d4871db337b56` |
| S26+ dump (`out/fw/SM-S947B_EUX`) | Stable-C mapper 5, AIDL allocator 2, AIDL Composer3 4 | `vendor/lib64/hw/mapper.stableC-impl-sgr.so` | `e7e8acdcf18025b0939e6c4cb32189d6d1dd50a43d18c1fd5a0f6017d964eaea` |
| S26+ dump | AIDL allocator 2 | `vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr` | `f6ebbc7cf27e59335f4fce833bcc3a1300d9fda1a3f0581ea3aa7857241eeed3` |

The R11s sample came from the [Samsung dump branch](https://dumps.tadiphone.dev/dumps/samsung/r11s/-/tree/r11sxxx-user-15-AP3A.240905.015.A2-S711BXXSAEYI1-release-keys/vendor)
`r11sxxx-user-15-AP3A.240905.015.A2-S711BXXSAEYI1-release-keys`.

## What the comparison confirmed

### R11s and S26+ belong to the same SGR family

The R11s Mapper 4.0 and the S26+ Stable-C Mapper 5 share 220 dynamic
symbols after demangling the C++ names. The common set includes:

- `Mapper` methods for descriptors, import, release, lock, unlock, map,
  unmap and validation;
- allocation, import, mapping and cache sync methods of
  `ExynosIonMemoryManager`;
- `FormatManager`, `LinearLayoutManager`, `CpuFormatManager`,
  `CameraFormatManager`, `VideoFormatManager`, `HwcFormatManager`,
  `SgpuFormatManager`, `SbwcLayoutManager` and `DccLayoutManager`;
- `MetadataManager` accessors for dimensions, usage, buffer ID, plane
  layouts, dataspace, HDR metadata, compression and format modifiers;
- SGR standard metadata functions exported as
  `sgr_intf_get_*` and `sgr_intf_set_*`.

This shows that the R11s dump is a good intermediate reference for understanding
the S26+ Stable-C contract. It does not prove that either binary can
consume an Exynos 990 `native_handle_t`.

### The Exynos 990 backend uses another ABI

The Exynos 990 `gralloc.exynos990.so` exports the ARM/Mali Gralloc1 family:

- `mali_gralloc_allocate`, `mali_gralloc_ion_allocate` and
  `mali_gralloc_ion_sync_*`;
- `mali_gralloc_reference_retain/release`;
- `mali_gralloc_get_*_internal` and `mali_gralloc_set_*_internal`;
- AFBC format selection and format/IP support tables;
- a property and ownership path based on `private_handle_t` and Exynos ION.

It exports neither `MetadataManager` nor `sgr_intf_*` functions. The S20+
Mapper 2.1 is just an AOSP passthrough wrapper over that Gralloc1 module and does
not have the modern SGR metadata implementation. Therefore, the SGR mapper cannot
be copied over the Exynos 990 mapper: it expects another handle layout, other
format tables, another metadata area and another allocation contract.

### The API generations are also different

| Device | Allocator | Mapper | Composer | Backend |
| --- | --- | --- | --- | --- |
| Exynos 990 target | HIDL 2.0 | HIDL 2.1 passthrough | HIDL 2.3 | Mali/Samsung Gralloc1 |
| R11s | HIDL 4.0 | HIDL 4.0 `*-impl-sgr` | HIDL 2.4 | Samsung SGR |
| S26+ | AIDL 2 | Stable-C Mapper 5 | AIDL Composer3 4 | Samsung SGR |

The S26+ allocator depends directly on `mapper.stableC-impl-sgr.so`,
`libeis_utils.so`, `libgralloctypes.so` and `libion_exynos.so`. The
Composer3 service also requires the S26+ `libui`, `libexynosdisplay` and HWC
extensions. These components are not interchangeable with the Exynos 990 stack.

### GPU and rendering backend

The analyzed y2s/S20+ vendor contains `libGLES_mali.so`, `vulkan.mali.so` and the
Mali/AFBC-based `gralloc.exynos990.so`. The S26+ vendor does not contain that
Mali pair; it uses `vulkan.samsung.so`, the SGR backend and Composer3. This is
consistent with an Xclipse/SGPU GPU instead of the Exynos 990 Mali path.

Even if both use ION/DMA-BUF at some layer, the GPU driver defines private
formats, modifiers, alignment, cache, fences and metadata. That is why the
similarity of the AIDL APIs does not turn the S26+ mapper into a donor
compatible with y2s.

## Consequences for the bridge

The current bridge strategy is correct: expose modern allocator and mapper APIs
while forwarding allocation, import, lock/unlock and ownership to the
original Exynos 990 Gralloc1. The SGR samples must be used only as a
contract and metadata reference.

The bridge now implements the Stable-C surface required by the framework without
changing the native handle layout:

1. `listSupportedMetadataTypes()` describes all mandatory standard getters
   and the setters for dataspace, blend mode, SMPTE 2086 and CTA 861.3.
2. `setMetadata()` validates the AOSP serialized stream and keeps the mutable fields
   per backing store, so different imports of the same buffer see
   the same value.
3. `flushLockedBuffer()` and `rereadLockedBuffer()` check that the buffer is
   locked and perform the standard DMA-BUF barrier when the kernel offers it.
   Gralloc1 stays responsible for lock/unlock and fences.
4. Plane layout, crop, FourCC format, allocation size, protection and
   stride are derived only from the already verified Gralloc1 callbacks.

The original descriptor name, the private DRM modifier and dynamic HDR 2094
do not exist in the public Exynos 990 callbacks. The bridge uses a fallback
name/modifier and marks HDR 2094 as unsupported; it does not inject private SGR
offsets nor copy S26+ binaries.

## Next implementation boundary

1. Keep `gralloc.exynos990.so`, the Mali userspace and the Samsung Exynos 990
   HWC2 without replacement.
2. Extend the bridge's standard metadata adapter using only verified Gralloc1
   callbacks and a per-process metadata cache when the framework
   requires a mutable field.
3. Add a trace mode that records the Mapper 5 method, buffer ID, usage,
   format, lock/unlock results and fences without dumping the buffer
   contents.
4. Run the existing allocation test together with camera, video, screen
   suspend/resume and prolonged gaming before changing the VINTF selection.
5. Remove compatibility patches only after `service list`,
   `lshal`, `dumpsys SurfaceFlinger` and DMA-BUF accounting confirm
   that the bridge is the active path and stays balanced.

No R11s or S26+ SGR binary must be installed in the y2s vendor. The
useful result of those vendors is the recovered map of APIs and metadata, not a
binary donor.

## Camera contract confirmed in the y2s binary (2026-10-22)

Besides the exported symbols, `mali_gralloc_lock_ycbcr()` and
`mali_gralloc_lock_flex_async()` were disassembled in the original
`gralloc.exynos990.so`. The Stable-C implementation uses only the
fields confirmed in that path:

| Handle field | Offset | Use observed in the driver |
| --- | ---: | --- |
| allocation format used by lock/flex | `0x50` | selects `0x200`, `0x201` and the supported flexible formats |
| Y stride | `0x5c` | Y plane stride |
| chroma offset | `0x68` | base of the interleaved chroma or one YV12 plane |
| chroma stride | `0x6c` | common Cb/Cr stride |
| second YV12 offset | `0x78` | the other YV12 chroma plane |

The disassembly confirms that `0x200` is NV12 (Cb at `offset`, Cr at
`offset + 1`), `0x201` is NV21 (Cr at `offset`, Cb at `offset + 1`) and YV12
keeps Cb at `+0x78` and Cr at `+0x68`. The mapper does not assume the offsets of
`mapper.stableC-impl-sgr.so`; they belong to another handle and another GPU.

The same symbols show that the driver rejects AFBC when trying to produce an
`android_flex_layout` and requires `LOCK_FLEX` for the compatible YUV formats.
That is why the bridge converts `lock()` to `GRALLOC1_FUNCTION_LOCK_FLEX` for those
formats and returns an explicit error for an internal format the driver cannot
describe safely. That rejection is preferable to fabricating
planes that would make `ImageReader.nativeCreatePlanes()` receive null pointers.
