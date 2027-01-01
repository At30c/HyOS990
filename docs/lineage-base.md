# LineageOS 24.0 as the vendor and kernel base (plan, 25/11/2026)

User decision (25/11/2026): replace the Samsung Android 11 vendor and the ExtremeKRNL kernel with
the official LineageOS 24.0 y2s vendor and the LineageOS kernel, keeping HyperOS as the system. If
the first boot fails, it is fixed from the logs, as with virtual A/B.

## Facts (checked on 24–25/11/2026)

The 21/11 nightly below left the LineageOS mirror, which keeps about three weekly builds per device.
From 14/12/2026 to 01/01/2027 a copy was kept as an asset of the draft release `inputs-lineage-y2s-20261121`
of At30c/HyOS990 (never published: it holds proprietary Samsung files), which the Actions build downloaded; it was
deleted at the owner's request once the 19/12 nightly was the base. Newer nightlies are not a drop-in replacement: 28/11 still has the same stack (5 files
differ: recovery, `vendor_file_contexts`, `libmedia_omx.so` and `libexynosdisplay.so` with an HWC
change LineageOS reverted for the 990 on 30/11), but from the 28-29/11 device commits on the
nightlies use gralloc4 (allocator and mapper 4.0, no `gralloc.universal990`) and Exynos Codec2
instead of OMX: `vendor/AIDL graphics`, `vendor/Legacy gralloc on LineageOS`, the LineageOS OMX
libraries and the camera mapper compat would need porting (the 12/12 nightly failed the Actions
build at `vendor/AIDL graphics`). Branch `bases-0.4.0` (22/12/2026) moves to the 19/12 nightly:
`vendor/AIDL graphics` steps aside on a gralloc4 vendor, the port and images build, and the MIVI
camera imports through libui and answers the mapper queries in its own service
(`docs/micam-adapter.md`, "The gralloc4 vendor"). On the device (0.4.0, 22/12) the display worked
but the camera did not open (the MIVI core waits for the AIDL allocator); since 23/12 (0.4.1)
`vendor/AIDL graphics` installs its gralloc 4 variant over the HIDL allocator and mapper 4.0
(`docs/aidl-graphics.md`, "The chain over gralloc 4").

**Exynos Codec2 on the 19/12 vendor (24/12/2026).** The HyperOS `system/build.prop` sets
`debug.stagefright.ccodec=1`; the donor vendor overrides it with `4`, the LineageOS vendor does not. With `1`,
`Codec2InfoBuilder` lists only the `c2.android.*` (and `c2.vda.*`) components, so every `c2.exynos.*` codec of
`samsung.hardware.media.c2-service` was left out of the codec list, although the store answered `listComponents` with
all 13 (checked with `service call android.hardware.media.c2.IComponentStore/default 7`). Video decoding ran in
software and the camera's 4K60 HEVC recording got `c2.android.hevc.encoder` (512x512 at most): `prepare failed`,
blurred video mode. `platforms/exynos990/port/vendor/Exynos Codec2 on LineageOS` sets `4` in the vendor build.prop, as
the donor does. Live (resetprop, mediaserver restarted so the list generator ran again): `c2.exynos.hevc.encoder` and
`c2.exynos.h264.encoder` picked by type and configured for 4K60; the camera recorded 4K60 HEVC at 59.5 fps (668 frames
in 11.2 s, 46 Mbit/s, AAC audio).

Official `lineage-24.0-20261121-nightly-y2s-signed.zip` (SHA-256 `78ec9eb7…5d8`,
`out/downloads/lineage/y2s/`, vendor extracted to `out/extract/lineage/y2s/lineage-24.0-20261121/`):

| Item | Value |
|---|---|
| Partitions | `system`, `system_ext`, `product`, `vendor` in group `samsung_dynamic_partitions` (9,432,989,696); no `odm`; not A/B; `boot.img`, `dtbo.img`, `vbmeta.img`, `recovery.img` |
| Vendor | Android 17 native: `ro.vendor.build.version.sdk=37`, `ro.board.api_level=202604`, SELinux `plat_sepolicy_vers` `202604`, no VNDK |
| Blobs | 189 proprietary entries out of 1,078 vendor files; unpinned blobs from `G780FXXSNFYH1` (S20 FE, same Exynos 990), vendor security patch 2025-07-01 |
| HALs | AIDL radio (with the Samsung radio bridge), Composer3 `hwc3-service.slsi`, AIDL audio, Bluetooth Audio, camera provider, fingerprint, GNSS, keymaster, sensors, vibrator, Wi-Fi, `vendor.lineage.{health,livedisplay,powershare,touch}`; OMX; no lights HAL, no vendor Codec2 |
| GPU | Mali userspace `r38p1-01bet0`, the same as the Samsung vendor of the port |
| Kernel | `android_kernel_samsung_universal9830` `lineage-24.0` `97369af7bbd6` (= official boot.img, `4.19.325-cip126-st10`), `exynos9830_defconfig` + `y2s.config`/`y2slte.config`, Android clang `r416183b` (12.0.5), boot header v2, page 2048, base 0x10000000, LZ4 ramdisk, DTB in boot, separate DTBO |
| Android 17 needs | already in that kernel: `epoll_pwait2`, capabilities 38–40 |
| Command line | the device tree notes "The bootloader ignores the cmdline from the boot.img", as found in the A/B tests |

## Phases

1. **Kernel** (`scripts/lineage_kernel.sh`): pinned checkout of the LineageOS kernel, build of
   `Image`, the DTB image (`configs/kernel/exynos990.cfg` of the device tree) and the y2s/y2slte
   DTBO; then port our own series onto it as a separate series (`patches/kernel/lineage/`): A/B
   slot selection (`0017`/`0020`/`0021`), the CACHE log collector and boot timer, failures to
   fastboot, KernelSU-Next, the kexec diagnostics of the ShitBootloader.
2. **Vendor base**: the vendor of the LineageOS ZIP (block OTA, EROFS) as the port vendor instead
   of the Samsung one; no `odm` from Samsung. **Done 26/11/2026**: `scripts/lineage_vendor.sh` (pinned
   `HYOS_LINEAGE_VENDOR_*`), `scripts/port-lineage.conf`, source `lineage` in `port.sh`/`images.sh`,
   `build.sh` (own work_dir `out/port/<device>-lineage`; the only base since 29/11/2026, Samsung removed), module filter
   `VENDOR_BASES=`. odm: the LineageOS `vendor/odm` extracted as its own partition (HyperOS ODM
   identification props). **Phases 3–5 done 26/11/2026** (triage, policy check, packaging with the
   official LineageOS boot.img as ramdisk base); see AGENTS.md. Device test pending.
3. **Module triage**: Samsung-only modules (64-bit ABI, AIDL graphics, Samsung contexts, DAX3
   Dolby control, Samsung multimedia, TEEGRIS waits, Samsung identification, ueventd copy, the
   audio/Bluetooth/lights/OMX/bootctl parts of `vendor/LineageOS`, `system_ext/VNDK v30`,
   `system/SELinux VNDK compatibility`) become conditional on the vendor base; the rest (fstab and
   HyperOS partitions, encryption, FRP, virtual A/B, eSIM) is redone on the LineageOS fstab and
   policy.
4. **HyperOS on the LineageOS vendor**: fstab (`mi_ext`, overlays, slotselect), props, SELinux of
   the Xiaomi services against the LineageOS vendor policy, Xiaomi expectations (fingerprint FOD,
   brightness through the HWC3). Touch: our own `vendor.xiaomi.hw.touchfeature` AIDL HAL over the
   Samsung `sec_ts` commands, so HyperOS uses its native interface (reverse engineering and mapping
   in `docs/touchfeature-aidl.md`); the LineageOS `vendor.lineage.touch` interfaces are unknown to
   `miui-framework`.
5. **Package and device tests**.

Not lost: the Samsung Dolby DAX3 (`libswdap.so` `DAX3_S_3.9.0.0_r2`, ARM64 file identical to the
Samsung stock, SHA-256 `7e73f076…fee1`) is in the LineageOS vendor and loaded by its 64-bit HIDL
`audio.effect@7.0` service (`audio_effects.xml`, UUID `6ab06da4-…`, no offload proxy); the
`vendor/HyperOS Dolby control` wrapper (ARM64 build already exists) only has to be mapped there.
Lost or to be redone with the LineageOS vendor: Samsung codecs, the Samsung touch commands of the D2TW/AOD bridge, the SehLights route (brightness
goes through the HWC3), parts of the fingerprint work. The Samsung vendor base stays as the current
target until the LineageOS base boots.
