# Porting HyOS990 to another device

HyOS990 builds HyperOS 4 (Android 17, donor nezha) on a LineageOS vendor and kernel. Since
01/12/2026 the builder is organized in **platforms** and **devices**, so other maintainers can add
their phones without copying the work done for the Galaxy S20+ (`y2s`, `y2slte`).

## Preferred bases: LineageOS kernel and vendor

Use a **LineageOS kernel and a LineageOS vendor** for the device whenever one exists. With
LineageOS sources:

- the HALs, libraries and drivers can be rebuilt and patched for HyperOS: lights, OMX, boot control,
  gatekeeper and audio are rebuilt from the LineageOS trees, and the kernel carries the HyOS990
  series;
- with a closed stock vendor you can only work around the blobs;
- the official LineageOS builds are pinned (URL and SHA-256 in `scripts/dependencies.sh`), so
  every maintainer starts from the same files.

A stock (OEM) vendor or kernel is possible, but expect much more work and less room to fix
problems.

## Layout

```
platforms/<platform>/
  platform.conf     kernel source, defconfig, patch series, DTB table, super layout, AVB inputs
  port/             (optional) platform modules: SoC HALs, TEE, audio, display...
devices/<device>/
  device.conf       model, platform, vendor base, kernel fragment, DTBO table
  port/             (optional) device modules: panel density, fingerprint position, cutout...
port/               base modules, every device: HyperOS itself (Updater, debloat, eSIM LPA, ...)
```

`./build.sh --list-devices` lists the devices, and `./build.sh <device> ...` builds one. The
`.conf` files are read line by line as `KEY=VALUE`; they are never executed. The scripts load them
with `scripts/device.sh`, and `apply.sh` sees every key as `HYOS_DEV_<KEY>` and `HYOS_PLAT_<KEY>`.

### Module layers: platform, device, base

The port modules have three layers: **base** (`port/`), **platform**
(`platforms/<platform>/port/`) and **device** (`devices/<device>/port/`).

- A fix that is the same everywhere goes into base once, instead of being recreated for each
  platform or device.
- All layers are applied together, in `PRIORITY` order (then `AFTER`/`BEFORE`).
- A module of a later layer (platform, then device) **replaces** the module with the same
  `partition/name` of an earlier layer. Use this to give one device its own version of a base
  module.
- In `module.conf`, `PLATFORMS=` and `DEVICES=` restrict a module; empty means all.

The kernel patch series follows the same idea:

- the platform series (`KERNEL_PATCHES`) is shared by every device of the platform;
- device kernel patches are planned. They need their own tree, because the devices of a platform
  share one checkout.

### `platform.conf`

| Key | Meaning |
| --- | --- |
| `PLATFORM`, `NAME` | Directory name and display name |
| `KERNEL_CATALOG` | Prefix of `<prefix>_URL` and `<prefix>_COMMIT` in `scripts/dependencies.sh` |
| `KERNEL_TREE` | Checkout under `out/kernel/` |
| `KERNEL_DEFCONFIG`, `KERNEL_FRAGMENT` | Defconfig and HyOS990 fragment (in the kernel tree) |
| `KERNEL_PATCHES` | Platform kernel series (applied in name order) |
| `KERNEL_DTB_TABLE`, `KERNEL_DTB_DIR`, `KERNEL_DTBO_DIR` | `mkdtimg` table and the DTS output directories |
| `KERNEL_LOADER_CONFIG` | ShitBootloader loader kernel fragment (optional) |
| `SUPER_SIZE`, `SUPER_GROUP`, `SUPER_GROUP_SIZE` | Dynamic partition layout |
| `AVB_DIR`, `AVB_VBMETA` | Factory vbmeta and footer templates of boot and dtbo |

### `device.conf`

| Key | Meaning |
| --- | --- |
| `DEVICE`, `NAME`, `MODEL` | Codename, display name, `ro.bootloader` model the installer checks |
| `PLATFORM` | Directory in `platforms/` |
| `VENDOR_CATALOG`, `VENDOR_CODENAME` | Catalog prefix (`_VERSION`, `_URL`, `_SHA256`) and codename of the LineageOS vendor build |
| `KERNEL_DEVICE_FRAGMENT`, `KERNEL_DTBO_TABLE` | Kernel config fragment and DTBO table |
| `DTBO_NAME` | Name of the DTBO in the kernel ZIP (`dtbo`, or `dtbo_lte` on the S20+ LTE) |

## Recovery and updates: OrangeFox and virtual A/B

Every HyOS990 device uses the same install and update path. A new device should keep it:

- **OrangeFox** ([docs/orangefox.md](orangefox.md)), built for the device with the HyOS990
  changes. It formats `/data` with the project quota Android 17 needs, decrypts the LineageOS
  FBE + metadata encryption, knows the `_a` partitions of `super`, and never sets the slot suffix
  that breaks the ROM ZIP. An old TWRP breaks the install in each of these points.
- **Virtual A/B** ([docs/virtual-ab.md](virtual-ab.md), overview at the top). Updates install in
  the background through the HyperOS Updater, with one reboot, automatic rollback after failed
  boots, and incremental payloads. "Virtual" means the second slot costs no extra partitions.
  - It needs dynamic partitions, a slot selector before init (kernel patch `0001` or the
    ShitBootloader loader), the AOSP boot control HAL, the HyperOS first stage with snapuserd and
    `/data` on device-mapper (metadata encryption).
  - The LineageOS kernel and vendor already cover most of it, another reason to prefer them.

## Adding a device

**Same platform** (for example another Exynos 990 phone):

1. Create `devices/<codename>/device.conf`, starting from `devices/y2s/device.conf`.
2. Pin its LineageOS vendor in `scripts/dependencies.sh` (a new catalog prefix) and run
   `./build.sh <codename> extract`.
3. Add its kernel fragment and DTBO table.
4. Put the hardware differences in `devices/<codename>/port/`: panel density, fingerprint position,
   cutout, firmware.
5. Build OrangeFox for the device (docs/orangefox.md); the install and the virtual A/B updates rely on it.
6. Build, then test on the device.

**New platform**: create `platforms/<platform>/platform.conf` with its LineageOS kernel and series,
then move or write the SoC modules for it. The base modules (HyperOS) are reused; the Exynos 990
modules are not.

## Current state (01/12/2026)

- Done (phase 1): `platform.conf`/`device.conf` for exynos990, y2s and y2slte. The scripts read
  them instead of fixed `y2s|y2slte` lists. `./build.sh --list-devices` exists. The module layers and
  `PLATFORMS=` work.
  - Checked against the build before the change: same dry run, identical kernel `.config` (real and
    loader), and a port tree with the same contents. The only differences are the build stamps and
    the archive metadata of the modules rebuilt in the apps stage.
- Pending (phase 2): move the Exynos 990 and S20+ modules out of `port/` into
  `platforms/exynos990/port/` and `devices/<device>/port/`. All 67 modules still live in the base
  layer with `DEVICES=y2s y2slte`.
- Pending (phase 3): move the hardware values that are still written inside modules into
  `device.conf`: density 588, FOD position, cutout, prism, vibrator firmware.
- Pending: device kernel patches, the universal S20+ kernel ZIP (the
  `kernel-dtbo.edify` table is S20+ only), and a `MAINTAINER` file per device.
