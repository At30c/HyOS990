# SELinux sweep and data-app permissions (30/11/2026)

Request: the SELinux problems kept coming back (the last one was the update_engine
`merge_stats` denial), so the user asked for a deep sweep that fixes every conflicting denial at
once, together with the sound recorder that could not record.

## Method

- Capture of one full boot plus normal use on 0.2.2 (slot `_a`, enforcing):
  `out/diagnostics/selinux-sweep-20261130/` (`dmesg.txt`, `logcat-all.txt`, `getprop -Z`).
- 1117 `avc: denied` lines, 207 unique (source, target, class, permission, object) tuples
  (`avc-detail.txt`).
- Every property denial was mapped to its property name (`libc: Access denied finding property`
  plus the pid of the reader) and to its current value (`denied-prop-values.txt`): an unset
  property is read as its default, so the denial changes nothing.
- Every property type in a denial was checked for properties that are actually set
  (`getprop -Z`).
- Service denials were checked against the services that are actually registered.
- The new rules were compiled on the device with the system `secilc`, using the same inputs
  as init (plat, mapping 202604, genfs 202604, system_ext, product, plat_pub_versioned,
  vendor and odm). The policy compiled, and it was loaded live.

  Loading a policy by hand drops the rules that KernelSU injects at runtime, so `su` stops
  working until the next reboot. Do not repeat this with root still needed.

## Result: what was a real conflict

| Denial | Object that exists | Fix |
| --- | --- | --- |
| `radio -> vendor_radio_prop` (38) | `ro.vendor.multisim.simslotcount=2`, `ro.vendor.radio.*` | read grant |
| `system_server`, apps, `bootanim -> vendor_hwc_prop` | `vendor.hwc.display.w/h`, `vendor.hwc.exynos.vsync_mode` | read grant |
| `zygote`, `platform_app_36`, `radio -> vendor_displayfeature_prop` | 20 display feature properties | read grant |
| `zygote -> vendor_fp_prop` | FOD properties | read grant |
| `audioserver -> hyos_perf_service` | `IUniperf/default` (our perf HAL) | find and binder call |
| `system_app`, `platform_app`, `system_server -> sysfs_battery` | `/sys/class/power_supply` | read grant |
| `vendor_init -> zram_device setattr` | `chown`/`chmod /dev/block/zram0` in `init.exynos990.rc` | setattr grant |
| `vendor_init`, `gpsd`, `hal_bluetooth_default`, `hal_sensors_default -> default_prop` | 150 HyperOS properties without a context | read grant |
| `system_server`/`netd -> wifi_hal_prop`, `system_app -> keyguard_config_prop`/`qemu_hw_prop`/`incremental_prop`, `audioserver -> bootanim_system_prop` | properties with a value | read grant |
| `zygote -> sysfs "family"` (76 per boot) | `/sys/devices/soc0/*` | new type `hyos_sysfs_soc` (genfscon), readable by every domain |
| `update_engine`, `uncrypt`, `fsck`, `misight`, `hypsys_ssi -> tmpfs` (`update_engine_log`, `recovery`, `rescue`, `misight`, `system_archives`) | Xiaomi `/mnt/rescue` | see below |
| `update_engine -> unlabeled merge_stats` | file left by a manual test on 29/11 | `restorecon` on the device; not a ROM problem |

Modules:

- `platforms/exynos990/port/vendor/HyperOS SELinux access on LineageOS` (`rules.cil`, priority 910).
- `platforms/exynos990/port/vendor/Xiaomi rescue partition on prism` (priority 911).

### `/mnt/rescue`

On nezha, `/mnt/rescue` is a partition (`/dev/block/bootdevice/by-name/rescue`, ext4). The
vendor mounts it in `on fs`, and the system rc files fill it: `update_engine_log`, `recovery`,
`misight`, `mqsas`, `system_archives`, `system_optimize` and `pwlog`. The S20+ has no such
partition, so the directory stayed on tmpfs with the `tmpfs` label.

The module uses the Samsung `prism` partition instead (about 1 GB, CSC data used only by One
UI; the user decided on 30/11 to use it, since ShitBootloader no longer keeps a boot slot
there). It was first written as a bind of `/cache/rescue` and was replaced before any release;
`optics` (20 to 30 MB) was too small.

- Right after `mount_all --early`, `init.exynos990.rc` runs `/vendor/bin/hyos_rescue.sh` in its
  own domain `hyos_rescue`.
- When the ext4 label at superblock offset 1144 is not `hyos_rescue`, the script formats
  `prism` once with `/system/bin/mke2fs -L hyos_rescue`, which runs in the platform `e2fs`
  domain. This erases the Samsung CSC content; flashing the stock firmware restores it. The type transition names the platform type `e2fs` itself: its versioned `e2fs_202604` is an attribute, and a `typetransition` result must be a type (caught by an on-device `secilc` compile on 30/11).
- init then mounts `prism` on `/mnt/rescue` and restorecons it. If the mount fails,
  `/mnt/rescue` stays the tmpfs directory, as before.

It also adds the nezha file contexts (`cache_file`, `mqsas_data_file`, `data_log_misight_file` and
`update_engine_log_data_file`).

## Not port conflicts (left alone)

- **Unset properties:** 96 names, among them `vendor.video.jpegopt.enable`,
  `vendor.display.enable_optimal_refresh_rate`, `ro.csc.countryiso_code` and
  `persist.vendor.audio.*`. The readers get the default value; nezha does not set most of them
  either, because they are Qualcomm or MTK names.
- **Absent services:** Qualcomm (`vendor.qti.*`, `IQtiRadio*`, `IImsRadio`, `IDisplayConfig`)
  and Xiaomi services that have no implementation on Exynos (`IMiSys*`, `IVideoService`,
  `IBGService`, `IMiPowerHal`, `IFbo`, `ISwap`, `IMiNet`, `IMiHwcExtension`). The lookup fails
  either way.
- **Platform-only rules:** these come unchanged from the nezha system policy, so they are
  denied there too. Examples: `mcd_data_file` searches,
  `hyperos_cust_feature_resolve_service`, `shared_relro`/`isolated_app` lookups,
  `usap_pool` getopt, `apk_data_file` ioctl and `hypsys_ssi sys_ptrace`.
- **Writes to unused Qualcomm properties:**
  - `system_server` writing `persist.vendor.wlan.*` and `vendor.miui.wifi.p2phc`;
  - `bluetooth` writing `persist.vendor.qcom.bluetooth.*`.
- **Kernel-domain accesses during snapuserd and first stage**, after an OTA.
- **My own `adb shell` calls:** `shell -> snapshotctl_exec`.
- **A Qualcomm rc in product:** `init -> vendor_sys_qti_display_exec`
  (`init.qti.display.sh`).

## Signature permissions of the data-app apps (sound recorder)

**Symptom.** The recorder failed with:

```
AIRecorder: permission: android.permission.CAPTURE_AUDIO_OUTPUT, not granted yet!
startRecording fail, code is -3
```

**Cause.** The apps in `product/data-app` are installed to `/data/app`, so they are not system
apps, even though they carry the platform signature. Since Android 15,
`AppIdPermissionPolicy.shouldGrantPermissionBySignature` (flag
`signature_permission_allowlist_enabled`) grants a signature permission to such an app only
in one of two cases:

- the app is in a `<signature-permissions>` allowlist;
- the HyperOS hook `AccessCheckingServiceStub.isExceptionsForPackage` returns true for it.

The hook goes through `AccessCheckingServiceImpl` and `CloudExceptionsManager` in
miui-services, which read the Xiaomi cloud setting `CloudExceptionsConfig`. That setting never
reaches this device, so 21 apps logged `Signature permission ... not in signature permission
allowlist`. Among them are the sound recorder, the screen recorder, the clock, notes, gallery,
video and music.

**Fix.** The module `port/product/Signature permission allowlist` scans the platform-signed
APKs of `product/data-app` at build time. The platform certificate is the one of
`framework-res.apk`. For each of the 25 apps it writes a `<signature-permissions>` block with
every permission name found in the string pool of the binary manifest. The output file is
`product/etc/permissions/signature-permissions-hyos-data-app.xml`.

**Live validation.** The file was bind-mounted over `/product/etc/permissions` and zygote was
restarted. After that the recorder had `CAPTURE_AUDIO_OUTPUT: granted=true` and
`MODIFY_PHONE_STATE: granted=true`. A recording test is pending.

## Other fixes of the same session

### Physical SIM re-enabled after a reboot

The toggle itself works. The LineageOS AIDL radio HAL accepts `ENABLE_UICC_APPLICATIONS
false`, and the subscription database keeps `uicc_applications_enabled=0` across the reboot
(log `out/diagnostics/live-20261130/boot3.txt`: `GET_UICC_APPLICATIONS_ENABLEMENT false` at
boot).

About 6 s later, `miui.telephony.DefaultSimManager.onInitDefaultSlot()` (in
`miui-telephony-common.jar`, system_ext) sees a single available subscription: the eSIM of
slot 2 only gets its slot index a few seconds later. Because that only subscription is
deactivated, the method runs `DefaultSimManager$3`, which logs `single sim card,and the card
is deactivated,so activate this card` and calls
`IccCardActivateHelper.setIccCardActivate(slot, true)`.

The module `port/system_ext/Keep a disabled SIM disabled` (priority 41) makes
`DefaultSimManager$3.run()` wait up to 30 s, polling every 2 s. If a second subscription
appears in that time, it does nothing. With a single SIM (no eSIM), the Xiaomi behavior is
kept.

A framework restart with the jar bind-mounted showed no regression, and the SIM stayed
disabled. In that restart the eSIM was already listed, so the delayed path itself still needs
a real reboot with the new image.

### Pinterest freezes: libgui generation number

**Cause.**

- `MediaCodec::connectToSurface` calls `Surface::setGenerationNumber(N)`, then disconnects and
  reconnects the surface with its listener.
- The HyperOS `Surface::disconnect` (`system/lib64/libgui.so`, store
  `str wzr, [x19, #1008]` at 0x13d1b8) resets the cached generation of the Surface to 0. The
  BufferQueue keeps N.
- `ACodec::handleSetSurface` then calls `Surface::attachBuffer`, which stamps every buffer
  with 0. That gives `generation number mismatch [buffer 0] [queue N]` and `ACodec: failed to
  attach buffer ... (-22)`.
- ExoPlayer then releases and recreates the OMX decoder while the main thread waits in
  `TextureView.onSurfaceTextureDestroyed`, which is the ~2.5 s freeze. Codec2 decoders handle
  the generation themselves, so only the OMX decoders (the only hardware video decoders of
  the LineageOS vendor) are hit.

**Fix.** The module `platforms/exynos990/port/system/Surface generation after disconnect` turns that store into a
`nop`. It only applies to the exact HyperOS library, checked by SHA-256 and by the bytes at
both offsets.

**Live validation** (bind mount plus zygote restart): 0 attach failures with 61 uses of
`OMX.Exynos.hevc.dec`, and the user confirmed that Pinterest no longer freezes.

**Separate finding, not changed.** Pinterest also decodes AV1 with the software
`c2.android.av1-dav1d`. The LineageOS vendor has no performance measurements for the
`c2.android.*` codecs.

### Microphone

The sound recorder and a WhatsApp video recorded on 30/11 at 05:30 sounded harsh: the energy
sat at 1 to 8 kHz, and the left and right channels were poorly correlated. After the next
reboot the user reported that the microphone works well, so the investigation was dropped at
their request. Both recordings used the `camcorder-mic` / `recording-mic` routes, which go
through `media-dualmic` (VTS DMIC, 24-bit serial interface to WDMA4), with identical gains.
