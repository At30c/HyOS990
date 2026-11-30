# Camera buffer driver split

This document defines the implementation split for y2s/Exynos 990. The
goal is to modernize the buffer semantics with AIDL without replacing the
proprietary blobs or mixing the Mali `private_handle_t` with the S26+ SGR handle.

## Layers that must not be mixed

| Layer | y2s implementation | Responsibility | Comparison source |
| --- | --- | --- | --- |
| Physical backend | `gralloc.exynos990.so` | ION/DMA-BUF, allocation, retain/release, lock and unlock | original S20+ driver |
| Camera contract | `libGrallocMapperCamera.so` and `camera.exynos990.so` | HIDL/Camera3 ABI, `0x11d`, `LOCK_FLEX`, combined usages | S20+ disassembly and runtime |
| Modern adapter | `mapper.cpp` and `allocator_service.cpp` | AIDL Mapper/Allocator, metadata and usage conversion | S26+ Stable-C |
| Compatibility facade | `camera_mapper_compat.cpp` | Export only the symbols the HIDL HAL already calls | S20+ ABI |
| Composition | `composer3_contract.cpp`/HWC2 backend | Composer3 on top of the original HWC2 | S26+ callback flow |

The physical backend is still opened through `hw_get_module()` and is not
rebuilt. The S26+ only provides the semantics of `importBuffer`, `lockYCbCr`,
`PlaneLayout`, metadata and fences.

## Preserved S20+ physical contract

The adapter must keep:

* the Exynos 990/Mali `private_handle_t`;
* the camera private format `0x11d` as an opaque handle;
* the callbacks `mali_gralloc_lock_async`, `mali_gralloc_get_num_flex_planes`,
  `mali_gralloc_lock_flex_async` and `mali_gralloc_unlock`;
* `hw_module_t = nullptr` in the private calls observed in the original mapper;
* the combined usage received by the HAL, without splitting producer/consumer before
  the private call;
* the offsets and strides confirmed in the handle: `+0x50`, `+0x5c`, `+0x68`, `+0x6c`
  and `+0x78`;
* ownership of acquire/release fences exactly once.

A transportable `PlaneLayout` must not be published for `0x11d` while the
driver has not proven FD indices and physical offsets. In that case AIDL must
return `UNSUPPORTED`, preserving the camera's HIDL route.

## Modern semantics compared with the S26+

| Operation | S26+ | y2s adaptation |
| --- | --- | --- |
| Import | `GraphicBufferMapper::importBufferNoValidate` | Gralloc1 clone + retain |
| YUV lock | `lockYCbCr` → `CameraFormatManager` | Mali `LOCK_FLEX` → `YCbCrLayout` |
| Planes | SGR `PlaneLayout` with public offsets/FDs | metadata only for provably linear formats |
| Fence | Stable-C consumes acquire and returns release | Mali helper consumes acquire and `unlock` returns release |
| Handle | SGR | Mali `private_handle_t` |
| Protected | no CPU map | `IMapper::lock` returns `UNSUPPORTED` |
| Provider | Camera Provider AIDL v3 | Camera Provider HIDL stays in the first phase |

The equivalence to be audited is behavioral, not binary layout. Any difference
in handle, FD, modifier or ownership is expected when the operation uses the
S20+ backend and must be handled explicitly.

## HIDL facade

`camera_mapper_compat.cpp` is the only layer that knows the mangled C++ names
requested by `libexynoscamera3.so`. It must only:

1. receive the existing HIDL call;
2. forward it to the S20+ contract adapter;
3. convert the result to `YCbCrLayout` and the HIDL error code;
4. return the release fence without changing ownership.

It must not register a global AIDL allocator, interpret an SGR handle or call
S26+ private classes directly.

## Promotion order

1. Build and audit each layer separately.
2. Validate preview, still, video, ZSL and ImageReader while keeping HIDL in the camera.
3. Validate RAW, protected buffers and fences under load.
4. Adapt the Camera3 clients to the AIDL mapper.
5. Only then remove the camera's HIDL dependencies and consider the AIDL provider.

Until step 4, `EXYNOS990_DISABLE_HIDL_ALLOCATOR=1` must remain blocked
by the client audit.
