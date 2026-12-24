# Recovery: OrangeFox

HyOS990 is installed and repaired with its own build of **OrangeFox Recovery** (`fox_12.1`),
kept in a separate repository: [At30c/OrangeFox_y2s](https://github.com/At30c/OrangeFox_y2s)
(device tree, CI on GitHub Actions, releases with `OrangeFox_<variant>_recovery.img`). Installing it
on a phone: [docs/install.md](install.md).

## Why OrangeFox, and not the stock or an old TWRP

HyOS990 is Android 17 with virtual A/B, LineageOS encryption and EROFS partitions. An older
recovery (the 2022 TWRP for the S20+ was the starting point) breaks it in several ways:

| Need | What goes wrong without it | What our OrangeFox does |
| --- | --- | --- |
| **Format Data for Android 17** | `/data` formatted without the F2FS project quota: vold cannot set the project id of `Android/data/<package>`, and apps such as the Theme Manager fail with `EACCES` | `external_storage.projid.enabled` and `casefold.enabled`: `/data` gets `project_quota,extra_attr` and casefold |
| **Encrypted `/data`** | FBE v2 + metadata encryption (the LineageOS vendor default, needed by virtual A/B) cannot be opened, so backups and file access from the recovery are impossible | Runs the TEEGRIS keymaster (with the ICCC TA, so the key patch level matches) and a HIDL gatekeeper built by HyOS990 (`scripts/gatekeeper_build.sh`): metadata, DE and the PIN-protected CE storage open |
| **Virtual A/B partitions** | The fstab of an old recovery knows `system`, `vendor`... but `super` holds `system_a`, `vendor_a`... | fstab with the slot `_a` logical names, EROFS or ext4 |
| **Slot suffix and the ROM ZIP** | A recovery that keeps `ro.boot.slot_suffix` set makes the AOSP updater create `system_a_a` (bootloop seen on 29/11/2026) | Sets the property only for the decryption and deletes it once start-up is done; the ROM ZIP also refuses to run when it is set (`E1002`) |
| **Kernel** | An old kernel lacks EROFS, F2FS compression, casefold or quota | Same LineageOS kernel and HyOS990 series as the ROM (`scripts/import_kernel.sh`; since 24/12/2026 the 0.4.3 kernel, one Image for both S20+ models) |
| **fastbootd** | Without a boot control HAL, fastbootd reports no `current-slot` and only the slot 0 metadata | The AOSP HIDL boot control HAL over the HyOS990 slot table (`current-slot`, `slot-successful`, `slot-unbootable`); `hyos_slot` in the recovery shell shows and changes the slots |
| **USB** | adb and MTP unreliable; a duplicated adb gadget rebind (998 times in 24 s) even stopped charging | One adb gadget binding; MTP fixed for libmtp/gvfs (dates sent as strings, no duplicated properties) |

The project packages assume this recovery: the Odin package flashes it with a CACHE image whose
`/recovery/command` starts it right after flashing, and the ROM ZIP uses its shell (`/sbin/sh`) for
`last_status`, the A/B reset of `misc` and the kernel slot of the ShitBootloader.

## What a new device needs

A maintainer of another device builds OrangeFox for it with the same changes:

1. A device tree for the phone (a TWRP/OrangeFox tree for the same family is the usual base), with
   the LineageOS kernel of the device and the HyOS990 kernel series.
2. `emulated_storage.mk` with the project quota and casefold properties.
3. A recovery fstab with the `_a` logical names of the HyOS990 super layout.
4. For encrypted `/data`: the device's keymaster/gatekeeper running in the recovery (on Exynos 990
   the TEEGRIS blobs from the LineageOS vendor, imported by `scripts/import_tee.sh`).
5. The slot suffix rule above, and working adb (sideload) and MTP.

Without decryption the ROM still installs (sideload or `adb push` to `/tmp`). Without the project
quota or the `_a` names, it does not work correctly.
