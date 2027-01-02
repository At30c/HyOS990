# Port modules

Modules live in three layers (docs/porting.md): this directory is the base layer (every device);
`platforms/<platform>/port/` and `devices/<device>/port/` hold the platform and device layers, with the
same `<partition>/<module>/` structure. All are ordered together by priority, and a module of a
later layer replaces the one with the same partition/name. A device with `INHERITS=<device>` (y2slte
inherits y2s) gets the inherited device layer before its own. Since 02/12/2026 this layer only holds
the HyperOS and generic Android modules (28); the Exynos 990, Samsung and LineageOS vendor modules
(37, among them panel density, resolution switch and fingerprint position, fed by
`device.conf`) are in `platforms/exynos990/port/`, and the Galaxy S20+ hand-tuned resources (3:
calibration, brightness curve, island) in `devices/y2s/port/`. Module scripts reach the repository with `HYOS_ROOT_DIR`, never with
`$HYOS_MODULE_DIR/../../..` (the depth differs per layer).

Since 29/11/2026 the port has a single vendor base, the LineageOS 24.0 y2s vendor
(`scripts/port.conf`); the Samsung firmware is no longer downloaded or extracted, and the modules
that only served the Samsung vendor were removed (VNDK v30, SELinux VNDK compatibility, HyperOS
and Samsung contexts, EROFS fstab, encryption off, TEEGRIS waits, ueventd copy, Samsung
multimedia, Samsung performance boost, USB composition, and the audio/Bluetooth/lights/vibrator/
OpenMAX/Codec2 parts of `vendor/LineageOS`). The few Samsung reference files the remaining modules
need are kept in `configs/samsung-stock/` and `configs/avb/`.

`vendor/AIDL graphics` integrates the graphics chain built by scripts/graphics_build.sh:
allocator V2, mapper Stable-C and Composer V5. It runs in patches, keeps the camera HIDL
allocator, disables the HIDL Composer and registers RC/VINTF/contexts. It builds when the
publication is missing or the sources/recipes/headers change. See docs/aidl-graphics.md.

`vendor/LineageOS` holds the LineageOS components the LineageOS 24.0 vendor lacks or that HyOS990
replaces, one part per subdirectory: `bootctl/` (AOSP boot control HAL, scripts/bootctl_build.sh),
`fingerprint/` (HyOS990 fingerprint HAL from the LineageOS Samsung one, HyperOS finger events and
the Xiaomi extension, scripts/fingerprint_hal_build.sh, docs/fingerprint-hal.md) and `vibrator/`
(HyOS990 vibrator HAL, whole CS40L25 wavetable, scripts/vibrator_build.sh, docs/vibrator-hal.md;
`product/HyperOS haptics` sets the HyperOS `sys.haptic.*`). `vendor/Virtual A-B` (after it) adds `slotselect` to the logical fstab entries (dropping the
AVB flags) and copies the A/B props of the HyperOS vendor; `product/Virtual A-B` removes
`ro.product.ab_ota_partitions`. See docs/virtual-ab.md.

The `product/Samsung brightness compatibility` module (priority 35) reads the stock SM-G986B
overlay values kept in `configs/samsung-stock/values` and writes the real 272-point curve to
`display_id_0.xml`, normalized from 0..486 for the framework and keeping 2..800 nits. It only
migrates the recognized old Xiaomi copy and refuses any other diverging file. The buildable
`system/Samsung SehLights compatibility` module (priority 20, after the platform signature)
rebuilds `services.jar`: for the display light, it calls the Samsung Binder extension with a raw
level of 0..48600; for the other lights, it keeps `ILights.setLightState`. Conceptual base and
protocol: Salvo Giangreco's patch in UN1CA/ShitStockModOrSomething, GPL-3.0-or-later, with
attribution preserved. Test in `tests/test_display_brightness.sh` and diagnosis in
`docs/boot-loop-20261117-brightness.md`.

Each partition has its own directory (`port/<partition>/`) and each change is a module
(`port/<partition>/<module name>/`, names with spaces are accepted). `scripts/port.sh` covers
three `build.sh` stages, in this order (after the kernel):

1. `base`: copies the base defined in `scripts/port.conf` (source of each partition: `hyperos`
   or `samsung`) to the work_dir;
2. `patches`: applies the modules in order (items below, except `compile.sh`);
3. `apps`: runs the `compile.sh` of each module that has one, to build APK/JAR.

Then come `images` and `package`. `--redo "partition/name"` (`--module` in `build.sh`) forces a
module to be redone in `patches` and, in `apps`, builds only that module.

## Order

1. `PRIORITY` (lowest first); a module without `PRIORITY` runs last, after all the ones that
   have a priority;
2. inherited priority: a prerequisite (target of `AFTER` or source of `BEFORE`) inherits the
   lowest priority of the modules that depend on it and runs right before them; so a module
   without priority that another one requires does not delay the dependent (`plan` shows
   "inherited N");
3. dependencies: `AFTER=<ref>` (runs after) and `BEFORE=<ref>` (runs before), one per line,
   repeatable. `<ref>` is `partition/name` or just `name` (same partition);
4. ties: own priority, then partition/name in alphabetical order.

A missing or circular dependency stops before any change; a dependency on a disabled module
(`ENABLED=false` or outside `DEVICES`) is ignored with a warning. `scripts/port.sh plan` shows
the order without changing anything.

## Module contents

| Item | Effect |
|---|---|
| `module.conf` | `PRIORITY` (optional; without it, the module goes last), `AFTER`, `BEFORE`, `DESCRIPTION`, `ENABLED`, `DEVICES`, `PLATFORMS` (platform names of `platforms/`), `VENDOR_BASES` (`samsung` and/or `lineage`: only with that vendor base, the source of `vendor` in the base file; `build.sh --vendor-base`), `REQUIRES` (`<KEY>=<value>` pairs: only for devices whose device.conf has that hardware, for example `NFC_CHIP=slsi`, `AB=virtual`), `SIGN` (default `true`: signs with the project key every APK the module adds or changes in any partition; `false` keeps the original signature) |
| `files/` | Tree copied over the partition root; new files go into `fs_config` (0644, 0755 in `bin/`/`xbin/` and directories) and into `file_context` (context of the closest parent directory) |
| `remove.txt` | Paths to delete (one per line), along with their `fs_config`/`file_context` entries |
| `props.txt` | `key=value` sets, `-key` removes; `@path` switches the target file (default: the partition's main build.prop); `${HYOS_DEV_<KEY>}`/`${HYOS_PLAT_<KEY>}` expand to the `device.conf`/`platform.conf` value |
| `fs_config.txt`, `file_contexts.txt` | Lines that replace (same first column) or add entries. Extraction format: in `system`, key relative to the image root (`system/bin/x`); in the others, with the partition name (`vendor/bin/x`); in `file_context`, always an escaped absolute path (`/vendor/bin/x`) |
| `compile.sh` | `apps` stage: builds APK/JAR in `HYOS_BUILD_DIR` (cleaned when the module changes), reading the partitions with the patches already applied in `HYOS_PORT_DIR`, and leaves the result in `HYOS_OUTPUT_DIR/<partition>/<path>`, installed and recorded in the work_dir. Only runs when the module changed |
| `apply.sh` | Run last, with `HYOS_PARTITION_DIR`, `HYOS_MODULE_DIR`, `HYOS_PORT_DIR`, `HYOS_BUILD_DIR` (build directory, cleaned when the module changes) and `HYOS_DEVICE`; `HYOS_EXTRACT_HYPEROS` and `HYOS_EXTRACT_LINEAGE` point to the extractions (to copy large files without keeping them in the repository); the few Samsung reference files live in `configs/samsung-stock` and `configs/avb` |

File paths inside the partitions cannot contain spaces (a limit of the `fs_config` format);
module names can.

The `product/Debloat` module uses `remove.txt` to list the apps removed from Product. The first
entry is `MIUIFindDeviceCN`.

## Incremental assembly

The `work_dir` (`out/port/<device>/fs/`) is reused between runs:

- each partition base is only copied the first time or when the source extraction changes
  (identity in `state/base/`);
- each module has a fast SHA-256 of its directory (path, type, mode, size, date and link
  target, without reading the content). A content change with the same size and the same date
  is not detected: `touch` on the file forces a redo;
- modules that keep the same position and the same SHA stay as they are. From the first changed
  one (or new, deleted, disabled, reordered) on, what they had applied is undone by restoring
  from the base the paths they touched, and they are reapplied. If an earlier module touched
  one of those paths, it is reapplied too, so its change is not lost;
- redone modules have their build directory (`build/<id>/`, `HYOS_BUILD_DIR` in `apply.sh`, for
  APK/JAR) deleted first;
- `fs_config` and `file_context` are regenerated on every run: base + the operations recorded by
  each module (`state/mod/<id>/ops`);
- interrupted run: the next one copies the base again and reapplies everything;
- `--force` (`./build.sh port --repack`) deletes the `work_dir` and starts over;
- only the device being built keeps its `work_dir`: the `base` stage of `build.sh` deletes the
  ones of the other devices (`HYOS_KEEP_PORTS=1` keeps them, for example to make the OTA of a
  device after building another one).

What `apply.sh` and `compile.sh` print goes to `state/mod/<id>/apply.log` and `compile.log` and to
the port and build logs, not to the terminal; a failed script shows the end of its log. The module
order is listed in full by `scripts/port.sh plan` (and `./build.sh --dry-run`); a build prints one line and
keeps the list in its log.

`apply.sh` must not edit `fs_config`/`file_context` directly: files it creates or deletes in
any partition are detected by comparing the tree before and after, and recorded automatically;
for another owner, mode or context, use `fs_config.txt`/`file_contexts.txt`.

## Existing modules

`system/SELinux VNDK compatibility` (priority 900, both targets) calls `scripts/filter_cil.sh`:
it reads ro.vndk.version from the vendor build.prop/default.prop, selects `<version>.0.cil`
from the Samsung extraction and checks plat_sepolicy_vers.txt. It keeps the expressions whose
symbol appears in the vendor/odm CIL files, plus the needed auxiliary definitions. The
generated file goes into the system mapping with metadata recorded by the port. The Samsung
source is preserved. It does not modify vendor policies, does not disable SELinux and does not
semantically validate the full policy. The filter refuses expressions outside the four
supported mapping formats instead of deleting them silently.

`vendor/Disable encryption` (priority 10, after the EROFS fstab module, enabled on
y2s/y2slte, Samsung vendor base only since 29/11/2026) removes fileencryption, forceencrypt, forcefdeorfbe, encryptable,
metadata_encryption, keydirectory and forceencrypt_quota from the fs_mgr fields of
`vendor/etc/fstab*`. It preserves comments, AVB and the other options. The package stage
copies the resulting fstab.exynos990 into the ramdisk. It does not change the extracted base
and does not format or decrypt existing data. Redo patches, images and package to include it;
boot compatibility pending.
The LineageOS base keeps its official FBE v2 + `metadata_encryption=aes-256-xts`
(dm-default-key): virtual A/B maps its COW images in `/data/gsi/ota` only when `/data` sits on
device-mapper. Switching an installed device to it requires formatting `/data`.

| Module | State | What it does |
|---|---|---|
| `system/Platform signature` | enabled | `services.jar` patch (base: the UN1CA signature patch): system apps signed with the project key are accepted as platform apps; removes the jar `oat`. See `docs/signing.md` |
| `system/BPF on kernel 4.19` | enabled | Rebuilds the `com.android.tethering` APEX: disables the kernel 5.4/5.10/5.15 locks of `netbpfload` and the 5.4 lock of `libnetd_updatable.so`, enables the 4.19 variants of `ingress/egress_stats` in `netd.o` for API 37 and disables the ringbuf consumers of `service-connectivity.jar`; payload and container re-signed with the project keys (base: `tethering_legacy` from the user's fork). See `docs/bpf-kernel-419.md` |
| `system_ext/Skip Find Device` | enabled | Rebuilds `Provision.apk` so `FindDeviceState.isAvailable(Z)` returns available without querying `content://com.xiaomi.finddevice.provider`, avoiding the main thread hang, and so `StateMachine.run(0)` advances with `transitToNext()` in `FindDeviceState`, avoiding the return to the account step. See `docs/provision-finddevice.md` |
| `system/Physical SIM toggle` | enabled | Rebuilds `telephony-common.jar`: on IRadio < 1.5, `enableUiccApplications` powers the card down/up with `setSimCardPower` (`HyosSimPower`, source in `java/`, smali generated with the stubs in `stubs/` through `javac`, `android-d8` and `apktool`), `areUiccApplicationsEnabled`/`canToggleUiccApplicationsEnablement` answer, and a card powered down by the user is reported as present with UICC applications disabled. The ICCID stays in `persist.radio.hyos.simoff.<phone>`. See `docs/ims-esim.md` |
| `system/No 2G on the SIMs` | enabled | `hyos_no2g` init service (shell, after `sys.boot_completed=1`) sets the AOSP ENABLE_2G reason without 2G on every subscription through `service call phone` (transaction codes read from `framework.jar` by `apply.sh`); HyperOS rewrites the user reason with GSM at phone restarts, and TIM refuses the eSIM on 2G (cause 17). See `docs/ims-esim.md` |
| `system/Kernel slots for the ShitBootloader` | enabled | Placeholders `system/etc/hyos990/boot_slot.img` and `loader.img` (the loader the system installs in `boot` after a confirmed boot, 0.2.5; both filled by `scripts/kernel_slot.sh` in the images stage) and the A/B OTA postinstall `system/bin/hyos_kernel_slot`, which copies the new slot kernel to `/mnt/rescue/hyos990-boot/boot_<a\|b>.img` for the ShitBootloader loader |
| `system/TeleService on the Samsung RIL` | enabled | Rebuilds `TeleService.apk`: (1) `NotificationMgr.updateMwi` no longer re-posts the voicemail notification on a refresh when it is already visible (`mwi.pl`; see `docs/phantom-notifications.md`); (2) `QcMiuiEsimManager$QcAidlEsimInner.getCurrentSimType`/`setEsimStateEx` read and wrote the Qualcomm NV item `uim_hw_config` through the `qcrilmsgtunnel` hook (`RADIO_NOT_AVAILABLE` on Exynos); on the Samsung RIL (`ril.simslottype2` set) they go to `HyosEsimSamsung` (source in `java/`, smali generated like the module above, edits in `hooks.pl`): current type from `ril.simslottype2`, switch accepted when the modem already uses the requested state. Switching slot 2 from the UI is not implemented. See `docs/ims-esim.md` |
| `system_ext/Physical SIM toggle (Qualcomm path)` | enabled | Rebuilds `qti-telephony-common.jar` so `QtiSubscriptionManagerService.setUiccApplicationsEnabled` always takes the AOSP path instead of the Qualcomm UICC provisioner, absent on Exynos |
| `system_ext/No Qualcomm servicetracker` | enabled | Rebuilds `miui-services.jar` with `ServicetrackerQcom.isLowRamDevice` forced to true, so ActivityManager stops reporting to the Qualcomm servicetracker HAL, absent on Exynos (about 5 SELinux denials per second before); `ro.config.low_ram` is untouched |
| `system_ext/Game Turbo Wi-Fi low latency` | enabled | Rebuilds `miui-wifi-service.jar` so the Game Turbo Wi-Fi low latency request (competition mode, level 4 at game start, 1 at exit) forces the Android low latency mode of `WifiLockManager` (Wi-Fi HAL latency LOW, power save off) instead of the Qualcomm supplicant `SET_LATENCY_LEVEL`, which the AOSP supplicant refuses; removes the prebuilt odex/vdex |
| `system_ext/Sunlight mode outdoor contrast` | enabled | Rebuilds `miui-services.jar` (after `No Qualcomm servicetracker`) so `DisplayPowerControllerImpl.notifySunlightStateChange` also sends `SCREEN_SUNLIGHT` (8) to the DisplayFeature HAL, which turns on the Samsung mDNIe outdoor table (`lux` 40000) while the HyperOS sunlight mode is active |
| `system_ext/No Xiaomi iorapd` | enabled | Removes the Xiaomi `iorapd` (launch preread) and its `init.launch_boost.rc`: it needs the Xiaomi `/dev/iorap_dev` driver and restarted every ~5 s with `flags_health_check`. See `docs/battery-20261203.md` |
| `system_ext/SurfaceFlinger privacy mode cache` | enabled | One-instruction patch of `libmisurfaceflinger.so` (SHA-256 checked): `setPrivacyMode` caches the mode when the Xiaomi `IMiHwcExtension` is missing, instead of logging two lines on every composition. See `docs/battery-20261203.md` |

The `vendor/64-bit only ABI` and `odm/64-bit only ABI` modules (priority 15, both targets,
`SIGN=false`) adjust the app ABI, zygote64 and dex2oat64, without removing ARM32 drivers.
Details in [ABI and APEX](../docs/abi64-apex.md).

The `system/Temporary debugging` module (priority 15, `SIGN=false`) sets `ro.debuggable=0` and
`ro.adb.secure=0` in `system/system/build.prop`, allowing ADB without authentication. It was
**disabled on 29/11/2026** for the public beta (ADB asks for authorization again); enable it only
for diagnostics builds. The USB part was split on the same day into
`system/USB composition on the Samsung vendor` (Samsung vendor base only): it installs
`system/etc/init/hyos-adb-debug.rc`, which forces `persist.sys.usb.config=adb` after the
persistent properties are loaded. The stock `mtp,conn_gadget` composition requires
`/system/bin/ss_conn_daemon2`, missing from the HyperOS base, and FunctionFS without descriptors
made the whole gadget fail with `-19`. The RC is needed because the value persisted in DATA
wins over the vendor default. The LineageOS vendor drives USB through its own gadget HAL and
does not need it.

The `system/Failures to recovery` module (priority 1000, y2s/y2slte, `SIGN=false`; it was
"Failures to fastboot" from 19/11 to 26/11/2026) sends to recovery (`reboot,recovery`) the
`reboot_on_failure` options and the `critical` targets (`target=recovery`) of the RC files
present in the port partitions, preserving the reasons. It does not change `shutdown critical`
or normal reboot commands. It installs the marker `system/system/etc/hyos990/fatal-reboot-target`
(content `recovery`); package reads it to set `androidboot.init_fatal_reboot_target=recovery`
and `androidboot.init_fatal_panic=false` in boot.img. Disable with `ENABLED=false` and redo from
patches to package. It does not reach RCs inside compressed APEXes, reboots hardcoded in
binaries, kernel panics or bootloader decisions. It is not a guarantee of redirecting every
possible failure. Not validated on the device.

`system/Persistent logs on cache` (910, y2s/y2slte) prepares `/cache` as a real directory at the
SAR root, replacing only the link to `/data/cache`. The content of the link target is
preserved. It installs no service or init trigger: the periodic and pre-reboot collection is
implemented by the kernel. See `docs/kernel-logs-cache.md`.

`system/Boot timer` (920, y2s/y2slte) installs the rule that confirms sys.boot_completed to the
kernel timer and adds genfscon proc_panic for /proc/hyos_boot_watchdog, without creating
generic permissions. The countdown is started by the kernel before /init and expires at 300
seconds; it is not armed by the module. The rule must be in the installed system image to
cancel the timer after a normal boot; see docs/boot-timer.md.

`vendor/Restore TEEGRIS waits` (30, y2s/y2slte) turns the comments left by the earlier diagnosis
back into the exact stock waits for vendor.tzdaemon/tzts_daemon=Ready. It requires one
occurrence of each wait and validates the order between services, properties and
`/proc/iccc_ready` in both Samsung RC files. It does not by itself show that the TEE or
VaultKeeper work. Test: `bash tests/test_teegris_wait.sh`.

`vendor/ueventd configuration` (25, y2s/y2slte) copies the original file at the vendor root to
`etc/ueventd.rc`, mode 0644, keeping the original and its rules unedited, as the user asked. It
provides the path imported by HyperOS. Local test: `bash tests/test_vendor_ueventd.sh`.
