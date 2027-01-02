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
  platform.conf     kernel source, defconfig, patch series, DTB table, vendor fstab, rescue partition
  port/             (optional) platform modules: SoC HALs, TEE, audio, display...
devices/<device>/
  device.conf       model, platform, vendor base, kernel, partitions (scheme, A/B, super), AVB, hardware
  AGENTS.md         device guide and record: hardware, what can and cannot be done, every delivery
  port/             (optional) device modules: display calibration, brightness curve, island...
  kernel/           (optional) device kernel patches (KERNEL_DEVICE_PATCHES)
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
- In `module.conf`, `PLATFORMS=` and `DEVICES=` restrict a module; empty means all. Modules of the
  platform and device layers do not need them: the layer already limits them.
- `REQUIRES=<KEY>=<value>` (several pairs separated by spaces, alternatives with `|`) turns a module
  on only for devices whose `device.conf` has that value: a platform module that needs a given chip
  (`REQUIRES=NFC_CHIP=slsi`, `HAPTICS=cs40l25`, `FOD_SENSOR=qbt2000`, `ESIM_SLOT=2`, `AB=virtual`)
  stays off on a phone of the platform without it.
  `REQUIRES=DONOR=<codename>` matches the platform's HyperOS donor (`DEVICE` of `HYPEROS_CONFIG`), for a module made
  for one donor ROM (`REQUIRES=DONOR=mist` on the Exynos 9611 since rodin became its donor, 27/12/2026).
- With `INHERITS=<device>`, the order is base, platform, inherited device, device. Variants of one
  phone (y2s and y2slte) share `devices/y2s/port/`.
- Module scripts find the repository with `HYOS_ROOT_DIR` (exported by `scripts/device.sh`), since
  the directory depth differs per layer. `hyos_module_dir <partition>/<name>` prints the directory a
  device uses for a module.

The kernel patch series follows the same idea:

- the platform series (`KERNEL_PATCHES`) is shared by every device of the platform;
- a device adds its own series with `KERNEL_DEVICE_PATCHES=` (device.conf, optional). The devices
  of a platform share one checkout, so such a device gets its own git worktree of it
  (`out/kernel/<KERNEL_TREE>-<device>`, same pinned commit) with the platform series and then its own;
  devices without patches keep building from the shared tree. A variant with `INHERITS=` gets the
  patches of the device it inherits.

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
| `VENDOR_FSTAB` | First-stage fstab of the vendor, `fstab.<ro.hardware>` (`fstab.exynos990`): rewritten by the port modules, copied into the boot ramdisk |
| `RESCUE_PARTITION`, `RESCUE_BLOCK_TYPE` | Spare partition used as the Xiaomi `/mnt/rescue` (logs, ShitBootloader kernel slots) and its SELinux type (`prism`, `prism_block_device`) |

| `HYPEROS_CONFIG` | (optional) HyperOS donor of the platform; default `configs/hyperos.conf`. See "Firmware per platform" |
| `PORT_CONFIG` | (optional) Source of each partition (`hyperos` or `lineage`); default `scripts/port.conf` |

### Firmware per platform

By default every platform is built from the same HyperOS donor (nezha, `configs/hyperos.conf`). A platform can
have its own, for example a lighter ROM for a phone with a smaller `super` or a weaker GPU:

```
# platforms/<platform>/platform.conf
HYPEROS_CONFIG=platforms/<platform>/hyperos.conf
PORT_CONFIG=platforms/<platform>/port.conf
```

- `hyperos.conf` has the keys of `configs/hyperos.conf` (`DEVICE`, `REGION`, `METHOD`, `VERSION`...). With
  `VERSION=latest` there must be only one extraction of that donor and region; pin the version to keep more.
- `METHOD` may be `Fastboot` or `Recovery`; several phones only get HyperOS 4 as Recovery packages. Both give the
  same extraction.
- `port.conf` only lists the partitions the platform builds; each one must be in `PARTITIONS` of the device.
- The LineageOS vendor was already chosen per device (`VENDOR_CATALOG`, `VENDOR_CODENAME`).
- Several donors can be downloaded and extracted side by side. The extractor, the port, the images and the
  boot ramdisk only look at the donor of the platform; `--hyperos-config` may change the version or the
  channel but not the donor.
- The modules of `port/` were written for nezha. A different donor may not have the same files or smali:
  a module then stops the build. Give the platform its own version of it (same `partition/name`
  in `platforms/<platform>/port/`), or limit the base one with `PLATFORMS=`.

### `device.conf`

| Key | Meaning |
| --- | --- |
| `DEVICE`, `NAME`, `MODEL` | Codename, display name (installer messages), `ro.bootloader` model the installers check |
| `MAINTAINER`, `MAINTAINER_CONTACT` | Who maintains the device (required; `--list-devices`, `ro.hyos.maintainer`, `hyos_build_info.txt`) and where testers report bugs |
| `PLATFORM` | Directory in `platforms/` |
| `INHERITS` | (optional) Another device of the same platform whose `port/` layer applies first (y2slte inherits y2s: same phone, other modem). One level only |
| `VENDOR_CATALOG`, `VENDOR_CODENAME` | Catalog prefix (`_VERSION`, `_URL`, `_SHA256`) and codename of the LineageOS vendor build |
| `KERNEL_DEVICE_FRAGMENT`, `KERNEL_DTBO_TABLE` | Kernel config fragment and DTBO table (the kernel stage builds one `dtbo.img` per device) |
| `SHARED_DEVICES`, `PACKAGE_NAME` | (optional) Other devices the images of this one also serve, and the name used in the package files. See "One ROM for several models" |
| `KERNEL_DEVICE_PATCHES` | (optional) Directory of device kernel patches, applied after the platform series in the device worktree |
| `PRODUCT_MODEL` | Marketing model for `ro.hyos.model` (`SM-G986B`) |
| `PARTITION_SCHEME` | `dynamic` (a `super` partition with logical partitions) or `legacy` (fixed system and vendor only, as on the Galaxy S10+). Only `dynamic` is built today; `legacy` is refused (a base change, see "Who changes what") |
| `AB` | `virtual` (HyOS990 virtual A/B over `super`) or `none` (single slot). Only `virtual` is built today; `none` is refused |
| `PARTITIONS` | Partitions the port may change and the OTA payload carries; every partition of `scripts/port.conf` must be listed (the port refuses others) |
| `SUPER_SIZE`, `SUPER_GROUP`, `SUPER_GROUP_SIZE` | Factory dynamic partition layout (`META/dynamic_partitions_info.txt` of the stock firmware) |
| `AVB_DIR`, `AVB_VBMETA` | Factory vbmeta (patched to flags 3) and footer templates of boot and dtbo |
| `BOOTLOADER_MENU` | (optional) `yes`: `package.sh` puts the ShitBootloader menu (repository in `HYOS_SBL_DIR`, default `../ShitBootloader`) as `/init` of the boot.img, on the same kernel, without kexec. Not together with the kernel slots of the Exynos 990 platform |
| `NFC_CHIP`, `HAPTICS`, `ESIM_SLOT`, `GNSS_CHIP` | Hardware that turns platform modules on through `REQUIRES=` (`slsi`, `cs40l25`, `2`, `bcm4775` on the S20+); empty: the device does not have it |
| `WIRELESS_CHARGING` | (optional) `yes`: Qi charging and reverse wireless charging (PowerShare); the IMiCharge HAL offers them to HyperOS only then, because `sec_battery` registers the wireless power supply on Samsung phones without a coil too (S20+: `yes`) |
| `PANEL_WIDTH`, `PANEL_HEIGHT` | Native panel mode in pixels (FOD scaling, touch scaling, `persist.sys.miui_default_resolution`) |
| `PANEL_DENSITY` | HyperOS density (`ro.sf.lcd_density`); pick the one that gives about 392 dp, the width nezha is drawn for (588 on a 1440 px panel) |
| `PANEL_RESOLUTION_SWITCH` | Widths of the Settings resolution switch, native first (`1440 1080`) |
| `FOD_SENSOR`, `FOD_POSITION`, `FOD_SIZE` | Under-display fingerprint: name the HAL reports, top-left corner and side of the HyperOS icon in native pixels; `FOD_SENSOR=qbt2000` also turns the ultrasonic fingerprint modules on |
| `FOD_TOUCH_RADIUS`, `FOD_SENSOR_RECT` | Touch area around the icon center that wakes the sensor, and the sensor rectangle sent to the touch firmware (`set_fod_rect`) |

### One ROM for several models

`SHARED_DEVICES="<device> ..."` in `device.conf` makes one build serve more phones, as LineageOS does
with its `y2s` ROM (SM-G985F and SM-G986B). y2slte serves y2s: `./build.sh y2slte ...` is the only
build the S20+ family needs.

- **What may differ:** `NAME`, `MODEL`, `PRODUCT_MODEL`, the maintainer and the DTBO
  (`KERNEL_DEVICE_FRAGMENT`, `KERNEL_DTBO_TABLE`). Every other key and the module layers must be equal;
  `scripts/device.sh` refuses the device and names the difference. The model option of the device
  fragment must only select overlays (true on universal9830: no C code reads `CONFIG_MODEL_Y2S*`).
- **Kernel:** one `Image`, plus `dtbo-<other>.img` for each other device.
- **Installers:** the recovery and kernel ZIPs carry `dtbo_<device>.img` per model, refuse other phones
  before any write and flash the overlay that matches `ro.bootloader`. The Odin AP for TWRP has no
  DTBO (the ZIP inside flashes it); `odin-direct` only has the DTBO of the build device.
- **Running system:** init sets `ro.hyos.device` and `ro.hyos.model` from `ro.boot.em.model`
  (`system/etc/init/hyos990-device.rc`, generated by `system/ROM identification`); an unknown model gets
  the names of the build device, kept in `ro.hyos.build_device`.
- **OTA:** the DTBO is not in the payload, so one full package and one incremental serve every model.
  `ota_publish.sh` writes one manifest per device (`ota-y2slte.json`, `ota-y2s.json`) with the same
  files, and the Updater replaces `{device}` in `ro.hyos.ota.manifest`.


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
  - Kernel: `DM_USER` for snapuserd (the Galaxy M21s 4.14 kernel needed a backport, patch `0041` of the 9611
    series) and no io_uring (`vendor/Virtual A-B` writes `ro.virtual_ab.io_uring.enabled=false`).
  - The LineageOS kernel and vendor already cover most of it, another reason to prefer them.

## Who changes what

- A device maintainer (`MAINTAINER` in its `device.conf`) changes only `devices/<device>/`: its
  `device.conf`, its module layer, its kernel patches and its `AGENTS.md`.
- `devices/<device>/AGENTS.md` is the device guide and record: hardware, what can and cannot be
  done, and every delivery (date, request, files, checks, pending). Agents read it before working on
  the device and use it as the device memory. This applies to the repository owner too.
- Everything else is the base: the builder, the base and platform layers, patches, modules, configs,
  tests and shared docs. Only the repository owner (At30c) changes it, recorded in the root
  `AGENTS.md`. To ask for a base change (a new key, a module to share, legacy partitions, a
  single-slot layout), bring the idea to the owner through a direct communication channel: a GitHub
  Issue on At30c/HyOS990 or a direct message to the owner.

## Adding a device

**Same platform** (for example another Exynos 990 phone):

1. Create `devices/<codename>/device.conf`, starting from `devices/y2s/device.conf`, with your
   name in `MAINTAINER` (and `MAINTAINER_CONTACT`, where testers report bugs) and its hardware
   keys: model, panel size and density, fingerprint position, partitions (scheme, A/B, super layout,
   AVB inputs) and the hardware keys (`NFC_CHIP`, `HAPTICS`, `FOD_SENSOR`, `ESIM_SLOT`; see "Hardware
   values"). Create `devices/<codename>/AGENTS.md` from the y2s one: hardware, what can be done,
   record. A variant of
   an existing phone uses `INHERITS=` and only writes what differs. `./build.sh --list-devices`
   shows it, or the error in its `.conf`.
2. Pin its LineageOS vendor in `scripts/dependencies.sh` (a new catalog prefix) and run
   `./build.sh <codename> extract`.
3. Add its kernel fragment and DTBO table. Device-only kernel changes go in
   `devices/<codename>/kernel/` as patches (`KERNEL_DEVICE_PATCHES=devices/<codename>/kernel`);
   a fix that helps every phone of the platform goes into the platform series instead.
4. Put the hand-tuned resources in `devices/<codename>/port/`: display calibration (status bar,
   corners, cutout), brightness curve, island. Start from the y2s modules. A platform module that
   does not fit the phone is replaced by a module with the same name there.
5. Build OrangeFox for the device (docs/orangefox.md); the install and the virtual A/B updates rely on it.
6. Build, then test on the device.

**New platform**: create `platforms/<platform>/platform.conf` with its LineageOS kernel and series
and its vendor fstab name (`VENDOR_FSTAB`), then move or write the SoC modules for it. The base modules (HyperOS) are reused; the Exynos 990
modules are not.

## Hardware values: keys, not module code

Modules read the hardware of a device from `device.conf` and `platform.conf`, so a module is
written once for every phone that can use it:

- in `props.txt`, `${HYOS_DEV_<KEY>}` and `${HYOS_PLAT_<KEY>}` expand to the value (an unset key
  stops the build and names the file), for example `ro.sf.lcd_density=${HYOS_DEV_PANEL_DENSITY}`;
- `apply.sh` and `compile.sh` get every key as the environment variable `HYOS_DEV_<KEY>` /
  `HYOS_PLAT_<KEY>`;
- the keys a module mentions, with their values, are part of its hash: changing `PANEL_DENSITY`
  redoes only the modules that use it.

A device with `INHERITS=` gets the keys of the inherited device as defaults and only writes what
differs (y2slte only sets its model, kernel fragment and DTBO).

Hand-tuned resources stay inside the device modules: the status bar heights and paddings, rounded
corners and cutout path (`product/Stock display calibration`), the brightness curve
(`product/Samsung brightness compatibility`) and the island dimensions (`product/Samsung dynamic
island`). They are many coupled numbers adjusted on the phone, not values another maintainer could
fill in blind.

## Where the modules live (02/12/2026)

| Layer | Modules | What goes there |
| --- | --- | --- |
| `port/` (base) | 28 | HyperOS itself and generic Android work: Updater, debloat, eSIM LPA, signature patches, virtual A/B props, Qualcomm leftovers of the donor, donor kernel modules removed, ROM identification, 2G removal |
| `platforms/exynos990/port/` | 37 | Exynos 990, Samsung and LineageOS vendor work: `vendor/LineageOS` (lights, OMX, boot control...), AIDL graphics, the Xiaomi HALs over Samsung drivers (charge, display feature, touch feature, performance), SehLights and the ultrasonic fingerprint touch, the Samsung RIL (SIM toggle, TeleService, eSIM on slot 2), kernel 4.19 workarounds (BPF, schedtune, boot timer, cache logs), the rescue partition and the ShitBootloader kernel slots, the HyperOS SELinux and fstab additions for the LineageOS vendor, and, with the `device.conf` values, panel density, resolution switch and the fingerprint position |
| `devices/y2s/port/` (also y2slte) | 3 | Galaxy S20+ hand-tuned resources: stock display calibration, brightness curve, dynamic island |

Rule of thumb: a module goes to the most general layer where it is still correct. If another Exynos
990 phone (S20, S20 Ultra, Note20) would need it with only different `device.conf` values, it is
platform; if any HyperOS port would, it is base.

## Current state (03/12/2026)

- Done (20/12/2026): firmware per platform (`HYPEROS_CONFIG`, `PORT_CONFIG`).
- Done (20/12/2026): `SHARED_DEVICES`, one ROM for the S20+ LTE and 5G.
- Done (phase 1, 01/12/2026): `platform.conf`/`device.conf` for exynos990, y2s and y2slte. The
  scripts read them instead of fixed `y2s|y2slte` lists. `./build.sh --list-devices` exists.
- Done (phase 2, 02/12/2026): the modules moved out of the base layer; `INHERITS=` lets y2slte use
  `devices/y2s/port/`; the module scripts use `HYOS_ROOT_DIR`; the `DEVICES=y2s y2slte` lines were
  removed. Checked: same `scripts/port.sh plan` for y2s and y2slte, same image contents.
- Done (phase 3, 02/12/2026): hardware values as keys (tables above). `PRODUCT_MODEL` replaced the
  model table of `system/ROM identification`; `PANEL_*` and `FOD_*` feed panel density, the
  resolution switch, the fingerprint props and (until 02/12/2026, when the HyOS990 fingerprint HAL
  replaced it) the HyosFodTouch smali; `FOD_SENSOR_RECT` now reaches that HAL as
  `ro.vendor.fingerprint.tsp_fod_rect`; `RESCUE_PARTITION`/`RESCUE_BLOCK_TYPE` replaced `prism` in the
  rescue module and the ROM ZIP. Those three modules moved up to the platform layer.
- Done (phase 4, 03/12/2026), the builder is open to new devices:
  - device kernel patches (`KERNEL_DEVICE_PATCHES`, own worktree of the platform checkout);
  - maintainers as `device.conf` keys (`MAINTAINER`, `MAINTAINER_CONTACT`; `NAME` is now required
    too), shown by `--list-devices` and stamped as `ro.hyos.maintainer`;
  - one kernel ZIP per device: on the LineageOS kernel each device already has its own Image, so the
    ExtremeKRNL-era universal S20+ ZIP (`scripts/installer/kernel-dtbo.edify`) and `DTBO_NAME` are gone;
    the installers print the device `NAME`;
  - the vendor fstab name is the platform key `VENDOR_FSTAB` (packager, `vendor/Virtual A-B`,
    `vendor/HyperOS partitions on LineageOS`); `scripts/gatekeeper_build.sh` takes a device and uses
    its vendor codename.
- Left as they are: the helper builds (`graphics_build.sh`, `camera_build.sh`, `fingerprint_hal_build.sh`,
  ...) build Exynos 990 sources from `modules/exynos990/` and are called by the platform modules; a new
  platform writes its own. `scripts/audio_build.sh` is the legacy Samsung-era HIDL audio build (S20+
  only, removal pending).
- 03/12/2026, after phase 4:
  - the partition layout moved to `device.conf`: `PARTITION_SCHEME`, `AB`, `PARTITIONS`, the super layout
    and the AVB inputs, which were platform keys although they come from one model's firmware;
  - hardware keys and `REQUIRES=` keep the S20-family modules (S.LSI NFC, CS40L25 haptics, ultrasonic
    fingerprint, eSIM on slot 2, virtual A/B) off on a platform phone without that hardware (the
    Note20 family has NXP NFC);
  - every device has its `AGENTS.md`, and base changes are reserved to the owner ("Who changes what").
- 01/01/2027: the Galaxy S20 Ultra (`z3s`) added as the first device that was not in the builder from the
  start: `INHERITS=y2s` for the display calibration (the SM-G988B factory overlay has the S20+ values), its own
  LineageOS vendor and kernel fragment, the LineageOS `vbmeta.img` as AVB input (no Samsung firmware download), and
  an OrangeFox_y2s variant. See `devices/z3s/AGENTS.md`.
- 02/01/2027: the Galaxy S20 5G (`x1s`) added the same way (`INHERITS=y2s`, own LineageOS vendor and kernel
  fragment, the LineageOS `vbmeta.img`); the display values and fingerprint distance came from the Android-Dumps dump
  of the LTE SM-G980F. See `devices/x1s/AGENTS.md`.
- 02/01/2027: the Galaxy S20 LTE (`x1slte`) added; its build also serves the `x1s` (`SHARED_DEVICES`). Both inherit `y2s`, so their
  common keys are written in both files. See `devices/x1slte/AGENTS.md`.
