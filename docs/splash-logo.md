# HyperOS boot splash on the Samsung bootloader (25/12/2026)

Owner's request: the Xiaomi splash (the screen before the boot animation) in place of the Samsung one,
compatible with the bootloader's `up_param`, with care.

## Where each brand keeps it

- **Xiaomi (Qualcomm):** the splash is a BMP in the `logo` partition, written at the factory; updates
  never carry it (the nezha 4.0.7.0 Fastboot package has no `logo.img`: 129 entries, no logo or BMP).
  On the phone it is the white MI logo at the center and "Powered by Android" with the green robot head
  at the bottom, on black (owner's photo).
- **Samsung (Exynos):** `up_param` (8 MiB, `/dev/block/by-name/up_param`, `sda4` on the S20+, label
  `up_param_block_device`) holds a plain GNU tar of JPEG files (owner and group `dpi` 1750, mode 0444, in
  no particular order) that S-Boot draws, each at its own size and place; firmware updates rewrite it
  from the BL tar.

## The two up_param images read

| | SM-G985F (owner's phone) | SM-G986B (stock firmware G986BXXSNHYB1) |
|---|---|---|
| Source | read from the partition (`dd`, read-only) | `scripts/blobs.sh firmware y2s` (BL tar, run 51849597109) |
| State | modified by another ROM | stock (images of 26/02/2025) |
| Members | 25 | 27 |
| Only here | `battery_temperature_block_error.jpg` | `booting_warning.jpg`, `broken_cable.jpg`, `svb_orange.jpg` |
| `logo.jpg` | 1440x3120, JFIF + Exif + Photoshop APP13, standard Huffman tables, restart interval every MCU row (DRI 180) | 1440x3200 (full screen), Adobe APP14, optimized Huffman tables, no restart markers |
| End | an older, longer archive left data after the end-of-archive blocks (a 26/02/2025 `SUD_7.jpg`) | — |

`letter.jpg`, `low_battery_alert.jpg`, `lpm.jpg` and `warning.jpg` also differ, so no ready-made up_param
fits every phone. The stock `logo.jpg` is full screen and already carries "Powered by android" (2019
wordmark). `android_logo.jpg` (520x520) is the full white robot of another screen, not the splash.

Boot sequence (owner): `logo.jpg`, then `svb_orange.jpg` (1248x2400, the unlocked bootloader screen),
then `logo.jpg` again with `booting_warning.jpg` (1248x584, "This phone is not running Samsung's official
software...") drawn over it at a fixed place. The other ROM removed both warning files and the phone
boots without them. **Owner's decision (25/12/2026): remove `svb_orange.jpg` and `booting_warning.jpg`.**

What the bootloader accepts: both logos above are drawn, so baseline JPEG (SOF0), 8-bit YCbCr 4:4:4,
with or without restart markers, standard or optimized Huffman tables, any APPn markers. The exact
limits are not known; the splash keeps the stock size and coding.

## The splash

`modules/exynos990/up_param/splash/splash.svg`, 1440x3200 like the stock `logo.jpg`: the MI logo (280 px)
at the exact center, "Powered by" (Google Sans Medium), the 2023 Android wordmark (560 px) and the robot
head (274 px) standing on the bottom edge, as on the owner's photo of the Xiaomi splash (the first layout,
415 and 203 px with the head 140 px up, looked small and "floating" on the phone; 40 px up still floated). Parts, sources and licenses in
`modules/exynos990/up_param/README.md` (Xiaomi and Android logos from Wikimedia Commons, public domain
and CC BY 3.0; the text as outlines, so the build needs no font). `scripts/up_param_build.sh` renders it
at `PANEL_WIDTH`x`PANEL_HEIGHT` (9:20 only), `rsvg-convert` then `pngtopnm` then `cjpeg -quality 95
-sample 1x1 -baseline` (167 KB against 147 KB of the stock logo), and checks it with the tool.

## Putting it there

`hyos_up_param` (modules/exynos990/up_param, static arm64) edits the phone's own up_param: `logo.jpg`
replaced, the two warning files removed, every other member byte for byte and in its order, the archive
parsed again before the write, the rest of the partition zeroed, nothing written when it is already
done, the first original kept, read back after the write (previous contents written back on a
mismatch).

The installers write it, as they write the other partitions (owner's choice, 25/12/2026), with the same
command on the phone's own up_param:

```
hyos_up_param apply /dev/block/by-name/up_param --set logo.jpg=<logo.jpg> \
    --remove svb_orange.jpg --remove booting_warning.jpg --backup <dir>/up_param_orig.bin
```

1. **Recovery ZIP** (`scripts/package.sh`): it carries `hyos_up_param` and `splash_logo.jpg` (from the
   vendor of the port) and runs them in the recovery right after boot and dtbo. The backup goes to prism
   when it is already the `hyos_rescue` ext4, otherwise to CACHE (`/cache/hyos990/up_param_orig.bin`).
   The splash shows from the first boot. A failure only prints a line ("the system writes it at boot")
   and the installation goes on.
2. **A/B OTA postinstall** (`system/bin/hyos_kernel_slot` of `port/system/Kernel slots for the
   ShitBootloader`): after copying the slot kernel to prism it runs the tool and the logo of the new
   system (`platforms/exynos990/port/system/HyperOS splash logo`), before the reboot. A failure only warns
   (failing would cancel the update). Postinstall runs under the policy of the system being updated, so
   this works from updates made on 0.4.4 or later (its vendor policy gives postinstall up_param); an
   update from 0.4.3 cannot open the partition.
3. **Boot fallback**: `platforms/exynos990/port/vendor/HyperOS splash logo` keeps the `hyos_splash`
   service (own SELinux domain) for that first update: once per boot, after `boot_completed`, the vendor
   copy of the tool writes up_param only when it does not hold the splash yet (prism backup; without
   prism nothing is written), with its report in the kernel log (`dmesg | grep hyos_up_param`). After an
   installer has written it, the service finds nothing to do.

SELinux (vendor module): `hyos_splash` reads `vendor_configs_file`, opens `up_param_block_device` through
the `block_device` link (read, write, ioctl for BLKGETSIZE64), writes the backup in `hyos_kernel_slot_file`
(`/mnt/rescue/hyos990-boot`) and the kernel log through init's descriptor; `postinstall` gets the same
link and `up_param_block_device` (its prism rules come from the rescue module; it runs system files of the
new system, `system_file`, without a transition). Compiled with `secilc` on the policy of face test
vendor 7: the same 17 neverallow failures as without it; the search of `hyos_splash` on the `/mnt/rescue`
`cache_file` joins the existing failure of domain.te:1151 that `hyos_rescue` already has (vendor domains
on core data directories).

## Going back

The original is in prism: `dd if=/mnt/rescue/hyos990-boot/up_param_orig.bin of=/dev/block/by-name/up_param`
as root (the boot fallback and the next update would write the splash again: disable both splash modules
first), or
Heimdall `--UP_PARAM` in Download mode, or the BL of a stock firmware.

## Checks

- On the PC, on copies: both up_param images edited (G985F 25 members kept, 1 replaced; G986B 27 to
  25), GNU tar lists and extracts them, every member but `logo.jpg` identical to the original, a second
  run writes nothing; a 1440x3120 logo with `--expect 1440x3200`, a member that is not there and a file
  that is not a JPEG are refused.
- `tests/test_up_param.sh` (in `tests.yml`): GNU and ustar archives, warnings removed, headers kept,
  leftovers zeroed, pax, progressive, wrong size, unknown member, replace plus remove, oversized and a
  bad header checksum refused.
- `tests/test_port.sh` passed with the module.
- On the device (owner's go-ahead, 25/12/2026): the tool, run by hand as root on the S20+ (G985F, the
  modified up_param), saved the original in prism (`up_param_orig.bin`, same SHA-256 as the read-only copy
  `1d2c9ab9…`), wrote and read back the partition (identical to the image computed on the PC, `8dd4e943…`), and
  after a reboot S-Boot drew the new splash. The owner found the bottom block small and too high; it was
  enlarged and moved down until the head stands on the bottom edge.
- `tests/test_package.sh` passed with the ZIP step; the generated edify passes the package checker;
  `sh -n` on the postinstall.
- Not tested yet: the recovery ZIP step, the postinstall step and the boot fallback with their SELinux
  rules (need a build with the modules).
