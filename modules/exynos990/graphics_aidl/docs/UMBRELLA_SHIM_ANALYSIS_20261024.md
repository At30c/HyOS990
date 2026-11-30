# Umbrella shim for the graphics stack

## What the idea solves

It is possible to create a single library, specific to the Exynos 990, that gathers
the compatible Stable-C mapper code, the metadata cache and the adapters
for Gralloc1/HWC2. That library can be used by our AIDL service and
by the private Composer3, reducing duplication between the bridge components.
It will keep calling the original gralloc.exynos990.so through hw_get_module and
will not replace the Mali native_handle_t layout.

This is the safe form of the "amulet": a compatibility layer created
for y2s, with symbols and contracts we control in the source code.

## What a single .so does not solve

The Android linker resolves each DT_NEEDED entry by the declared name/SONAME.
A file named libexynos990_graphics_compat.so does not automatically satisfy
libeis_utils.so, libgralloctypes.so,
mapper.stableC-impl-sgr.so and the other S26+ entries. Symlinks do not
transform the ABI either: the internal SONAME and the symbols still must exist in
the process namespace.

To force the S26+ donor to load a single library it would be necessary to:

1. edit the DT_NEEDED of each executable and library;
2. export all expected symbols under the exact C++ names;
3. reimplement the SGR, metadata, format and layout contracts;
4. reproduce the S26+ Composer ABI, including the classes ExynosDevice,
   ExynosDisplay and ExynosLayer;
5. ensure that the handle received by SGR is the same handle the
   Mali/Exynos 990 kernel understands.

The sweeps found 61 undefined symbols in the S26+ mapper, 77 in the
allocator and 172 in Composer3. Composer3 contains 63 direct references to
the private classes ExynosDevice/ExynosDisplay/ExynosLayer. There is no source code
for those implementations in the tree; a shim that only returns zero or
EX_UNSUPPORTED would make SurfaceFlinger lose composition, fences and buffers.

Besides, the S26+ mapper implements SGR with its own Camera/CPU/Video/HWC/SBWC/DCC
FormatManager and MetadataManager. The y2s uses the Mali private_handle_t,
AFBC, ION and LOCK_FLEX. Making those contracts look the same only through the
linker would cause green buffers, null YUV planes, a black screen or corruption.

## Recommended form

The bridge should be reorganized into three pieces:

* libexynos990_graphics_compat.so: shared implementation of the mapper,
  metadata and Gralloc1/HWC2 calls;
* mapper.exynos990_compat.so: small Stable-C loader that exports
  AIMapper_loadIMapper and forwards to the shared library;
* android.hardware.graphics.allocator-V2-service.exynos990: thin Binder
  service that uses the same library, but stays a separate executable
  because init needs to start a service process.

The umbrella will still have the normal Android dependencies, such as libhardware,
libcutils, liblog, libdl and libbinder_ndk in the allocator process. These
libraries are system APIs and not "donor drivers"; trying to embed them
in a private blob would break namespaces, updates and SELinux.

This design keeps the camera's global HIDL path while the Stable-C mapper
stays private to Composer3. After testing camera, ImageReader,
MediaCodec, protected buffers, fences, suspend/resume and games, the
AIDL allocator can be enabled globally with a single shared y2s
implementation. The default flag stays
EXYNOS990_AIDL_GRAPHICS=0.

## Verified dependencies of the current bridge

The ELF inventory of the built artifacts confirms that the bridge loads no
S26+ blobs nor additional proprietary libraries. The mapper
`mapper.exynos990_compat.so` depends only on `libhardware.so`,
`libcutils.so`, `liblog.so`, `libdl.so`, `libm.so` and `libc.so`. The
allocator service adds only `libbinder_ndk.so`, because it is a Binder process
started by `init`.

These libraries must keep being provided by Android. They are the
platform ABI used for `hw_get_module`, logging, dynamic loading,
memory and Binder; copying them into a private `.so` would create a second libc or
Binder in the vendor namespace and break SELinux, updates and ABI
stability.

What can be consolidated in the umbrella is the code we control: validation
of `native_handle_t`, ownership/import/release, metadata cache and conversion,
YUV layouts, fences and the Gralloc1/HWC2 adapters. The umbrella keeps
opening the original `gralloc.exynos990.so` and `hwcomposer.exynos990.so` at
runtime. This way, the original driver's dependencies stay in the
y2s vendor itself, while our shared dependencies are no longer
duplicated between mapper, allocator and Composer.

The Stable-C front end still has to exist with the symbol
`AIMapper_loadIMapper`, and the allocator still has to be a separate executable
for `init` to start the process. Both can link against the same
`libexynos990_graphics_compat.so`; a single `.so` does not replace those two
entry points nor turn the HIDL backend into AIDL by renaming.

The same umbrella already has an experimental camera adapter in
`prebuilts/exynos990/graphics_aidl/test/libGrallocMapperCamera.compat.so`. It keeps the SONAME
`libGrallocMapperCamera.so` and the three symbols that `libexynoscamera3.so`
references, forwarding lock/unlock and YCbCr to the original Gralloc1. The
artifact stays separate from `prebuilts/exynos990/graphics_aidl/vendor` until on-device validation.

## Conclusion

Yes, we can create a single .so as the umbrella of the Exynos 990 native bridge.
It is not safe to use a single .so to pretend that the S26+ SGR binaries are
compatible. The controlled refactoring was applied: the Stable-C mapper and the
AIDL allocator share the Gralloc1 callback table in
`libexynos990_graphics_compat.so`, while their entry points stay
separate. The library was built against the y2s system and remains behind
the bridge's private mode until the on-device tests.
