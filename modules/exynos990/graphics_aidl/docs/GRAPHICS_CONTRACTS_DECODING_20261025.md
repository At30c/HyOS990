# Consolidated decoding of the graphics contracts — y2s/Exynos 990

Audit date: 25/10/2026  
Scope: `y2s`/`y2slte` with the S20+ Exynos 990 vendor and the
`SM-S947B_EUX` vendor used only as an Android 17 architecture reference.

This is the reference document for the graphics modernization. It consolidates the
disassembly of the binaries, the device tests and the integration audit.
It does not install, copy or use any S26+ blob on y2s.

> **Mandatory reading:** an ELF dependency, an offset read by a blob and
> a log observation are different kinds of evidence. The document marks that
> limit in each conclusion. If there is a conflict with a historical note,
> the evidence classified below and the hash of the analyzed binary prevail.

## 1. Result on one page

1. The physical backend is still the original y2s set:
   `gralloc.exynos990.so` for allocation/mapping and
   `hwcomposer.exynos990.so` for composition. The new AIDL layer is a
   facade that calls that backend; it is not a new Mali/SGR driver.
2. y2s can expose an AIDL v2 allocator and a Stable-C v5 mapper, but that
   does **not** make the HIDL ABI removable. There are eight clients with a HIDL
   `getService()` call and there is no 32-bit Stable-C mapper yet.
3. The S26+ uses SGR: handle, metadata, services, VINTF and Composer are a different
   stack. It serves to study the public AIDL contract, never as a binary
   or offset donor.
4. The private preview format `0x11d` is still opaque. The new CPU path
   gets zeroed planes in a current session; the green is the conversion of
   `Y=Cb=Cr=0`, not evidence of a faulty sensor. That does not authorize
   classifying the buffer as AFBC, SBWC, linear or multi-FD.
5. The safe order is: document/validate each y2s contract, preserve the
   proprietary path when there is no proven translation, and return
   `UNSUPPORTED` for metadata the Mali handle does not describe.

## 2. How the evidence was classified

| Mark | Meaning |
| --- | --- |
| **[ELF]** | ELF header, `DT_NEEDED`, dynamic symbol, VINTF, init or SELinux read directly. |
| **[ASM]** | ARM64 instruction or control flow disassembled from the binary whose hash is on this page. |
| **[RT]** | Behavior seen on the device or in a test that was run. |
| **[INF]** | Plausible technical inference, not yet demonstrated. It cannot become final code without a test. |

The reproduction commands are in
[`decode_graphics_contracts.sh`](../decode_graphics_contracts.sh). The script is
read-only: it writes the report to standard output, mounts no image and does not
start a build.

## 3. Samples and binary identity

The offsets and conclusions below belong to the exact samples in this table.
Before repeating a change, check the hash: a different firmware may
keep the SONAME and change the private structure.

| Role | Analyzed file | SHA-256 |
| --- | --- | --- |
| y2s Gralloc1/Mali backend | `out/target/y2s/vendor-gralloc5-20261025/lib64/hw/gralloc.exynos990.so` | `1dd0cd1c9d20b224f63f780bfc647f828203e3fb2b5654172aa6d86aed9b70e7` |
| y2s HIDL 2.1 mapper | `out/target/y2s/work_dir/vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so` | `b80b5e191750144137eb1e85b761dd7b4cc144c5f42b04a74810c254f6d4e022` |
| y2s camera private mapper | `out/target/y2s/vendor-gralloc5-20261025/lib64/libGrallocMapperCamera.so` | `2d4fd0175db7be753a8802bea85e057fd4bb727f5ed255429d78ff860d6eb482` |
| y2s HWC2 | `out/target/y2s/work_dir/vendor/lib64/hw/hwcomposer.exynos990.so` | `a5e643d67fe17d183c8fc4b8e214d73dcbc06f05949b84a444933fd86612ee17` |
| SGR Stable-C mapper | `out/fw/SM-S947B_EUX/vendor/lib64/hw/mapper.stableC-impl-sgr.so` | `e7e8acdcf18025b0939e6c4cb32189d6d1dd50a43d18c1fd5a0f6017d964eaea` |
| SGR AIDL allocator | `out/fw/SM-S947B_EUX/vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr` | `f6ebbc7cf27e59335f4fce833bcc3a1300d9fda1a3f0581ea3aa7857241eeed3` |
| SGR Composer3 | `out/fw/SM-S947B_EUX/vendor/bin/hw/android.hardware.graphics.composer3-service.exynos` | `18ee8f19d392d481ca5918fd9094f9023e35a33dae38bb38df1e91bbaeb54d1e` |

The three y2s libraries are ARM64, Android 30 and stripped. The three S26+
samples are ARM64, Android 36 and stripped. `stripped` does not prevent auditing
dynamic symbols, strings, relocations and code, but it prevents assigning names
to private fields without additional evidence.

## 4. Map of the real stack

```text
                           Android 17 framework
                                      |
                        Gralloc5/AIDL when declared
                                      |
       +------------------------------+-----------------------------+
       |                                                            |
mapper.exynos990_compat.so                                  AIDL v2 allocator
       |                                                            |
       +-------------- libexynos990_graphics_compat.so ------------+
                                      |
                         gralloc.exynos990.so (Gralloc1/Mali)
                                      |
                                ION / DMA-BUF

Camera HAL ─ libGrallocMapperCamera.so ─ Mali/Gralloc1 callbacks
SurfaceFlinger ─ AIDL Composer3 bridge ─ HWC2 ─ hwcomposer.exynos990.so
```

The diagram does not say every process always uses AIDL. The selection depends
on the VINTF, the published service, the SELinux context and the process
architecture. The proprietary camera still has a direct route to the
HIDL/Gralloc1 mapper. The new Composer3 converts the framework interface to HWC2;
it does not turn HWC2 into an SGR driver.

## 5. The y2s Gralloc1/Mali backend

### 5.1 Dependencies and exported surface

`gralloc.exynos990.so` depends on `libhardware`, `liblog`, `libcutils`,
`libGLESv1_CM`, `libion_exynos`, `libsync`, `libutils`, `libnativewindow`,
`libc++`, `libc`, `libm` and `libdl` **[ELF]**. The dynamic routines found
group like this:

| Group | Relevant entry points recovered |
| --- | --- |
| Allocation/format | `mali_gralloc_allocate`, `mali_gralloc_select_format`, `mali_gralloc_get_format_internal`, `mali_gralloc_derive_format_and_size` |
| Ownership/import | `mali_gralloc_reference_retain`, `mali_gralloc_reference_release`, `mali_gralloc_get_backing_store_internal` |
| ION | `mali_gralloc_ion_map`, `mali_gralloc_ion_unmap`, `mali_gralloc_ion_sync_start`, `mali_gralloc_ion_sync_end` |
| CPU lock | `mali_gralloc_lock`, `mali_gralloc_lock_ycbcr`, `mali_gralloc_lock_flex_async`, `mali_gralloc_unlock` |
| Descriptor/legacy metadata | getters/setters for dimension, layer count, producer/consumer usage and the internal descriptor |

That confirms the material execution of the buffer stays in this blob. The
AIDL allocator must preserve this backend's import/release and lock/unlock
instead of fabricating a second ION controller.

### 5.2 Ownership, import and synchronization

The Gralloc1 path clones the `native_handle` on import and keeps per-process
references; the final release unmaps/releases the ION state before discarding
the clone **[ASM]**. So:

* `importBuffer()` and `freeBuffer()` must be paired exactly once per
  clone, even if two processes point to the same backing store;
* no adapter may close the FDs of the borrowed handle;
* a CPU lock must be followed by an unlock in the same backend that did the lock;
* the backing store identifier is useful to group metadata, but it does not
  replace the driver's reference count.

`mali_gralloc_lock_flex_async()` consumes a valid acquire fence: it first
calls `sync_wait(fence, -1)` and then `close(fence)` **[ASM]**. Whoever forwards
the fence must transfer its ownership exactly once; waiting or closing again in the
bridge creates a deadlock, `EBADF` or premature use of the buffer.

### 5.3 Minimal validation of `private_handle_t`

The analyzed lock only accepts this firmware's variant when the header passes
its checks: `native_handle.version == 12`,
`numFds + numInts == 65` and magic `0x03141592` at `+0x20` **[ASM]**. These are
validation invariants, not a universal Android specification.

| Offset from the start of the handle | Role read by the y2s blob | Evidence and limit |
| --- | --- | --- |
| `+0x00`, `+0x04`, `+0x08` | version, number of FDs, number of ints | `native_handle_t` header; only valid before any private cast. |
| `+0x20` | y2s structure magic | Validated by the lock. Never use it as an SGR magic. |
| `+0x24` | private flags | Consulted in lock branches; no full published semantics. |
| `+0x28`, `+0x2c` | width and height | Recovered in the validation/description of the handle. |
| `+0x30` | `frameworkFormat` | It is the field read by the exported symbol `mali_gralloc_get_format_internal()` in the audited blob. The symbol name is misleading; it does not prove the `internal_format` of the `ExynosGraphicBufferMeta` class. |
| `+0x38`, `+0x40` | producer and consumer usage | They are distinct Gralloc1 domains; they must not be added/masked as a single AIDL flag. |
| `+0x48` | `internal_format` of the Exynos metadata | `libexynosgraphicbuffer.so` reads this `u64` in `get_format()`/`get_internal_format()`; the bridge now accesses it directly after validating the handle. |
| `+0x50` | `alloc_format` used by the lock/flex routes | `mali_gralloc_lock_*` reads the low32 of this field; the format table and the private case `0x11d` belong to this allocation selection. |
| `+0x5c` | Y stride | Used in the known y2s NV12/NV21/YV12 routes. |
| `+0x64` | vstride observed by the Exynos metadata | Read by `ExynosGraphicBufferMeta::get_vstride()`; not automatically equal to the byte stride at `+0x5c`. |
| `+0x68`, `+0x6c` | chroma offset and stride | Used in the known routes, not in every private format. |
| `+0x78` | second chroma offset | Known YV12 path. |
| `+0x94` | stride returned by `ExynosGraphicBufferMeta::get_stride()` | A distinct read observed in the metadata blob; correlating it with `+0x5c` requires a real handle and must not be assumed. |
| `+0x108` | flag consulted by `ExynosGraphicBufferMeta::is_afbc()` | Only indicates what that metadata considers AFBC; it is not proof of a DRM modifier without validating the layout. |
| `+0xa0` and neighbors | per-process virtual mapping | A transient address after import/map; never serialize or copy it between processes. |

The plane offsets are only proven for the formats publicly
identified in y2s itself (`0x200` NV12, `0x201` NV21 and YV12). They do not
automatically describe every format the application sees, especially
`0x11d`.

### 5.3.1 Proven distinction between the three formats

A second sample, `libexynosgraphicbuffer.so` (SHA-256
`0da060a9fe7ee620143322f96a4d4837f00fef01d2dd403141dd691d60086caf`), allows
separating the fields the Gralloc1 blob exposes with ambiguous names **[ASM]**:

| API/routine | Observed read | Safe interpretation |
| --- | --- | --- |
| `mali_gralloc_get_format_internal(native_handle_t*, int*)` | `w` at `handle + 0x30` | this version's `frameworkFormat`, despite the exported name. |
| `ExynosGraphicBufferMeta::get_format()` | `w` at `handle + 0x48` | low32 of `internal_format`. |
| `ExynosGraphicBufferMeta::get_internal_format()` | `x` at `handle + 0x48` | the full 64-bit `internal_format`. |
| `ExynosGraphicBufferMeta::get_frameworkFormat()` | signed `w` at `handle + 0x30` | the format requested by the framework. |
| `mali_gralloc_lock_flex_async()` | low32 at `handle + 0x50` | `alloc_format` used to choose the plane entry. |

The same `private_handle_t` can therefore hold different values at
`+0x30`, `+0x48` and `+0x50`. The bridge no longer uses the ambiguous symbol on the
modifier path: the Stable-C route reads `+0x48` directly only after validating
the version, `numFds + numInts == 65`, the magic and the handle size. A high word
observed in linear GPU buffers is accepted only when the low32 has no
modifier bits; for unknown non-linear combinations, the decoder
rejects the high word or any private bit. That is a protection, not
proof that the firmware produces AFBC.

### 5.4 Formats, AFBC and modifiers

The blob contains 59 entries in the format table and exports
`mali_gralloc_get_format_internal()` **[ELF/ASM]**. The strings and branches
confirm that:

* compatible YUV formats must use `LOCK_FLEX`;
* `LOCK_FLEX` may refuse AFBC buffers because a flexible layout does not
  represent them;
* AFBC buffers cannot be mapped as a common linear CPU buffer;
* the format/usage combination is validated before the map;
* unknown formats must fail, not receive an invented modifier.

In y2s's own probes, the exported symbol returned `0x1` for a real RGBA
and `0x23` for the test YUV allocation. Those values are the
`frameworkFormat` read at `+0x30`, not a measurement of the `internal_format`
at `+0x48`. The mapper published `DRM_FORMAT_MOD_LINEAR` for the real RGBA
**[RT]**. The AFBC decoder code exists and now receives the validated field at
`+0x48`, but the allocator did not produce a real AFBC handle in the test. So
only the linear path is validated at runtime.

In this session's direct test, the handle values were captured before the
release **[RT]**:

| Request | `+0x30` framework | `+0x48` internal (64 bits) | `+0x50` alloc |
| --- | ---: | ---: | ---: |
| RGBA GPU | `0x00000001` | `0x0000000100000001` | `0x00000001` |
| RGBA CPU linear | `0x00000001` | `0x0000000000000001` | `0x00000001` |
| test YUV 420 | `0x00000023` | `0x0000000000000011` | `0x00000011` |

The high word `1` of the GPU RGBA is an extension observed in the allocator itself and
cannot be dismissed as an error. The bridge accepts it only when the low32 is
linear; high words in combinations with modifier bits stay rejected.

**Do not infer:** `0x11d` was not shown to be AFBC, SBWC, DCC, linear or
a specific DRM modifier. Nor should bits, modifiers or
layouts of the S26+ SGR be reused.

## 6. HIDL mapper, the camera and the private format `0x11d`

### 6.1 The camera's original path

`libGrallocMapperCamera.so` preserves the HIDL ABI of `GrallocMapperCamera` and
depends on `android.hardware.graphics.mapper@2.0.so` **[ELF]**. The disassembly
of the `Mapper::lock(..., YCbCrLayout*)` overload confirms the sequence below
**[ASM]**:

1. calls `mali_gralloc_get_num_flex_planes(nullptr, handle, ...)`;
2. calls `mali_gralloc_lock_flex_async(nullptr, handle, usage, rect, layout,
   fence)`;
3. converts the flex planes into `YCbCrLayout`;
4. on unlock calls `mali_gralloc_unlock(nullptr, handle)`.

The first argument is null in those calls, exactly as in the stock mapper.
`ExynosCameraStreamAllocator::lock` of `libexynoscamera3.so` passes
`fence=-1` on that route **[ASM]**. A compatible replacement must keep the
SONAME, the C++ symbols and those semantics; switching to an independent Gralloc1
module or arbitrarily changing the combined usage already caused request
errors in the past.

### 6.2 What was really observed in the preview

In the historical capture that produced photo/video, the bridge recorded for the
`0x11d` preview: size `2,332,800`, geometry `1440x1080`, stride
`1440/1440`, and distinct Y and chroma virtual pointers **[RT]**. That proves
that path received two different virtual ranges. It does not prove, by itself,
that there are two FDs, what the modifier is, whether there is compression or what the
physical layout behind ION is.

In the most recent session of the CPU converter in the Composer, the same kind of flow
arrived with producer usage `0x60`, consumer `0x900` and a computed legacy usage
`0x933`. `LOCK_FLEX` returned a valid plane geometry, but the Y/Cb/Cr samples
were `0/0/0`; an RGBA read gave `0/135/0` **[RT]**. The
YUV→RGB conversion does that for null samples, explaining the green preview.

Bounded conclusion: the CPU mapping used on that path does not see useful
content at that moment. The hypotheses still open are the cache/fence domain,
the per-process ION map, private plane usage/semantics or an opaque
producer/consumer that is not CPU-readable. There is not enough proof to blame EDEN, the
sensor, AFBC or the whole camera.

### 6.3 Table structure and the `0x11d` case

In the Gralloc1 sample, the `formats` table starts at `0x5d60`, has 59 entries
of 28 bytes and the entry associated with the `0x11d` flow is around `0x60c4`
**[ASM]**. In that entry, byte `+0x05` indicates three flexible planes and
byte `+0x1a` indicates the observed layout variant. The switch of
`lock_ycbcr()` does not accept `0x11d`; the correct path is `lock_flex_async()`, which
has its own dispatch for that selection. That explains why converting the
private buffer through a generic `YCbCrLayout` produces a green or zero result without
the sensor necessarily failing.

### 6.4 Correct action for `0x11d`

While there is no description recovered from the driver for `0x11d`, the
adapter must:

* keep the original private handle on the HWC/Mali path;
* record only metadata that comes from the driver itself;
* not derive offset, modifier, subsampling or number of FDs by guessing;
* prefer an explicit error to converting into a synthetic RGB/YUV;
* instrument the structure and the lock results without logging image
  content, before changing the semantics of a real buffer.

## 7. The y2s Stable-C mapper and AIDL allocator

The local adapter has three different responsibilities:

| Component | Responsibility | Does not do |
| --- | --- | --- |
| `mapper.exynos990_compat.so` | Stable-C entry point in the client process; translates metadata that Gralloc1 proves | Does not become an SGR mapper nor change the Mali handle. |
| `android.hardware.graphics.allocator-V2-service.exynos990` | AIDL Binder allocation service | Does not replace ION/Mali; forwards to the original Gralloc1. |
| `libexynos990_graphics_compat.so` | Shared Gralloc1 callback/bridge table | Is not a generic library able to satisfy SGR SONAMEs. |

The Stable-C mapper must be considered an *in-process* library. That is why
a binary only in `vendor/lib64/hw/` does not cover 32-bit processes. The
Binder allocator can serve clients of another architecture through Binder, but the
mapper is loaded inside the client that uses `GraphicBufferMapper`.

### 7.1 The preview fence in Composer3

In the first implementation of `CameraRgbConverter`, the acquire fence received
from Composer3 was duplicated only to keep local ownership and then
closed before calling `mali_gralloc_lock_flex_async(..., fence)`. That was
wrong for the composition path: the camera producer could still be
filling the DMA-BUF when the converter read the planes. The original y2s
callback waits for and closes a non-negative fence on its own, as confirmed in
the function's disassembly.

The converter now hands that duplicate directly to the callback. That way,
gralloc does the wait and the invalidation/cache maintenance at the right moment,
before the Y/Cb/Cr read. This is a synchronization fix based on y2s's own
contract; it does not change `private_handle_t`, does not import S26+ SGR
offsets and does not turn `0x11d` into an arbitrary public format.

The symptom that motivated the change was `LOCK_FLEX` returning a valid geometry,
but `0/0/0` samples, which the YUV→RGBA conversion showed as green. The final
validation requires a new camera session with the bridge loaded; if the samples
stay null even after the fence, the problem becomes the driver's private
mapping/cache, not the composition order.

The AIDL service requires a coherent VINTF, rc, file context, service context and
permissions before being selected. In particular, the Stable-C name
needs:

```text
mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0
```

Without that label servicemanager may treat the name as
`default_android_service`, deny SurfaceFlinger's `find` and make it fall back
to the HIDL fallback **[RT]**.

## 8. How the framework chooses AIDL or HIDL

The system `libui` has both ABI families in `DT_NEEDED`. That alone
does not mean the HIDL path is active. The recovered logic tries the
Gralloc5/Stable-C mapper first; then it tries Gralloc4, Gralloc3 and Gralloc2
**[ASM/ELF]**. AIDL only becomes the practical route when the mapper is loadable,
declared in the VINTF and authorized by servicemanager/SELinux.

The HIDL retirement report found in this set of files:

| Class | Clients found | Consequence |
| --- | --- | --- |
| `BLOCKER` — direct call to `getService()` | `system/lib64/libui.so`, `system/lib/libui.so`, `system/lib/libgui.so`, `vendor/lib64/camera.device@1.0-impl.so`, `camera.device@3.2-impl.so`, `camera.device@3.5-impl.so`, `vendor.samsung.hardware.camera.device@5.0-impl.so`, `android.hardware.graphics.composer@2.1-resources.so` | Do not delete the HIDL allocator/mapper. The client must be migrated or a compatible HIDL ABI provided. |
| `ABI-ONLY` — `DT_NEEDED`, no direct call found | `libGrallocMapperCamera`, `unihal_android`, `libexynosgraphicbuffer`, `libSecC2ComponentStore` and others | Still needs a runtime audit; it is not a license to delete the library. |

The camera HALs probe mapper V4→V3→V2. `libui` keeps fallbacks to
HIDL versions. Also, `system/lib/libui.so` and `system/lib/libgui.so` are
32-bit clients, while the current prebuilts of the new mapper are ARM64
only **[ELF]**. That is a blocker independent of the camera for a final
removal of HIDL.

## 9. Composer, HWC2, resolution and fences

`hwcomposer.exynos990.so` is a y2s HWC2 backend, linked to
`libexynosdisplay.so`, `libacryl.so`, `libExynosHWCService.so`, `libion.so` and
`libui.so` **[ELF]**. The disassembly/exports recover operations for:

* displays and configs: enumerate, name, size, DPI, vsync, active mode,
  groups and constraints;
* layer lifecycle: create/destroy, buffer, crop, frame, transform,
  blend, alpha, z-order, dataspace and damage;
* composition: client target, validate, changed composition, accept, present,
  release fences and readback;
* callbacks: hotplug, refresh, vsync and period change;
* HDR, color mode/render intent, per-frame metadata, virtual display and power.

The local Composer3 must translate AIDL commands into that HWC2 ABI. It must not
call the S26+ `ExynosDevice`, `ExynosDisplay` or `ExynosLayer`, because those
classes do not belong to the y2s HWC2. The practical order the Samsung HWC requires
is still:

```text
validate -> clientTarget -> acceptDisplayChanges -> present
```

The fences must follow the same ownership rule as the locks: acquire is consumed
once by the side that receives it; present/release are duplicated only when the
target interface requires a copy. Composer3 does not eliminate the physical HWC2 — it
wraps it.

The Composer HIDL RC may only be `disabled` when the y2s AIDL Composer3
is installed and published; keeping both sessions open for the same HWC2
caused a logical resolution switch without physical confirmation. That does not authorize
removing HIDL binaries, VINTF or resource libraries that are still
consumed.

## 10. The S26+ SGR/AIDL contract: a reference, not a donor

The S26+ declares an AIDL v2 allocator, a mapper `@5.0/stableC-impl-sgr` and an AIDL v4
Composer3 in the VINTF **[ELF]**. Its allocator depends directly on the SGR mapper;
they are a single contract stack. The relevant dependencies include:

| Part | Specific dependencies observed |
| --- | --- |
| SGR mapper/allocator | `libgralloctypes.so`, `libeis_utils.so`, `libion_exynos.so`, `libbinder_ndk.so`, `android.hardware.graphics.allocator-V2-ndk.so` |
| SGR Composer3 | `composer3-V4-ndk.so`, `vendor.samsung_slsi.hardware.graphics.extension.composer3-V5-ndk.so`, `libexynosdisplay.so`, `libExynosHWCService.so`, `libui.so` |

The SGR handle has a different ABI. The disassembly shows, among other fields,
magic at `+0x38`, handles/FDs at `+0x48`, bases at `+0x78`, metadata at
`+0xc8`, PID at `+0xd0`, CPU usage/lock at `+0xd8`, dimensions/format at
`+0xe4..+0xec`, usage at `+0xf0`, allocated format/layout at `+0x100..+0x104`,
planes at `+0x110` and versions near `+0x2c4/+0x2c8` **[ASM]**. That is
structurally incompatible with the y2s handle validated in section 5.

What can be reused from the S26+ is the **model**: explicit metadata,
validation by producer/consumer, camera/CPU/video/HWC separation, fence
management, coherent VINTF and SELinux. What cannot be copied is the blob,
SONAME, handle, offsets, SGR/SBWC/DCC modifier, service, label or Samsung
Composer3 extension.

## 11. Functional state by area

| Area | State with evidence | Pending for final promotion |
| --- | --- | --- |
| Allocation backend | The original Gralloc1/Mali works and is used by the AIDL adapter **[RT]** | Do not replace the blob while there is no equivalent implementation of every format and ION. |
| RGB/basic metadata | Import, release and the linear modifier were exercised **[RT]** | Cover every metadata type and the formats the framework actually requests. |
| AFBC/private modifiers | A conservative decoder exists | A real AFBC handle is missing to validate it. Unknown values must fail. |
| Camera on the legacy path | There are historical sessions with preview, photo and video **[RT]** | Actual RAW, protected buffers and prolonged stability. |
| Private preview on the new CPU path | Zeroed/green content observed **[RT]** | Decode the `0x11d` contract or preserve the original opaque route. |
| Composer3 over HWC2 | Configs, layers and fences have an adaptation base **[ELF/RT]** | A prolonged test of composition, hotplug, readback and advanced commands. |
| Global AIDL | Selection can work if the VINTF/SELinux integration is correct **[RT]** | Cover 32-bit processes and every legacy client. |
| HIDL removal | Blocked | Migrate/rebuild clients, provide ABI compatibility and a 32-bit Stable-C mapper. |

## 12. Next safe sequence

1. **Structural capture of `0x11d`:** log version, FD/int count,
   magic, usages, internal/requested format, flags and the result of each lock in the
   same process. Do not log pixels nor copy camera data.
2. **Controlled lock comparison:** in the same session/process, compare the
   route of the original `libGrallocMapperCamera` with the bridge's route, including
   fence and usage. A pointer or cache difference has diagnostic value; an
   RGB conversion does not.
3. **Preserve opaque buffers:** until the previous step finishes, send the
   original private handle to HWC/Mali instead of trying to interpret `0x11d`.
4. **Cover 32 bits and the HIDL blockers:** produce a compatible ARM32 Stable-C entry point
   or keep HIDL for those processes; only then consider deleting
   HIDL services/libraries.
5. **Validate hard formats:** real AFBC, protected, RAW, ImageReader,
   MediaCodec and fences under load. Each format/usage needs a separate
   result.
6. **Only then** make the new allocator/mapper the production route and start the
   migration of the physical Composer to a complete AIDL implementation.

## 13. Actions forbidden by the current evidence

* Do not copy the mapper, allocator, Composer, helper libraries or handles
  of the S26+ to y2s.
* Do not use a symlink, hex patch or an "amulet" `.so` to satisfy a
  handle/metadata ABI that does not exist.
* Do not write private `private_handle_t` fields into a handle that has not
  gone through the driver's validation.
* Do not announce a DRM modifier, plane format, AFBC/SBWC/DCC or number of FDs
  for `0x11d` without an observation from the driver.
* Do not delete HIDL because there is a registered AIDL; both can coexist while
  the immutable clients still ask for HIDL.
* Do not confuse the green preview with proof of a sensor or EDEN failure. The
  current data point first to the CPU view of the private buffer.

## 14. Implementation based on the S26+ AIDL contract (27/10/2026)

The bridge code was adjusted using the S26+ only as a reference for the
Stable-C/AIDL contract. The implementation still uses the original `gralloc.exynos990.so`
as the physical backend and does not import the SGR handle, the SGR offsets or
any S26+ blob.

### 14.1 `PLANE_LAYOUTS` no longer invents a layout for `0x11d`

The generic path of `getStandardMetadata(PLANE_LAYOUTS)` now queries the
real format before serializing the metadata. For the private camera format
`0x11d`, it returns `AIMAPPER_ERROR_UNSUPPORTED` and logs the reason. That is
the same decision the AIDL contract allows for a layout the mapper cannot
describe safely.

The explicit return is needed because `PlaneLayout` describes offsets
relative to an allocation that can be transported between processes. The y2s `LOCK_FLEX`
exposes Y and UV through distinct virtual mappings and the sample did not prove the
FD index nor the physical relation between those regions. Serializing a fictitious
linear plane would make `GraphicBufferMapper` read the private handle as if
it were a contiguous image, reproducing the green/black preview.

The camera's proprietary path stays intact: the original HIDL mapper
keeps calling `mali_gralloc_lock_flex_async(nullptr, ...)`, while
Composer3 only uses the already validated conversion route when it can get a
non-null CPU view. Refusing the metadata prevents an AIDL client from consuming
a fake layout; it does not change the handle HWC2 receives.

### 14.2 The modifier now uses the handle's effective format

The `PIXEL_FORMAT_MODIFIER` case now fetches `getFormat()` before calling the
modifier decoder. Before, the variable kept its initial value when the
metadata was queried, which could misclassify an
RGB/YUV allocation. The decoder stays conservative: it only publishes `DRM_FORMAT_MOD_LINEAR`
or an AFBC proven by the validated `internal_format` of the y2s handle; private
formats or an unknown high word keep returning `UNSUPPORTED`.

### 14.3 Protected buffers and fences

The mapper also separates protected allocation from CPU access. A descriptor with
`PROTECTED` can still be probed by the allocator, but `IMapper::lock()` now
returns `AIMAPPER_ERROR_UNSUPPORTED` before calling `LOCK_FLEX` or creating the
`0x11d` scratch buffer; the received acquire fence is consumed on that path. That
avoids exposing protected content and follows the same boundary observed in the S26+
Stable-C mapper.

### 14.4 Limit of responsibility

This adjustment implements the safe part of the S26+ model: import, fences,
explicit metadata and rejection of non-representable layouts. It does not claim
that `0x11d` is already a public AIDL buffer and does not replace `libGrallocMapperCamera.so`.
To retire the camera HIDL, what is still missing is a recovered description of the
multi-FD layout, validation of RAW/protected/ImageReader and a real session of
preview, capture and video with the Stable-C mapper loaded.

### 14.5 Local validation

`build.sh` was run against the y2s libraries in
`out/target/y2s/work_dir/system/system/lib64`. The ARM64 build,
`AIMapper_loadIMapper`, the SONAME of the camera shim and the modifier probes
finished without errors.

On 27/10/2026 the EROFS image was rebuilt with the real size returned
by `/dev/block/dm-1` (`987979776` bytes), signed with
`security/avb/testkey_rsa4096.pem` and written in recovery with `dd`. The SHA-256
of the local image and of `dm-1` after writing was
`af66201e5521666bcd69b8c425eabb88e6c872e58fb4ee4dd04c9bd249337306`.
The earlier raw backup remains in
`out/target/y2s/vendor-before-dd-20261027.img`.

After the boot, the device confirmed `ro.boot.hardware=exynos990`,
`ro.boot.bootloader=G985FXXSNHYB1`, the service
`android.hardware.graphics.allocator.IAllocator/default` registered and the
three expected hashes visible in `/vendor`. The camera opened without a crash in the
short session; the logs showed only the explicit refusal of `PLANE_LAYOUTS`
for `0x11d` and buffer state errors from the legacy HAL, without `SIGSEGV` or
`SIGBUS`.

## 14. Reproducing the audit

```sh
platform/exynos990/patches/graphics_aidl/decode_graphics_contracts.sh \
  > /tmp/y2s-graphics-contracts-$(date +%F).txt

platform/exynos990/patches/graphics_aidl/audit_hidl_retirement.sh \
  out/target/y2s/work_dir
```

The first command lists hashes, ELF, dependencies, symbols, VINTF, init,
SELinux and known disassembly excerpts. The second must keep failing
while there is a `BLOCKER`; that failure is the correct protection against an
incomplete removal of HIDL.

## 15. `PLANE_LAYOUTS` test on the private format `0x11d` (27/10/2026)

A variant that called the original gralloc's `LOCK_FLEX` to
publish the `PlaneLayout` of the private format `0x11d` was tested. Although some calls
returned an apparently valid geometry, the pointers exposed by the
callback were private virtual mappings of the process. They were not
the transportable dma-buf offsets required by Stable-C.

During the camera preview, that variant produced buffer errors and ended
with `SIGBUS (BUS_ADRALN)` in Samsung Camera's `IReader-MAIN_PR`. The variant
was removed from the code and the AVB image was reverted to the previous hash
`af66201e5521666bcd69b8c425eabb88e6c872e58fb4ee4dd04c9bd249337306`.

The production mapper went back to returning `AIMAPPER_ERROR_UNSUPPORTED` for the
`PLANE_LAYOUTS` of `0x11d`, preserving the camera's opaque HIDL/Mali route.
The rebuilt prebuilt went back to SHA-256
`78be789273cde11cd2ccd301e68fb5161be5a8379806d3f94a68bb9e1f80572c`.
That result confirms it is not safe to convert the `LOCK_FLEX` pointers
into a `PlaneLayout` without recovering the physical FD and offset contract of the
private handle.

## 16. Measuring the preview loop (27/10/2026)

To separate the AIDL bridge from the camera HAL, the mapper got temporary
instrumentation that measures `LOCK_FLEX`, the copy to the linear scratch buffer
and `unlock`. The AVB image was installed on `dm-1` through recovery with `dd`; the
SHA-256 of the image and of the block was
`ba3435312662a2db6fa56d82716e4f2615f915aa3e3ceea829f439a9fd406517`.
The mapper used in that session was the prebuilt
`2c38deedd5b3ad80040a57d6f64430d923948905c8080cef11b50494472a778d`.

The front camera's real request was:

- private preview stream `0x11d`/`0x22`, `1440x1080`, usage `0x900`;
- callback stream `YUV_420_888`, `1440x1080`, usage `0x20933`, with nine
  buffers;
- main capture `3648x2736`, plus YUV, RAW and thumbnail.

The first four mapper locks finished in 0--2 ms. The largest copy
observed was 51 ms; there was no `SIGBUS`, `SIGSEGV` nor an error return from the
mapper. That rules out the AIDL copy as the cause of the 300--1500 ms delays.

The delay starts before or outside the mapper: `processBatchCaptureRequests` reached
1.956 s, `Camera3-OutputStream` waited up to 950 ms for a buffer, and the kernel/HAL
logged `shot mismatch`, `FIMC_IS_SYNC 1` and
`ExynosCameraFrameManager wait and pop fail, ret(-110)`. `BeautyPhotoMaker::produceFrameWithYuv420`
itself went over 323, 946, 845, 983 and
772 ms, while the mapper kept short locks. The first
`RESULT ERROR` happened before the first `PlaneLayouts` log.

The screen captured in that session stayed black with the purple bar, although the camera
UI and the preview thumbnail stayed active. So the loop is not
solved by returning `AIMAPPER_ERROR_UNSUPPORTED`: that variant was tested and
left the global process without a safe fallback to HIDL. The correct path now
is investigating the HAL/kernel synchronization (`FIMC_IS_SYNC`, `shot mismatch`,
`-110`) and the buffer queue of stream 1. The AIDL bridge must keep the
validated scratch buffer while that investigation goes on; it is not safe to publish
fictitious `PlaneLayouts` nor to remove the camera's HIDL mapper.


## 17. Control without the AIDL mapper (27/10/2026)

The original vendor and the vendor used in the test were compared by SHA-256. The
capture blobs stayed identical, including `camera.exynos990.so`,
`camera.unihal.default.so`, `camera.device@3.5-impl.so`,
`vendor.samsung.hardware.camera.device@5.0-impl.so`,
`libGrallocMapperCamera.so` and `libexynoscamera3.so`. The only change to the
graphics path was the compatible AIDL mapper installed for the test.

The control log `runtime-hidl-noaidl-20261025.log` was also reviewed. Before
the global AIDL mapper was used, the camera already logged `RESULT ERROR`,
`shot mismatch`, `FIMC_IS_SYNC`, a slow `processBatchCaptureRequests` and
`wait and pop fail, ret(-110)`. So those errors were not introduced
by the AIDL bridge nor by the `0x11d` conversion.

The control rules out the hypothesis of blindly replacing the gralloc or
HIDL blobs. The investigation should continue through the compatibility of the original UniHAL
HAL with the kernel and with the Android 17 camera request sequence, including the
sensor module, FIMC-IS firmware, frame count and the queue of stream 1.
