# Exynos 990 Stable-C mapper audit

This audit was done before enabling the global AIDL allocator. The
goal was to make the Composer3 private mapper safer without changing the
global path used by the camera: the vendor HIDL allocator and mapper
keep serving Gralloc1/Mali and `libGrallocMapperCamera.so`.

## Sweeps performed

The contracts for import, lock/unlock, nested locks, fences, DMA-BUF, metadata,
YUV layouts, native handles and the error paths of the camera private format
`0x11d` were reviewed. The cross build was run with:

```sh
platform/exynos990/patches/graphics_aidl/build.sh
```

The `bridge_test` test now also checks that a malformed native handle is
rejected before reaching Gralloc1, that `setStandardMetadata()` rejects a
null pointer with a payload, and that a zeroed AIDL region is normalized to the
whole buffer. The YUV test still checks `PLANE_LAYOUTS`, usage conversion
with `CAMERA_OUTPUT`, `LOCK_FLEX`, fences, flush/reread and double release.

### Updated AIDL allocator (2026-10-24)

The service `android.hardware.graphics.allocator-V2-service.exynos990` now
also queries the original gralloc in `isSupported()`: it builds the descriptor,
makes a real test allocation, queries the stride and frees the buffer before
answering. This way the framework does not get `true` for a format the
proprietary driver would reject. AIDL flags with no equivalent in the Gralloc1
descriptor (`GPU_CUBE_MAP`, `GPU_MIPMAP_COMPLETE`, `HW_IMAGE_ENCODER` and
`FRONT_BUFFER`) are now refused explicitly instead of silently dropped.

`bridge_test` was extended to check a valid descriptor, zero width and
`GPU_CUBE_MAP`. With the freshly built service and mapper loaded from
`/data/local/tmp`, the test passed 100 iterations, including import,
metadata, lock/unlock, fences, YUV/LOCK_FLEX and double release. The validation
was done against the original y2s `gralloc.exynos990.so`; no S26+ blob
was used.

## Fixes applied

* Metadata is now tied to the exact handle when `GET_BACKING_STORE` returns
  zero. When there is a valid identifier, imports of the same allocation keep
  sharing the metadata.
* `importBuffer()` validates the version, count and fd/int limits of the
  `native_handle_t` and zeroes the result on every error path.
* `lock()` accepts the region `{0,0,0,0}` as the full region, validates limits and
  rejects inverted regions or regions outside the allocation.
* `lock()` rejects bits that do not belong to the CPU usage domain, as the
  AIDL contract requires, instead of silently ignoring them.

## State for the next step

The private Stable-C mapper builds and is audited, but still uses the
original Gralloc1/Mali for the physical execution of buffers. The global AIDL
allocator stays off (`EXYNOS990_AIDL_GRAPHICS=0`) at this step so the
camera stays on the already validated HIDL path. The next step is a controlled
boot with the global allocator VINTF/init; before changing the default, camera,
ImageReader, MediaCodec and prolonged composition still need to be observed
with the framework actually selecting the AIDL instance.
