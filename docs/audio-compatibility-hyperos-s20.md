# Audio compatibility of the nezha with the S20+ — 16/11/2026

The audio vendor of the HyperOS donor is not a direct replacement for the Samsung vendor.
The local analysis of manifests, ELF files and logs confirms two incompatibilities: Qualcomm
versus Exynos platform, and different HAL interface versions.

| Layer | HyperOS nezha | S20+ / current port |
|---|---|---|
| Main audio | AIDL android.hardware.audio.core V3 | HIDL android.hardware.audio 5.0 |
| Effects | AIDL audio.effect V3 in the libraries | HIDL audio.effect 5.0 |
| Sound trigger | android.hardware.soundtrigger3 | HIDL soundtrigger 2.0 |
| Implementation | libaudiocorehal.qti, Qualcomm PAL/AGM | Samsung/Exynos HAL and Seh extensions |
| Service | vendor.audio-hal-aidl and donor services | vendor.audio-hal, android.hardware.audio.service |

Evidence in the extracted files:

- Donor: vendor/etc/vintf/manifest/manifest_audiocorehal_default.xml declares AIDL V3
  IConfig/default and IModule/default/r_submix/usb.
- S20+: vendor/etc/vintf/manifest.xml declares HIDL 5.0 IDevicesFactory and IEffectsFactory
  and ISoundTriggerHw 2.0; vendor/lib64/hw has 5.0 implementations.
- The libaudiocorehal.qti.so ELF depends on android.hardware.audio.core-V3-ndk,
  audio.effect-V3-ndk, qti-audio-types-aidl, libar-pal and libagm. These components represent
  the Qualcomm chain, not an adaptation to the Exynos devices.
- The donor framework and the current port have libaudiohal.so, adapters @6.0, @7.0, @7.1 and
  @aidl. There is no libaudiohal@5.0.so in the set examined.

## Relation to the real crash

The bootlog in `out/logs/apos-ueventd-20261116.vCOaXz/bootlog.txt` shows the Samsung HAL
successfully registering IDevicesFactory/default 5.0 and IEffectsFactory/default 5.0, at
about 48.2 seconds. The Samsung service's initial attempt at 6.0 fails and it falls back to
5.0; do not read that first message as a total failure of the service.

The HyperOS audioserver tries interfaces 7.1, 7.0, 6.0 and AIDL, without finding the ones
offered by the vendor. FactoryHal logs:

```text
Found no HAL version, main(Device) null null!
Found no HAL version, main(Effect) null null!
```

Next, tombstone_00/_02 records a null pointer in AudioFlinger::onFirstRef. The set supports,
as the immediate cause, the absence of a HAL factory usable by the framework. There are also
secondary dependencies and property denials; this is not a reproduction test with a patch.
The Samsung HAL service did register, so the problem is not reduced to a missing kernel
driver.

## Fix direction

Keep the Samsung/Exynos implementation and physical configurations. Adapt the interface
between framework and HAL: add real HIDL 5.0 support to the libaudiohal chain of the current
framework, or adapt the Samsung HAL to an interface supported by the framework while keeping
access to the Exynos drivers. Both require checking ABI, effects, audio policy and services;
an AIDL bridge would be another implementation to develop, not something already available
in the port.

It is not enough to change the number in the manifest, rename a 5.0 library to 6.0 or copy
the Qualcomm vendor. Copying an old Samsung libaudiohal into the Android 17 framework was not
validated either: C++ ABI and symbols may differ.

This delivery is an investigation: no libraries replaced, manifests changed, builds or audio
run on the device. The primary sources used are the local files and records themselves, not
a claim of generic compatibility between Android versions. Kernel drivers and userspace HALs
are distinct layers.

## Requested review: symlinks, libbinder_ndk and acceptance of the Samsung HIDL

The previous conclusion must not be read as proof that keeping the HAL is enough: the
registration of an interface only proves loading/registration, not playback, effects or full
operation under the current framework.

The audio/HIDL components examined in vendor/lib and vendor/lib64 are real ELF files, not
symbolic links. Inspection of the relevant vendor and system links found no broken audio or
binder link explaining this crash. This is not a statement that there are no broken links in
the whole port. A symlink does not turn a 5.0 interface into 6.0/AIDL nor ARM32 code into
AArch64.

`/system/lib64/libbinder_ndk.so` exists as a real file and is mapped in the audioserver
tombstone. The direct import of libaudiohal.so is `AServiceManager_isDeclared@LIBBINDER_NDK31`;
the current library exports `AServiceManager_isDeclared@@LIBBINDER_NDK31`. No linker/missing
symbol errors pointing at libbinder_ndk were found in the bootlog examined. This verifies
that concrete link, not the ABI of all possible consumers.

The Samsung service `/vendor/bin/hw/android.hardware.audio.service` is ELF32 ARM, while the
current audioserver/framework are 64-bit. It uses libbinder/libhidlbase and has no direct
DT_NEEDED dependency on libbinder_ndk. The HIDL5 impls examined use libhidlbase, libfmq,
libhardware and the android.hardware.audio@5.0 interfaces; HIDL transport between processes
does not require both to have the same width. The successful registration observed on the
device shows that this ARM32 service managed to start in this environment, without proving
all later functions.

The extracted Samsung system contains libaudiohal@4.0/5.0/6.0/7.0/7.1.so, unlike the current
HyperOS selection without 5.0. This observation is about the local stock, not all One UI
versions. The HyperOS audioserver reaches FactoryHal, does not find a usable version and
crashes in AudioFlinger::onFirstRef. So acceptance by the framework is incomplete: the HAL
registers with hwservicemanager, but the current selection does not pick it. libbinder_ndk on
its own does not implement HIDL5 compatibility.

No Samsung libaudiohal was copied and no alias/symlink was created: its C++ symbols and
dependencies must be compared with the Android 17 framework before considering that
replacement. The direction of investigating a real bridge or version adapter is kept,
without claiming that the audio drivers already work. Local ELF/dynamic/link and log checks;
no functional patch/build/flash.
