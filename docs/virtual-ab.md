# Virtual A/B on HyOS990

## Overview: why virtual A/B

HyperOS updates through `update_engine`, and HyOS990 keeps that path instead of flashing ZIPs in a
recovery. With virtual A/B:

- **Updates install in the background** while the phone is in use; one reboot switches to the
  new slot. No recovery, no PC, no lost time.
- **Rollback is automatic:** the new slot has a limited number of tries. If it never confirms the
  boot, the old slot boots again with its untouched system.
- **Incremental updates:** a delta payload from the installed build is downloaded instead of the
  whole ROM (`scripts/ota_payload.sh --base`).
- **One storage cost:** "virtual" means slot `_b` lives in the free space of `super` and in
  compressed COW images, merged after the first good boot. The partitions are not stored twice.
- The **HyperOS Updater** works as on a Xiaomi phone (`docs/ota-updater.md`). The
  ShitBootloader loader gives each slot its own kernel too (`port/system/Kernel slots for the
  ShitBootloader`).

## What a device needs

| Piece | On the S20+ (Exynos 990) |
| --- | --- |
| Dynamic partitions in `super`, room for the new slot or a `/data` on device-mapper for the COW images | `super` of 9 GB, group `group_basic_a`/`_b`; FBE + metadata encryption puts `/data` on dm |
| A slot selector before init | The bootloader knows nothing about slots: the kernel reads `bootloader_control` in `misc` (patch `0001`, `/hyos990.ab` marker in the ramdisk), or the ShitBootloader loader passes `androidboot.slot_suffix` |
| Boot control HAL | AOSP `android.hardware.boot-service.default` built from the LineageOS sources (`scripts/bootctl_build.sh`) |
| First stage with snapuserd | The HyperOS Android 17 first-stage init and snapuserd in the boot ramdisk (`scripts/hyperos_ramdisk.sh`) |
| Kernel features | `DM_USER`, `DM_DEFAULT_KEY`, inline encryption (the LineageOS kernel has them) |
| fstab and props | `slotselect` on the logical partitions, the HyperOS `ro.virtual_ab.*` props (`vendor/Virtual A-B`) |
| A recovery that understands the layout | OrangeFox_y2s (`docs/orangefox.md`) |
| Signed payloads | `payload_packer` (patched) and `scripts/ota_payload.sh`, private release keys |

The rest of this document is the history: feasibility check, implementation, first boot and
validation.

# History: virtual A/B on the S20+ (analysis, 23/11/2026)

Goal: OTA installed while the system is in use, by the HyperOS `update_engine`, without TWRP,
with incremental packages (`payload.bin`). Nothing was implemented; this document records the
feasibility check, done by reading only.

Sources consulted (read only, in `out/analysis/vab/`, partial AOSP clones, Apache-2.0):
`platform/system/update_engine` (commit `dc84c25`, 12/03/2025),
`platform/hardware/interfaces` (`boot/aidl/default` and `boot/1.1/default/boot_control`) and
`platform/bootable/recovery` (`bootloader_message`). Binary checked: `update_engine` from
nezha OS4.0.5.0.XPACNXM (Android 17), whose messages match those of the code read.

## What already exists

| Piece | Status |
|---|---|
| `update_engine`, `snapuserd`, `update_verifier` | In the HyperOS `system` (with `snapuserd.rc`) |
| Donor props | `ro.virtual_ab.enabled`, `compression`, `compression.xor`, `userspace.snapshots` and `batch_writes` enabled; `io_uring` disabled (4.19 does not have it) |
| ExtremeKRNL kernel | `CONFIG_BLK_DEV_DM`, `CONFIG_DM_SNAPSHOT` and `CONFIG_DM_USER` enabled; `CONFIG_KEXEC` disabled |
| `/metadata` partition | Exists in the Samsung fstab (`first_stage_mount,formattable`); stores the snapshot state |
| `/data` | `checkpoint=fs` in the Samsung fstab (F2FS checkpoint used during the merge) |

## `update_engine` without `boot_a`/`boot_b`

- `GetPartitionDevice` is only called for the partitions present in the package: a static
  partition missing from the package is not looked up. A **full, or non-partial incremental**
  package with only the dynamic partitions (`system`, `system_ext`, `product`, `vendor`,
  `odm`, `mi_ext`, `system_dlkm`, `vendor_dlkm`) does not require `boot_a`/`boot_b`.
- `boot` only gets special handling in the date check (`IsPartitionUpdateValid`), and only
  when it is in the package.
- **Partial update** (`partial_update`): `update_engine` copies from one slot to the other
  every static partition listed in `ro.vendor.build.ab_ota_partitions` (or
  `ro.product.ab_ota_partitions`) that is not in the package, and fails if it does not exist
  in both slots. The donor's `mi_ext` lists Qualcomm partitions (`abl`, `xbl`, `boot`,
  `vbmeta`...), so this prop has to be rewritten (dynamic partitions only) or packages can
  never be partial. Dynamic partitions in the list are ignored by this copy.
- `BootControlAndroid::Init` waits for the `IBootControl` service; without the HAL,
  `update_engine` does not start.

## Boot control HAL

The default AOSP HAL (`android.hardware.boot-service.default` on top of `libboot_control`)
writes `bootloader_control` to `misc`, at offset `offsetof(bootloader_message_ab,
slot_suffix)` = 2048 (vendor area), with CRC32. It is the same place ShitBootloader reserves
for this structure. The current slot comes from `ro.boot.slot_suffix`, that is, from
`androidboot.slot_suffix` on the kernel command line: the SBL passes it, through `kexec`.

## System area of `misc` (32 KB)

The dump of the device's `misc` (23/11/2026) matches the AOSP `misc_system_space_layout`
layout:

| Offset | Structure | On the device |
|---|---|---|
| 32,768 | `misc_virtual_ab_message` (magic `0x56740AB0`, merge state) | zeroed |
| 32,832 | `misc_memtag_message` | zeroed |
| 32,896 | `misc_kcmdline_message` (magic `0x6ab5110c`) | version 1, written by HyperOS |
| 32,960 | `misc_control_message` (magic `0x736d6f72`, "roms") | version 1, written by HyperOS |

Samsung does not use this area, and the SBL table (768 KB) does not overlap any of them.

## What remains to be built

1. `CONFIG_KEXEC` in the kernel (done: `0015` of the ExtremeKRNL series, a copy of
   ShitBootloader's `0001`) and slot selection in the SBL, passing `androidboot.slot_suffix`.
2. `super` with slot metadata (`system_a`... and empty `_b`) and the virtual A/B flag
   (`lpmake`); `slotselect` in the fstab; props `ro.boot.dynamic_partitions`,
   `ro.build.ab_update` and `ro.virtual_ab.*` in the vendor.
3. AOSP boot HAL built with the NDK, with an SELinux context.
4. `snapuserd` in the first stage (ramdisk of `boot.img`).
5. `ro.vendor.build.ab_ota_partitions` with dynamic partitions only: done by the module
   `mi_ext/OTA A-B partitions` (23/11/2026).
6. Generation of `payload.bin` (`delta_generator`, C++, no Python) and the Updater using the
   native A/B path.

## Pending items and risks

- Source code from March 2025; the Android 17 binary may have changes not seen here. The key
  messages checked exist in the binary.
- `CONFIG_DM_USER` is enabled, but the Android 17 `snapuserd` with the 4.19 `dm-user` has not
  been tested.
- The kernel (`boot`) stays out of the OTA at first.
- Invasive change (super, fstab, first stage, kernel): a mistake prevents boot; recovery is
  still through TWRP.

## Implementation (24/11/2026)

The user chose the kernel as the slot selector, since the ShitBootloader kexec still ends in a
watchdog reset. Props: **the A/B keys of the HyperOS vendor, as they are** (user decision: the
system is HyperOS), i.e. compressed virtual A/B with userspace snapshots, xor, threads and batch
writes (`io_uring` off). Consequence: after an OTA, the first stage must start `snapuserd`, and
the first-stage init of the ExtremeKRNL ramdisk has no reference to it (checked: zero
occurrences of "snapuserd"). With the user's authorization, A/B packages add to the boot ramdisk the pieces of
the HyperOS generic ramdisk (`init_boot.img` of the downloaded fastboot package, extracted once
by `scripts/hyperos_ramdisk.sh` into `<extraction>/stock/`): the Android 17 first-stage `init`
(which knows `snapuserd`) replaces the ExtremeKRNL one, plus `system/bin/snapuserd_ramdisk`,
`toolbox_ramdisk` with its links and `system/etc/init/snapuserd.rc`. The ramdisk `build.prop`
(Xiaomi bootimage identity) is left out. This is the GKI arrangement: generic ramdisk plus the
device fstab. The HyperOS second-stage init already runs on this kernel; the first stage from the
same release has not been booted yet.

| Piece | Where |
|---|---|
| Slot selection | ExtremeKRNL patch `0017-ab-slot-from-misc.patch` (`init/hyos_ab.c`): with `hyos.ab=1` and no `androidboot.slot_suffix`, before init runs it reads `bootloader_control` (misc, offset 2048), picks the bootable slot with the highest priority, spends a try of an unconfirmed slot, writes back and appends `androidboot.slot_suffix`. Invalid structure: slot `_a` initialized (priority 15, successful). No bootable slot: reboot to recovery. Same rules as the ShitBootloader `slots.c`, without its boot image check (the boot partition is single). |
| Boot control HAL | `scripts/bootctl_build.sh` + `configs/bootctl/CMakeLists.txt`: AOSP `android.hardware.boot-service.default` (AIDL V1, hash `24003469…`) with `libboot_control`, `libbootloader_message` and `libfstab` compiled in, NDK API 33, VNDK v30 `libbase`/`libc++`, LLNDK `libbinder_ndk`. Sources in the `bootctl` group of the catalog: LineageOS 24.0 `hardware/interfaces` and `bootable/recovery`, LineageOS 22.2 `system/core` (libfstab left `system/core` afterwards) and `system/gsid`, AOSP `android-15.0.0_r36` `libbase` (`hex.cpp`, `strings.cpp` and `posix_strerror_r.cpp`, missing from the VNDK v30 `libbase.so`). Our `patches/bootctl/0001-libfstab-trim-std-string.patch`. Static audit: 155 undefined symbols, all resolved. |
| SELinux | Nothing new: the Samsung vendor policy already has `hal_bootctl_default` (misc read/write, init transition) and the platform policy lets `hal_bootctl_server` add `IBootControl/default`. |
| Port | The HAL, RC, VINTF and contexts are installed by the `bootctl/` part of `vendor/LineageOS` (every LineageOS component lives in that single module, a user rule). `vendor/Virtual A-B` (priority 85, after `vendor/LineageOS`, both targets) refuses to run without the HAL and sets `slotselect` on every logical fstab entry and **no AVB flags** (with a slot suffix the first stage would look for `vbmeta_a`; the Samsung vbmeta already goes with verification disabled, flags=3); the `ro.build.ab_update` and `ro.virtual_ab.*` props copied from the HyperOS vendor `build.prop` (idempotent). `product/Virtual A-B` removes `ro.product.ab_ota_partitions=product,pvmfw`. |
| Xiaomi first-stage init | It always injects two `mi_product` entries with `avb`; with a slot suffix that makes the first stage wait for the physical vbmeta partitions of the device tree with `_a`. `hyperos_ramdisk.sh` patches one instruction of that init (flags 0x4d401 -> 0x49401, avb dropped). |
| S-Boot | It ignores the boot.img command line (only its own arguments and the DTB `bootargs` reach the kernel). The slot selection is therefore enabled by `/hyos990.ab` in the ramdisk (patch `0020`); `hyos.ab=1` stays but has no effect through S-Boot. |
| Packager | `package.sh` detects `slotselect` in the port fstab: refuses a kernel without `0017`, adds `hyos.ab=1` to the boot command line (`bootimg.sh boot-repack --ab`), names the super partitions `<name>_a` in `group_basic_a` with an empty `group_basic_b` (Odin super: 3 metadata slots and `--virtual-ab`), and the recovery ZIP zeroes `bootloader_control` and the virtual A/B message of misc and removes `/metadata/ota` before flashing (a stale `_b` would point at partitions that no longer exist). |

Still missing (payload generation started on 29/11, see below): OTA packages and the Updater on the
native A/B path; device validation of every piece (slot selection, HAL start, `bootctl`
state, a full and then an incremental update, merge).

## First successful boot (24/11/2026)

Four device iterations were needed (logs in `out/logs/vab-*-20261124/`): the generic ramdisk
mount points, S-Boot ignoring the boot.img command line (marker `/hyos990.ab`, patch `0020`), the
Samsung `/proc/cmdline` copy (patch `0021`), the Xiaomi `mi_product` entries with `avb` (one
instruction patched in the first-stage init) and SELinux for `hal_bootctl_default` (block
`HYOS990-BOOTCTL` in the vendor CIL). Result: slot `_a`, every logical partition `*_a` mounted,
`IBootControl/default` running, slot marked successful in misc, virtual A/B message and
`/metadata/ota/state` created. No update was applied yet.

## Payload generation (29/11/2026)

`delta_generator` cannot be built without a full AOSP tree, and the public Android CI no longer
serves `otatools.zip`. The probed `aosp-main` builds 13281750/10314584 return 404. The payload
generator is therefore **rhythmcache/payload_packer** (Rust, Apache-2.0, author rhythmcache):
- pinned commit `1bbc92fc` in the `ota-payload` group of `scripts/dependencies.sh`;
- crates pinned by `patches/ota/payload_packer/Cargo.lock`;
- built by `scripts/payload_packer.sh` with `CARGO_HOME` and the build tree in `out/tools/ota/`.

Patch 0004 (18/12/2026, shift-aware deltas): the tool compared each 2 MiB target chunk only with the
source chunk at the same offset; every 4 KiB source block is now indexed (fixed-seed ahash, checked byte
for byte), a chunk found entirely becomes one SOURCE_COPY with the real source extents and a chunk found
in part is diffed against the source window at the offset its found blocks agree on. Still without merge
operations (VABC copies are written as COW data).

Patch 0005 (18/12/2026): a chunk found only in part is split into runs, copies for the runs found in
the source and, for each missing run, a diff against the shifted source window or a REPLACE, whichever
is smaller. The diffs are BSDF2 with brotli streams in `BROTLI_BSDIFF` operations (as the AOSP
generator emits for minor version 4): the original `bsdiff_android::diff` call wrote a raw patch
without the `BSDIFF40` header, so the tool never produced a valid `SOURCE_BSDIFF` (it was only never
chosen). 0.3.0 to 0.3.1: about 6 GB before 0004, 227 MB with 0004, 13 MB with 0005. 0.3.1 to 0.3.2, the first published with 0005: 23.6 MB, installed on the device through the Updater.

The HyOS990 patch `patches/ota/payload_packer/0001-hyos990-groups-vabc-signing.patch` changes
the tool in nine ways:
- **Group:** `--group-name`/`--group-size`. The tool used a fixed group `default`; the device
  uses `group_basic` (9,432,989,696 bytes) with the `_a`/`_b` slots.
- **VABC:** `--no-vabc` and `--vabc-compression` (lz4 by default); the tool always enabled VABC
  with COW v2. `scripts/ota_payload.sh` uses VABC by default since 29/11 (see the first device
  attempt below); `--no-vabc` gives legacy virtual A/B (dm-snapshot), which Android 17 refused.
- **COW size:** every partition gets `estimate_cow_size` = size + size/32 + 32 MiB (worst case:
  every block replaced, lz4 not counted). update_engine refuses a VABC manifest without it
  ("Update manifest does not include a COW size").
- **Partial update:** `--partial-update`. Without it a full payload is no longer marked as
  partial.
- **Signing:** `--signing-key`, which signs with `openssl pkeyutl -sign -pkeyopt digest:sha256`,
  the same call as AOSP `brillo_update_payload`. The metadata signature is the SHA-256 of
  header plus manifest. The payload signature covers header, manifest and data, without the two
  signatures; its blob goes after the data (`signatures_offset/size`).
- **Timestamp and SPL:** `--max-timestamp` and `--security-patch-level` fill `max_timestamp` and
  `security_patch_level`; `scripts/ota_payload.sh` takes them from the port build.prop files.
- **XZ check:** CRC32 instead of liblzma's default CRC64; update_engine decodes with
  xz-embedded, which refused CRC64 with `XZ_OPTIONS_ERROR` (29/11).
- **Sparse:** all-zero chunks of a full payload become `ZERO` operations without data, as in
  the delta path, at the user's request ("tente usar sparse pra economizar espaço").
- **Properties:** the tool's own `payload_properties.txt` gives METADATA_SIZE/HASH of the
  manifest only, without the 24-byte header, which update_engine would refuse. The properties
  are written by `scripts/ota_payload.sh`, as `brillo_update_payload` does.

`scripts/ota_payload.sh y2slte --vendor-base lineage` writes three files to
`out/ota/<device>[-lineage]/`: `payload.bin`, `payload_properties.txt` and `origin.txt` (image
hashes). The payload holds the eight dynamic partitions:
system, system_ext, product, vendor, odm, mi_ext, system_dlkm and vendor_dlkm. The boot/dtbo
kernel is not A/B on this device.

The new module `port/system/OTA payload certificate` (900) adds the OTA certificate to
`otacerts.zip` as `hyos990_ota.x509.pem`, keeping the Xiaomi key: since 29/11 the private
`HYOS_KEYS_DIR/releasekey.x509.pem` (`scripts/release_keys.sh`), before that the public AOSP test
key `security/aosp_testkey.x509.pem`. update_engine verifies payloads against that
zip. It was tested on a copy of the port `otacerts.zip` and refuses a second application.

First device attempt (29/11), legacy payload of 5,832,419,256 bytes in `/data/ota_package`:
update_engine accepted the signature (our certificate) and the metadata hash, picked slot `_b`,
then logged "Compression disabled: not enabled metadata", "Using legacy Virtual A/B
(dm-snapshot)" and "Cannot create update snapshots" (kInstallDeviceOpenError); nothing was
written to `_b`. The fix is the VABC default and the COW estimate above; the tool was rebuilt
the same day by the user (`bash scripts/payload_packer.sh`).

Second device attempt (29/11): update_engine accepted the VABC payload and created the eight `_b`
snapshots, but gsid refused the COW images in `/data/gsi/ota` ("/data must be mounted on top of
device-mapper"): `/data` was f2fs straight on the partition, since `vendor/Disable encryption`
removed the encryption flags. Solved by metadata encryption below.

## `/data` on device-mapper: metadata encryption (29/11/2026)

COW images that do not fit the free space of `super` live in `/data/gsi/ota` and are mapped by
libfiemap, which requires `/data` on a dm device. Options weighed: a dm-linear wrapper before
`mount_all`, metadata encryption, or payloads small enough for `super`. The user chose metadata
encryption:

- the LineageOS kernel already has `DM_DEFAULT_KEY`, `BLK_INLINE_ENCRYPTION`,
  `FS_ENCRYPTION_INLINE_CRYPT` and `DM_USER`; the Samsung keymaster 4.0 (+ StrongBox), the TEEGRIS
  gatekeeper and vold run on the LineageOS vendor;
- `vendor/Disable encryption` is samsung-only (`VENDOR_BASES=samsung`), so the LineageOS base keeps
  its official flags (`fileencryption=aes-256-xts:aes-256-cts:v2+inlinecrypt_optimized`,
  `metadata_encryption=aes-256-xts`, `keydirectory=/metadata/vold/metadata_encryption`), in the
  vendor fstab and in the boot ramdisk `fstab.exynos990`;
- it needs a data format; the recovery (OrangeFox_y2s, own repository) decrypts metadata and FBE
  storage, PIN included, with the TEEGRIS keymaster and a HIDL gatekeeper built here
  (`scripts/gatekeeper_build.sh`).

Checked on the 0.2.0 install: `ro.crypto.state=encrypted`, `ro.crypto.type=file`, `/data` on a
dm device with `inlinecrypt`.

## Device validation (29/11/2026)

- **update_engine_client:** a full VABC payload (CRC32 xz, `max_timestamp`, SPL) applied to `_b`,
  booted through snapuserd/dm-user and merged.
- **HyperOS Updater:** the same path end to end from a local test release (download through the
  local proxy, MD5, `applyPayload` at the ZIP offset, reboot to the other slot, merge). Updater
  side in `docs/ota-updater.md` ("A/B path").

## OTA ZIP (`scripts/ota_payload.sh`)

`HyOS990_<device>_<version>_ota.zip` in `out/ota/<device>[-lineage]/`, the format the Updater
downloads (`IncrementRom` with `Payload` and `ABOption {"download": 4}`):

- small entries first (`payload_properties.txt`, `hyos_build_info.txt`, `origin.txt`), then
  `payload.bin` stored without compression (`zip -m`, last): the Updater reads the properties with
  a `ZipInputStream` and got stuck at 0% when they came after the 5 GB payload;
- the payload offset is computed from the local header (offset + 30 + name length + extra length)
  and checked (the `CrAU` magic and `FILE_HASH` at that offset);
- `ota_info.txt` (zip, version, timestamp, offset, size) feeds `scripts/ota_publish.sh`, which adds
  the `payload` object (`file_hash`, `file_size`, `metadata_hash`, `metadata_size`, `offset`) to
  the manifest; for `update_engine_client` use `--offset`/`--size` from it;
- signed with `HYOS_KEYS_DIR/releasekey.pk8` (warning when it falls back to the test key).

## Full install from the recovery and the slot suffix

`scripts/package.sh` (A/B layout) recreates `super` with `group_basic_a`/`group_basic_b` and the
`_a` partitions, zeroes the `bootloader_control` (misc 2048) and the virtual A/B message (misc
32768) so the kernel starts on `_a` again, and removes `/metadata/ota`.

**Double suffix (29/11/2026).** The first 0.2.0 install bootlooped: init panicked on "Failed to
mount /system" and `lpdump` showed `system_a_a`, `group_basic_a_a`/`group_basic_b_a`. OrangeFox_y2s
sets `ro.boot.slot_suffix` (from misc 2048) for the `slotselect` entries of the metadata
decryption, and the AOSP updater appends that property to the names of
`dynamic_partitions_op_list` and `map_partition()`, which already carry `_a`. Fixes:

- `package.sh`: an A/B package aborts with `E1002` before touching `super` when the recovery sets
  `ro.boot.slot_suffix`;
- OrangeFox_y2s: `hyos_slot_suffix.sh clear` on `property:orangefox.postinit.status=1` deletes the
  property once start-up (and the decryption) is done; flashed and checked on 29/11 (suffix empty,
  metadata and user 0 decryption still done before it).

Manual recovery for an affected install: `resetprop --delete ro.boot.slot_suffix` in the recovery,
then reinstall.

## Data wipe and virtual A/B

Wiping `/data` between an applied update and its merge destroys the COW images in `/data/gsi/ota`
and the new slot no longer boots; the AOSP recovery calls `SnapshotManager::HandleImminentDataWipe()`
first, TWRP 12.1 probably does not. update_engine's `POWERWASH=1` only writes `--wipe_data` to misc,
which the Samsung S-Boot ignores. That is why the Updater never gets `Erase` (details and the
future "install and erase" plan in `docs/ota-updater.md`). Format Data is safe only with no update
pending (`Update state: none`) or after the merge.

## Pending

- Kernel panic in a snapuserd read worker during the first merge after the 0.2.0 → 0.2.1 OTA (see above).
- Incremental (delta) payloads: not supported by the generator path yet.
- The kernel (boot/dtbo) is not A/B: a full OTA does not update it.

## First public OTA, 0.2.0 → 0.2.1 (29/11/2026)

Release `0.2.1` published as latest on `At30c/HyOS990-OTA` (3 parts, manifest with `payload`),
installed on the y2slte from a clean 0.2.0 through the HyperOS Updater:

- query of the public manifest, download of 5,848,879,828 bytes through PartProxy (16 MiB ranges
  from GitHub), MD5, `tellAbSystemUpdate` (`isErase:false`);
- update_engine: signature verified with the private OTA certificate (the Xiaomi certificate in the
  same `otacerts.zip` fails first, harmless), VABC snapshots on `_b`, 3482 operations in ~14 min,
  partition hashes verified (system `8819575909f5…` = the built image), `switch_slot_on_reboot`,
  "Update successfully applied"; the Updater's `onInstallSuccess` (a `/proc/serial_num`
  FileNotFoundException in its telemetry is harmless) and reboot (`reboot,update,system-update`);
- boot on `_b`: `ro.hyos.version=0.2.1`, encryption and the eSIM setting kept.

**Kernel panic during the merge.** About 86 s into the first boot on `_b`, with the merge running
and the system still starting (dex2oat, apps), right after the user tapped the Updater success
message (shown after the boot) and it opened another app, the kernel panicked in `ReadWorker_syst` (pid 4711,
a snapuserd read worker of `system_b`); `reset_reason` KPON. The pstore record
(`dmesg-ramoops-0`, "Panic#2 Part1") starts at the task dump of the panic notifiers, so the panic
line itself was lost. After the reboot the merge resumed and finished ("Merge finished with state
MergeCompleted", `Update state: none`) and the device stayed up. The earlier update_engine_client
test merged without a panic. Logs: `out/logs/ota-0.2.1-merge-panic-20261129/`.

Reproduction attempt (same day, user request): the same 0.2.1 OTA ZIP applied to `_a` with
`update_engine_client` (headers must be newline-separated; space-separated gave
`kDownloadInvalidMetadataSize`), reboot, live `dmesg -w`/logcat on the computer and 50 app launches
(25 apps, two passes, 3 s apart) during the merge (load average above 22, dex2oat running): the merge
finished in about 2 minutes ("MergeCompleted") with no panic and no kernel warning besides the usual
SELinux `hashtab.c` one at 5 s. Not reproduced, so intermittent; the real OTA boot also recompiled
the apps for the new system, a heavier load than this same-build test. Open: capture the
panic header (larger pstore record or a live `dmesg -w` during the next merge) and check
snapuserd/dm-user on kernel 4.19 under load.

## Incremental (delta) payload prototype (29/11/2026)

- Base images: the eight dynamic partitions of the published 0.2.1, copied from the device (slot
  `_a`, `dd` of `/dev/block/mapper/*_a` as root) to `out/ota/base/0.2.1/` and checked against the
  0.2.1 `origin.txt`: seven identical; **`system_dlkm` (ext4) differed by 2 metadata bytes**, so the
  device modifies it and it cannot be a delta source (update_engine verifies the source hash of
  every partition with `old_partition_info`). It is sent full (8 MB).
- Generator: `patches/ota/payload_packer/0002-hyos990-mixed-delta-and-minor-version.patch`: targets
  without a source image become full partition updates; delta manifests use `minor_version` 4
  (0 means a full payload). The tool's delta is same-offset only (SOURCE_COPY for equal 2 MiB
  chunks, SOURCE_BSDIFF with BSDIFF40/bz2 otherwise), no merge sequence.
- 0.2.1 → current build (same content except the system stamp and the rebuilt product overlays):
  **119 MB** against 5.85 GB full, 3482 operations, generated in 2 min 45 s.
- Device test with update_engine_client (headers newline-separated): applied in under a minute,
  signature and FilesystemVerifierAction OK ("Update successfully applied"), reboot to `_b` with the
  new `ro.hyos.timestamp`, merge completed in seconds, no kernel warning besides the usual SELinux
  one. Updater integration (manifest incrementals, `UpdateQuery` choice) not done yet.

## Galaxy M21s / F41 (Exynos 9611, 21/12/2026)

Already in place on the phone (read-only check, devices/f41/AGENTS.md): slot `_a` partitions in `super` with the groups
`group_basic_a`/`_b`, `slotselect` mounts, the kernel slot choice from `misc` (patch `0001` of the 9611 series), the AIDL
boot control HAL, `update_engine`, and `/data` on device-mapper (LineageOS metadata encryption, `dm-default-key`), so COW
images can live in `/data/gsi/ota`.

Missing for an update that boots, both added on 21/12/2026:
- **`dm-user`:** the 4.14 kernel had `DM_SNAPSHOT` only. snapuserd serves the compressed snapshots through `dm-user`, so
  the new slot could not be mounted after a VABC update. Patch `0041` of the 9611 series backports it (see
  `patches/kernel/lineage-universal9611/README.md`); kernel built on Actions (run 50937840108).
- **`io_uring`:** the mist vendor declares `ro.virtual_ab.io_uring.enabled=true`; neither HyOS990 kernel has io_uring.
  `vendor/Virtual A-B` now writes it as false on every device (the nezha vendor already said false).

A legacy payload (`--no-vabc`, `dm-snapshot` in the kernel, no snapuserd) was considered so the kernel would not change,
and a run was started; it was stopped once the `dm-user` kernel was built, to keep the path validated on the S20+.

First M21s payload: `HyOS990_f41_0.3.3_ota.zip`, full, VABC, xz, release key, 3,877,865,091 bytes (payload at offset 720),
34 minutes on the PC. It does not carry `boot` (single boot partition holding the ShitBootloader menu and the kernel), so
the `dm-user` kernel is flashed first. Not applied yet.
