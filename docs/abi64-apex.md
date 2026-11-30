# 64-bit only apps and ARM32 services

Local analysis from 15/11/2026: HyperOS nezha OS4.0.5.0.XPACNXM and Samsung
SM-G986B G986BXXSNHYB1/G986BOXMNHYB1/G986BXXSNHYB2, extracted in `out/extract/`.

## Result of the APEX inspection

The app base is 64-bit only, but **the APEXes are not all exclusively 64-bit**. The payloads
of the 40 APEX/CAPEX files in the base were opened; 14 contain libraries in `lib/`. Among
them: runtime, ART, ART compatible, i18n, media, media.swcodec, conscrypt and VNDK v34. The
runtime has an ELF32 ARM `bin/linker` and `lib/bionic/libc.so`, `libm.so`, `libdl.so` and
`libdl_android.so`, in addition to linker64. This keeps the components needed to run ARM32
native services.

The Samsung vendor still needs ARM32: seven regular ELF32 executables were identified in
`vendor/bin`: `wvkprov`, geoTransService, audio, CAS 1.2, Widevine DRM 1.3, DRM 1.0 and
OMX 1.0. Neither the executables nor the `vendor/lib` libraries must be removed in order to
restrict apps to arm64.

The existing module `system_ext/VNDK v30` keeps the Samsung APEX required by the vendor's
`ro.vndk.version=30`. Its payload contains 287 libraries in `lib/`. The HyperOS VNDK v34 does
not automatically replace v30.

The recursive search for the `DT_NEEDED` names of the seven executables found ELF32
candidates for every dependency, combining vendor, HyperOS system, HyperOS APEX and Samsung
VNDK v30. **This does not verify resolution by namespace, symbols, versioning or
execution**: repeated names may belong to different APEXes. The presence of these libraries
does not guarantee that each HAL works on the device. The inventory and the analysis
extractions are in `out/analysis/abi64/`; the lib64 column of the ext4 inventory only counts
the immediate directory, not the recursive total.

## Implemented modules

`port/vendor/64-bit only ABI` and `port/odm/64-bit only ABI` are enabled for y2s and y2slte,
priority 15 and `SIGN=false`. They do not change APKs, APEXes or drivers.

| File | Change |
|---|---|
| `vendor/build.prop` | `ro.vendor.product.cpu.abilist=arm64-v8a`, empty `abilist32=` and `abilist64=arm64-v8a`; `ro.zygote=zygote64`; `dalvik.vm.dex2oat64.enabled=true` |
| `vendor/default.prop` | `ro.zygote=zygote64`; keeps the original values of `dalvik.vm.isa.arm.variant` and `dalvik.vm.isa.arm.features` |
| `odm/etc/build.prop` | `ro.odm.product.cpu.abilist=arm64-v8a`, empty `abilist32=` and `abilist64=arm64-v8a` |

The dex2oat64 property selects the 64-bit executable; it does not mean 64 threads. The base
`ro.system.product.cpu.abilist*` properties still announce a mixed ABI; these modules have
the requested vendor/odm scope. The ABIs actually published, and the absence of overrides,
must be checked with `getprop` on the device.

The modules are picked up automatically by the next `./build.sh patches` stage. The test in
`tests/test_port.sh` applies the real modules to synthetic bases for both targets, repeats
the application, and checks properties, preservation of native content, the ODM SELinux
context and the integrity of the source. The analysis did not modify the APEXes nor apply
these modules to the real port; there was no flash or test on the device.

## References

- [AOSP core_64_bit_only.mk](https://android.googlesource.com/platform/build/+/master/target/product/core_64_bit_only.mk): zygote64, dex2oat64 and restriction of apps to 64 bits.
- [ART configuration](https://source.android.com/docs/core/runtime/configure): selection of dex2oat64 and separate thread options.
