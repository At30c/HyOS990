# HIDL/AIDL audit of the graphics allocator and mapper

Date: 2026-10-24  
Target analyzed: y2s/m2s, bootloader `G985FXXSNHYB1`  
Donor used for study only: `out/fw/SM-S947B_EUX` (S26+)

This report separates three things that must not be confused:

1. the Binder/HAL service that publishes a HIDL or AIDL interface;
2. the type and ABI libraries that a client may still load;
3. the Mali/Gralloc1 physical backend that allocates the Exynos 990 DMA-BUFs.

The goal of the migration is to retire the HIDL graphics services and clients. That
does not authorize deleting `gralloc.exynos990.so`, `libion_exynos.so` or the
proprietary handle layout: the current AIDL allocator still uses that backend.

## 1. Runtime evidence on the y2s

After the signed `vendor` with the AIDL allocator, the services found were:

```text
android.hardware.graphics.allocator.IAllocator/default       AIDL (found)
android.hardware.graphics.composer3.IComposer/default        AIDL (found)
android.hardware.graphics.allocator@2.0::IAllocator/default  HIDL (PID 7041)
android.hidl.allocator@1.0::IAllocator/ashmem                generic HIDL (PID 7023)
android.hardware.graphics.mapper@2.1::IMapper/default        HIDL passthrough
```

`lshal` showed the HIDL passthrough mapper loaded by the following processes
during the session: `surfaceflinger` (PID 7117),
`vendor.samsung.hardware.camera.provider@4.0-service_64` (7078),
`cameraserver` (7269), `mediaswcodec` (7310), `system_server` (7585),
SystemUI, Launcher, Settings, Camera and other UI processes.

This does not mean all those processes use the same allocation operation
on every frame; it means the HIDL passthrough `IMapper@2.1` is
available/loaded in their namespace. Removal is only safe when a
later audit no longer shows any client.

`android.hidl.allocator@1.0::IAllocator/ashmem` is the generic HIDL ashmem
allocator. It is not the graphics buffer allocator and must not be removed
as part of this migration.

## 2. y2s: HIDL allocator 2.0

Files of the original image extracted from `super`:

| File | Size | SHA-256 | Role |
|---|---:|---|---|
| `vendor/bin/hw/android.hardware.graphics.allocator@2.0-service` | 11,656 | `1478e8fac0d4b91c33fa896caf877589a1145e2c5e49a53eae647819c17cb3ed` | HIDL executable |
| `vendor/lib64/hw/android.hardware.graphics.allocator@2.0-impl.so` | 20,976 | `ecad7a19c30e2c3bbd9f888f867486a00de758af1149b8f92dec83e52bda8d32` | passthrough implementation |
| `vendor/lib64/hw/gralloc.exynos990.so` | 80,024 | `1dd0cd1c9d20b224f63f780bfc647f828203e3fb2b5654172aa6d86aed9b70e7` | Gralloc1/Mali backend |

The executable size is reported by the dump as ELF; the extraction preserves the
original file. The service has `BuildID e7361472ac90bc8306423ea11f89d2d9`
and is marked as Android 30.

### ELF dependencies

`android.hardware.graphics.allocator@2.0-service`:

```text
android.hardware.graphics.allocator@2.0.so
libhidlbase.so liblog.so libutils.so libc++.so libc.so libm.so libdl.so
```

`android.hardware.graphics.allocator@2.0-impl.so`:

```text
android.hardware.graphics.allocator@2.0.so
libbase.so libcutils.so libhardware.so libhidlbase.so liblog.so libutils.so
libc++.so libc.so libm.so libdl.so
```

The impl has no direct `DT_NEEDED` on `gralloc.exynos990.so`; it uses
`libhardware`/`hw_get_module` and looks up a `gralloc` module dynamically.
Relevant strings confirm `HIDL_FETCH_IAllocator`, `AllocatorHal`,
`failed to open gralloc1 device` and `failed to get gralloc1 function`.

### Init and VINTF

`vendor/etc/init/android.hardware.graphics.allocator@2.0-service.rc` starts:

```text
service vendor.gralloc-2-0 /vendor/bin/hw/android.hardware.graphics.allocator@2.0-service
    interface android.hardware.graphics.allocator@2.0::IAllocator default
    class hal animation
    user system
    group graphics drmrpc
    capabilities SYS_NICE SYS_RESOURCE
    onrestart restart surfaceflinger
```

`vendor/etc/vintf/manifest.xml` declares:

```xml
<hal format="hidl">
    <name>android.hardware.graphics.allocator</name>
    <transport>hwbinder</transport>
    <version>2.0</version>
    <fqname>@2.0::IAllocator/default</fqname>
</hal>
```

SELinux uses `hal_graphics_allocator_default_exec` for the executable and
`hal_graphics_allocator_service` for the new AIDL instance; the HIDL service
uses the public graphics HAL rules.

## 3. y2s: HIDL mapper 2.0/2.1

| File | Size | SHA-256 | Role |
|---|---:|---|---|
| `vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so` | 34,864 | `b80b5e191750144137eb1e85b761dd7b4cc144c5f42b04a74810c254f6d4e022` | HIDL passthrough |
| `vendor/lib64/libGrallocMapperCamera.so` | 61,896 | `2d4fd0175db7be753a8802bea85e057fd4bb727f5ed255429d78ff860d6eb482` | ABI called by the camera HAL |

Dependencies of `android.hardware.graphics.mapper@2.0-impl-2.1.so`:

```text
android.hardware.graphics.mapper@2.0.so
android.hardware.graphics.mapper@2.1.so
libbase.so libcutils.so libhardware.so libhidlbase.so liblog.so libsync.so
libutils.so libc++.so libc.so libm.so libdl.so
```

Critical exports:

```text
HIDL_FETCH_IMapper
android.hardware.graphics.mapper@2.1::IMapper
GrallocImportedBufferPool
Gralloc0Hal::lock
Gralloc0Hal::lockYCbCr
```

The mapper is a passthrough implementation that opens the Gralloc1 module, keeps
a pool of imported handles and provides `lock`, `lockYCbCr`, `unlock`, metadata
and fences through the HIDL ABI. The y2s VINTF declares:

```xml
<hal format="hidl">
    <name>android.hardware.graphics.mapper</name>
    <transport arch="32+64">passthrough</transport>
    <version>2.1</version>
    <fqname>@2.1::IMapper/default</fqname>
</hal>
```

`libGrallocMapperCamera.so` depends directly on
`android.hardware.graphics.mapper@2.0.so`, `libnativewindow.so`,
`libion_exynos.so`, `libsync.so` and `libhardware.so`. The HAL
`libexynoscamera3.so` also has `DT_NEEDED` on:

```text
android.hardware.graphics.allocator@2.0.so
android.hardware.graphics.mapper@2.0.so
libGrallocMapperCamera.so
libhidlbase.so
```

In addition, `camera.exynos990.so` depends directly on
`android.hardware.graphics.allocator@2.0.so`. Therefore, deleting the HIDL service
without first adapting these clients is not a deactivation: it is a link
failure or an allocation failure at camera startup.

## 4. What is already AIDL on the y2s

The files installed in the test image are:

```text
vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990
vendor/lib64/libexynos990_graphics_compat.so
vendor/lib64/hw/mapper.exynos990_compat.so
vendor/etc/init/android.hardware.graphics.allocator-V2-service.exynos990.rc
vendor/etc/vintf/manifest/android.hardware.graphics.allocator-exynos990.xml
```

The service publishes `android.hardware.graphics.allocator.IAllocator/default`.
`getIMapperLibrarySuffix()` returns `exynos990_compat`, and the framework loads
`mapper.exynos990_compat.so` through the Stable-C contract. The bridge calls the
`gralloc.exynos990.so` callbacks; it does not replace Gralloc1.

## 5. S26+: study of the AIDL model

The S26+ dump contains:

| File | Size | SHA-256 | Note |
|---|---:|---|---|
| `vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr` | 151,384 | `f6ebbc7cf27e59335f4fce833bcc3a1300d9fda1a3f0581ea3aa7857241eeed3` | AIDL service |
| `vendor/lib64/hw/mapper.stableC-impl-sgr.so` | 200,824 | `e7e8acdcf18025b0939e6c4cb32189d6d1dd50a43d18c1fd5a0f6017d964eaea` | Stable-C mapper |
| `vendor/lib64/android.hardware.graphics.allocator-V2-ndk.so` | 69,080 | `24dbef00e6b9b3c15210acfa2a9c0505ea8dc3cb0447ccfc0c1ff680d1d09b40` | AIDL allocator types |

The S26+ service depends on:

```text
android.hardware.graphics.allocator-V2-ndk.so
mapper.stableC-impl-sgr.so
libbinder_ndk.so libgralloctypes.so libeis_utils.so libion_exynos.so
libhidlbase.so libhardware.so libbase.so libcutils.so liblog.so libutils.so
```

The S26+ mapper exports `AIMapper_loadIMapper` and has explicit
implementations for:

```text
importBuffer/freeBuffer
lock/unlock
flush_locked_buffer/reread_locked_buffer
getMetadata/setMetadata/listSupportedMetadataTypes
CameraFormatManager
CpuFormatManager
HwcFormatManager
Sbwc/Dcc/LinearLayoutManager
ExynosIonMemoryManager
```

The main difference from the y2s is not only the interface version. The S26+
has `libgralloctypes.so`, SBWC/DCC layout managers and its own SGR
handle format. These symbols cannot be copied to the Exynos 990.

### S26+ init and VINTF

Init:

```text
service vendor.graphics.allocator-default /vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr
    class hal animation
    user system
    group graphics drmrpc
    capabilities SYS_NICE
    onrestart restart surfaceflinger
```

Main manifest:

```xml
<hal format="aidl">
    <name>android.hardware.graphics.allocator</name>
    <version>2</version>
    <fqname>IAllocator/default</fqname>
</hal>
<hal format="native">
    <name>mapper</name>
    <fqname>@5.0/stableC-impl-sgr</fqname>
</hal>
```

The Stable-C service gets the context:

```text
mapper/stableC-impl-sgr u:object_r:hal_graphics_mapper_service:s0
```

There is no HIDL graphics allocator service in the S26+ `vendor/bin/hw` and no
HIDL allocator/mapper entry in the main manifest. However, the dump still
provides the HIDL type libraries `allocator@2.0/@3.0/@4.0` and
`mapper@2.0/@2.1/@3.0/@4.0`.

This is intentional: `libexynosgraphicbuffer.so` still lists those HIDL
libraries as dependencies, and `libgralloctypes.so` still lists
`android.hardware.graphics.mapper@4.0.so`/`libhidlbase.so`. The S26+ retired
the HIDL services; it did not immediately delete all of the compatibility ABI.

## 6. Comparison and implementation decision

| Item | y2s | S26+ | Decision for the y2s |
|---|---|---|---|
| Allocator service | HIDL 2.0 + AIDL bridge | native AIDL V2 | global AIDL; temporary HIDL for the camera |
| Main mapper | HIDL passthrough 2.1 | SGR Stable-C | y2s Stable-C based on the original Mali handle |
| Physical backend | `gralloc.exynos990.so`/Mali | SGR/SBWC/DCC | keep the y2s Gralloc1 |
| Handle type | Exynos 990 `private_handle_t` | SGR | do not mix layouts |
| Camera | HIDL/Camera3 HAL with Gralloc1 ABI | AIDL provider + SGR buffer | adapt before removing HIDL |
| HIDL in VINTF | allocator, mapper, composer | absent for graphics | retire after the client audit |
| HIDL libraries | needed now | still present for compatibility | remove only after zero `DT_NEEDED` |

## 7. Safe order to disable HIDL

1. Keep the global AIDL allocator/Stable-C — already tested and installed.
2. Instrument `lshal`, `linker` and logs to separate the clients that still
   load `IMapper@2.1`.
3. Adapt `libexynoscamera3.so`/`camera.exynos990.so` to the AIDL allocator
   and the Stable-C mapper, or create a transitional facade that forwards the old
   ABI to AIDL.
4. Validate preview, photo, video, ZSL, RAW, ImageReader, fences and protected
   buffers.
5. Migrate `mediaswcodec` and other buffer consumers that still appear in the
   `lshal` snapshot.
6. Remove only the HIDL allocator service from init/VINTF and check boot,
   camera and SurfaceFlinger.
7. Remove the HIDL passthrough mapper declaration only when no
   client appears in `lshal`.
8. After an ELF analysis with no HIDL graphics `DT_NEEDED`, retire the
   compatibility libraries. Until then, keeping them is necessary.

## 8. Components that must not be deleted at this step

```text
vendor/lib64/hw/gralloc.exynos990.so
vendor/lib64/libion_exynos.so
vendor/lib64/libnativewindow.so
vendor/lib64/libhardware.so
vendor/lib64/libhidlbase.so
```

`gralloc.exynos990.so` is the backend used by the current AIDL allocator. The S26+
serves only as a reference for architecture, metadata contracts, ownership,
fences, camera layouts and VINTF/SELinux organization. No S26+ blob was
copied or treated as compatible with the y2s handle.

## 9. Final removal gate (2026-10-24)

`audit_hidl_retirement.sh` was created to prevent a removal based only
on `DT_NEEDED`. The tool walks the ELF files of `work_dir`, lists the graphics
entries in VINTF and looks for the undefined symbols of
`IAllocator/IMapper::getService()`.

Reproducible result on `out/target/y2s/work_dir`:

```text
direct_getService_blockers=8 abi_only_consumers=22
RETIREMENT_BLOCKED: direct HIDL graphics clients remain.
```

The eight blockers are `system/system/lib64/libui.so`,
`system/system/lib/libui.so`, `system/system/lib/libgui.so`,
`vendor/lib64/camera.device@1.0-impl.so`,
`vendor/lib64/camera.device@3.2-impl.so`,
`vendor/lib64/camera.device@3.5-impl.so`,
`vendor/lib64/vendor.samsung.hardware.camera.device@5.0-impl.so` and
`vendor/lib64/android.hardware.graphics.composer@2.1-resources.so`.

The 22 `ABI-ONLY` consumers still list one or more of the libraries
`android.hardware.graphics.allocator@2.0.so`,
`android.hardware.graphics.mapper@2.0.so` and
`android.hardware.graphics.mapper@2.1.so` (or versions 3/4) without a detected
direct `getService()` symbol. Among them are
`unihal_android.so`, `libexynosgraphicbuffer.so`, `libSecC2ComponentStore.so`,
`libGrallocMapperCamera.so`, `surfaceflinger` and `libgralloctypes.so`. That
class still needs a link/execution analysis, but it is not a safe reason
to delete the ABI.

`customize.sh` now runs this gate when
`EXYNOS990_DISABLE_HIDL_ALLOCATOR=1` and aborts before removing the HIDL rc if
any blocker exists. The global AIDL allocator stays the framework's
path; the final replacement now has an objective criterion: adapt
the direct clients (first `libui/libgui` and the Camera3 set), rerun the
gate with zero `BLOCKER`, and only then retire services, VINTF and compatibility
libraries in separate steps.

## 10. Points that select the HIDL path (2026-10-24)

Inspection of the disassembled code confirmed that the problem is not only the
presence of the files: there are constructors and initializers that pick the
HIDL service explicitly.

In `system/system/lib64/libui.so`, the points are:

| Function | Observed call |
|---|---|
| `android::Gralloc2::Mapper::Mapper()` (`0x40f08`) | `mapper::V2_0::IMapper::getService()` |
| `android::Gralloc2::Allocator::Allocator(...)` (`0x41a70`) | `allocator::V2_0::IAllocator::getService()` |
| `android::Gralloc3::Mapper::Mapper()` (`0x42548`) | `mapper::V3_0::IMapper::getService()` |
| `android::Gralloc3::Allocator::Allocator(...)` (`0x42fd8`) | `allocator::V3_0::IAllocator::getService()` |
| `android::Gralloc4::Mapper::Mapper()` (`0x444fc`) | `mapper::V4_0::IMapper::getService()` |
| `android::Gralloc4::Allocator::Allocator(...)` (`0x47bec`) | `allocator::V4_0::IAllocator::getService()` |

The same `libui.so` also contains AIDL calls (`AServiceManager_getService` and
`IAllocator::fromBinder`). Therefore it already has both paths; HIDL is
kept as fallback/compatibility inside the version constructors.

In the camera blobs, the pattern is more direct: `HandleImporter::initializeLocked()`
in `camera.device@3.2-impl.so`, `camera.device@3.5-impl.so` and
`vendor.samsung.hardware.camera.device@5.0-impl.so` calls, in sequence,
`IMapper::getService()` V4, V3 and V2. The
`android.hardware.graphics.composer@2.1-resources.so` does the same sequence in
`ComposerHandleImporter::init()`.

`system/system/lib/libgui.so` is the 32-bit variant and keeps an
`R_ARM_JUMP_SLOT` relocation for `mapper::V4_0::IMapper::getService()`; the blob is
stripped of the caller function name, but the call can be located through the
PLT/relocation. This confirms that the HIDL selection also happens in the
32-bit process.

These points are candidates for a selective adaptation. In `libui` the AIDL
path already exists and the investigation must identify the condition that picks the
HIDL implementation. In the camera and the legacy Composer, the safe alternative is
to replace `HandleImporter` with a HIDL→Stable-C/AIDL facade that preserves
the same return values. A direct `hex_patch` that only changes the target of the `bl`
is not enough, because each version returns HIDL objects with their own vtable and
types.

## 11. How the framework picks AIDL or HIDL (2026-10-24)

`libui.so` does not start with HIDL. The real sequence of the constructor
`android::GraphicBufferMapper::GraphicBufferMapper()` (`0x32614`) is:

```text
1. new Gralloc5::Mapper
2. calls Gralloc5::Mapper::isLoaded()
3. if it fails: destroys it and tries Gralloc4::Mapper
4. then Gralloc3::Mapper
5. finally Gralloc2::Mapper
```

The mapper version field lives in the shared object. The constructor of
`android::GraphicBufferAllocator` (`0x324c8`) reads that field and picks the
corresponding allocator:

```text
version > 4  -> Gralloc5::Allocator (AIDL)
version == 4 -> Gralloc4::Allocator (HIDL)
version == 3 -> Gralloc3::Allocator (HIDL)
version == 2 -> Gralloc2::Allocator (HIDL)
```

The `Gralloc5` path queries the AIDL service
`android.hardware.graphics.allocator.IAllocator/default` using
`AServiceManager_isDeclared()`, `AServiceManager_waitForService()` and
`IAllocator::fromBinder()`. For the mapper, it calls
`AServiceManager_openDeclaredPassthroughHal()` with the string `mapper` and the
Stable-C version. Therefore, the AIDL choice depends on the instance being declared
in VINTF and on the Stable-C mapper loading correctly; it does not depend on a
simple property that can be blindly changed.

This explains why the device already uses AIDL when the vendor contains the correct
VINTF fragment: the framework tries `Gralloc5` first. The HIDL calls the
audit found are the fallback paths kept for when AIDL
is not declared, does not load or returns an incompatible version. A useful
`hex_patch`, therefore, should not swap each `getService()` in isolation;
it must keep the `isLoaded()` test and ensure that `Gralloc5` stays
loaded. Forcing the jump directly to `Gralloc4` would do the opposite and
re-enable HIDL.

## 12. Practical failure and selector fix (2026-10-24)

In the first real test, the AIDL allocator was registered and SurfaceFlinger
loaded the file `mapper.exynos990_compat.so`, but `Gralloc5`
failed before calling `AIMapper_loadIMapper`. The decisive log was:

```text
Failed to get isDeclared for mapper/exynos990_compat:
SELinux denied for service
avc: denied { find } ... name=mapper/exynos990_compat
tcontext=u:object_r:default_android_service:s0
Gralloc5: Failed to load mapper.exynos990_compat.so
```

The error was not the SONAME, `DT_NEEDED` or a handle incompatibility. The
Stable-C name had no entry in `vendor_service_contexts`, so the wildcard
rule labeled it as `default_android_service`. The fix applied in
`customize.sh` adds the specific entry:

```text
mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0
```

After installing the same entry in the test environment and restarting
`servicemanager`, the log started recording `Found mapper/exynos990_compat in
device VINTF manifest`; SurfaceFlinger kept
`mapper.exynos990_compat.so` and `libexynos990_graphics_compat.so` mapped, with
no new `Gralloc5` errors or AVCs for that name. The remaining
`Gralloc4/Gralloc3` probe warnings are the HIDL compatibility attempts, not
the selected primary path.
