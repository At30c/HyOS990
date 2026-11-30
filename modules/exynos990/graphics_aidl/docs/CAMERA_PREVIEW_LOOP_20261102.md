# Diagnosis of the y2s preview loop — 2026-11-02

## Result

The loop visible in the Samsung Camera preview does not originate in the sensor, in
the proprietary Camera3 or in the AIDL provider's result transport. It happens in the
Composer3 bridge used to present the camera's private stream.

The broken path uses only the `PRIVATE`/`IMPLEMENTATION_DEFINED` stream:

- AIDL stream `6` in the transition log;
- public format `0x22`, converted by the Exynos HAL to the private format
  `0x11d`;
- thirteen registered buffers, with IDs `13` to `25`;
- roughly 30 requests and 30 buffer results per second.

When the preview works again, Samsung Camera switches
`mainPreview=1` to `mainPreviewCb=1`. The requests leave private stream `6`
and start using YUV stream `12`. The sensor and the backend stay the same;
only the presentation route changes.

## Why the image forms a short looping video

In the Composer3 contract, a `Buffer` carries the `native_handle` when registering or
replacing a slot. When the same slot is reused in later frames, the
framework may send only the slot number and a new acquire fence.

The library installed on the device is the old revision:

```text
10ebbb83e93a29cdefac080393c48be6cd11b7637f21bef35b6432d3934d3a5a
/vendor/lib64/libexynos990_composer3_contract.so
```

That revision converts `0x11d` to RGBA when it receives the handle, but keeps
the previous RGBA when the next frame reuses the slot without resending the
handle. Since the BufferQueue of the observed session rotates thirteen slots, the HWC
presents the thirteen old conversions again. The visual result is
exactly a short repeated clip.

A notification, the back gesture or popup mode can mask the failure
because Samsung Camera recreates the `SurfaceView` or switches to
`mainPreviewCb`, which uses YUV and does not go through that private cache the same way.

## Evidence ruled out as the main cause

`Failed to get Internal Bayer Buffer` and `Invalid bayer buffer index` appear
every five frames also in the HIDL logs and in the working popup mode.
These events are part of the Samsung HAL internal scheduling and do not explain
the loop by themselves.

The AIDL provider keeps delivering private stream buffers at a normal
cadence during the symptom. Therefore, limiting `pendingNativeFrames_`, reducing
`maxBuffers` or changing when the provider releases a request may
change stability and latency, but does not update the RGBA content that the
old Composer3 keeps per slot.

## Why the latest patches did not reach the test

The manual image installed on 11/02 changed only:

```text
vendor/bin/hw/android.hardware.camera.provider-V4-service.exynos990
```

The record of that installation is in
`out/target/y2s/repack-camera-aidl-dd-20261101/INSTALL_RECORD.md`. The
repacked tree kept the Composer3 library with hash `10eb...a5a`.

The newer prebuilt already contains the update for a slot without a handle:

```text
78c00483060afab982f09149588ce3640970170f1a8fe3050c520e133f8e01b5
prebuilts/exynos990/graphics_aidl/vendor/lib64/
libexynos990_composer3_contract.so
```

In `handleForBuffer()`, that revision looks up the private handle retained for the
slot and calls `convertCameraSource()` again with the new acquire fence. It
also keeps the previous RGBA only while the current fence has not yet
signaled, and controls the reuse of output buffers through the release fences.

## Static validation

The old and the new library have:

- the same `SONAME`, `libexynos990_composer3_contract.so`;
- the same list of ELF dependencies;
- the same exported public symbols;
- identical Composer3 V5 ABI and `libexynos990_graphics_compat.so` backend.

The module audit recognized the new ELF as ARM64 and confirmed the Binder
factory, the HWC2 callbacks and the acquire/present/release fence transport.

## Next validation

The next test must replace only
`vendor/lib64/libexynos990_composer3_contract.so` with revision `78c...01b5`,
repack the same EROFS vendor preserving `fs_config`, SELinux contexts,
UUID, geometry and AVB footer, and then confirm:

1. continuous `mainPreview` preview without opening the popup;
2. reuse of the thirteen slots without repeated content;
3. no green or black preview;
4. capture, video, camera switch and resolution change;
5. release fences without continuous growth of the RGBA pool.

This revision still needs on-device validation. The analysis shows why
the current image keeps the loop and which artifact was not installed; it must not
be declared final before the runtime test.

## In-depth measurement after the loop fix (11/02)

Revision `78c00483060afab982f09149588ce3640970170f1a8fe3050c520e133f8e01b5`
was installed and the slot loop was fixed. The remaining preview was slow,
so the diagnosis moved to measuring the real process instead of only inferring
from the code.

With Samsung Camera in the foreground and the device awake, `simpleperf`
collected 10,180 samples in six seconds from the Composer3 process. `88.82%` of the
samples were at offsets `0x32ecc`, `0x32ed0` and `0x32ef0` of
`libexynos990_composer3_contract.so`. The disassembly identifies those offsets
as the NEON loop that converts NV21 to RGBA. The measured load was half
of one core (`3,000 ms` of `task-clock` in six seconds); it is not a stall
of the camera provider.

The reproducible probe
`src/libyuv_runtime_probe.cpp` was created. It runs in
`/data/local/tests/vendor`, which uses the vendor linker namespace, with a
1440x1080 NV21 of VU/CrCb identical to the observed `0x11d` layout. Results on y2s:

| route | time per frame | result |
| --- | ---: | --- |
| current NEON | 1.694 ms | reference |
| proposed safe NEON | 1.415 ms | same RGBA bytes, 16.5% faster |
| `libyuv::NV21ToABGR` | 2.344 ms | correct RGBA channels, slower |

The probe also revealed that the current loop calls `vld2_u8()` and reads 16 bytes of
chroma for eight pixels, although only eight bytes (four VU pairs) are
needed. On the last row of the image this goes eight bytes past the buffer;
without a guard tail the test ends in `SEGV_ACCERR`. The safe variant
uses `vld1_u8()` followed by NEON deinterleaving, preserves exactly the RGBA
hash of the current route and removes that out-of-bounds read.

`dlopen("/system/lib64/libyuv.so")` is correctly blocked for a vendor
process, while `dlopen("libyuv.so")` works through the namespace. Even so,
the benchmark shows that importing libyuv is not an optimization for this SoC. The
next production change should be only replacing the unsafe NEON load with the
safe one plus a real preview measurement; it must not introduce
libyuv as a dependency.
