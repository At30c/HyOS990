# Instructions for Claude — HyOS990

Bluetooth A2DP dropped 15 s after playback started. The HyperOS stack's `ack_stream_started`
only cancels the start timer on the AIDL branch. The `system/Bluetooth APEX patches` module (formerly `system/A2DP timer in HIDL HAL`) fixes
the HIDL branch in the `com.android.bt` APEX. The user confirmed the connection no longer drops.
The 1 to 2 s cuts every 30 s came from the kernel log collector (`hyos-cachelog`). Patch `0014`
limits the periodic copies to the period before the boot is confirmed. Device validation is
pending. See `docs/bluetooth-a2dp.md`.

Our own kernel (CIP 4.19.325-cip137) **boots HyperOS** since 22/11/2026 (build #15, SELinux
enforcing, KernelSU-Next with root). `hyos990-cip` series: `0009` (Clang 14 and
`hyos990.config`), `0011` (Android 17 requirements and diagnostics), `0012`–`0019` (fixes from
the eleven test boots: volatile `fvmap`, secure camera disabled, genpd domain hold, `blkio`
cgroup, ExtremeKRNL SELinux, `tzdev` without the version check and a double decrement in F2FS).
After the boot: `0020` (ExtremeROM brightness ×100, which the SehLights bridge expects), `0021`
(`sec_ts` with AOT/FOD from StockMod, after a report of AOD turning on by itself) and `0022` (log
collector without the DATA copy, which caused a direct kernel panic, as reported by the user);
not tested. The test boot comes from `scripts/cip_boot_test.sh` in `out/kernel/cip-teste/y2slte/`
(with `--zip`, also the ZIP `HyOS990_kernel_cip_<device>_<date>.zip` for TWRP; #18 packaged on
23/11); the build default is still ExtremeKRNL (ZIP redone on 22/11, same Image #19). See
`docs/kernel-cip.md`.

On 26/11 phase 2 of the LineageOS 24.0 base (`docs/lineage-base.md`) landed: `scripts/lineage_vendor.sh`
extracts the pinned official y2s vendor and `build.sh --vendor-base lineage` assembles it in
`out/port/<device>-lineage` (modules filter with `VENDOR_BASES=`); default since 29/11 (was Samsung); phase 3
(module triage), 4 and 5 (packaging into out/package/<device>-lineage) followed the same day. On 27/11 it **booted on the device** after five fixes (genfs SELinux conflict, tethering APEX, legacy gralloc in the HyperOS libui plus `/dev/ion` label/rule, media profiles link, brightness curve for the HWC3 display ID) and an ODM property move; details in AGENTS. Next: AIDL graphics on this vendor and restoring the samsung-only features.

On 27/11 the LineageOS base gained (not tested on the device): `system/EAS schedtune groups` (the
HyperOS init.rc no longer creates `/dev/stune/top-app` etc., so no app got the EMS boost), the
Xiaomi Millet freezer framework in the LineageOS kernel (patch `0013`, netlink 29, modules
`product`/`system_ext` `Millet on Exynos`, `docs/millet-exynos.md`), the `IMiCharge` HAL
(battery protection → Samsung `batt_full_capacity`, `docs/micharge-aidl.md`), the
`IDisplayFeature` HAL (color scheme, reading mode, monochrome → mDNIe,
`docs/displayfeature-aidl.md`), `vendor/Memory extension on LineageOS` and thermal scenes in
`hyperos_perf` (patch `0014`, `docs/hyperos-perf/mapping.md`). Installed and tested on 27/11: Greeze freezes and thaws through millet, the stune groups exist, reading mode, black and white and warm/cool work after HAL fixes, and the battery protection caps `batt_full_capacity` at 80 after moving `persist.vendor.smartchg` to `product/Xiaomi battery protection` and fixing the parcel string terminator (fixes tested live, images being rebuilt).

On 28/11 the user reported that reverse wireless charging and 120 Hz do not work. Reverse charging: the HyperOS
tile switches it with `IMiCharge.setWirelessChargingEnabled`/`getWirelessChargingStatus`, which the HAL
treated as Qi RX; both now use the Samsung `wc_tx_en` (`docs/micharge-aidl.md`; validated on 29/11: earbuds charged until the receiver's over-temperature stop). On 29/11,
`scripts/device_check.sh` (read-only ADB health report in `out/device-check/`, diffed between
runs, HAL lists per vendor base; README) found the 120 Hz cause. system_server could not read
`ro.vendor.fps.switch.default` (`vendor_default_prop`), so at boot it sent SurfaceFlinger
`enableSmartDfps`, which pins the mode through the "MisfDebugEnhance" override. The new module
`vendor/Display feature properties on LineageOS` uses the donor's `vendor_displayfeature_prop`.
Live, clearing the override gave 1080x2400 at 120 Hz. Not tested after the rebuild
(`docs/refresh-rate-120hz.md`). The driver accepts `wc_tx_en` 1/0 as root. On 29/11 the VABC payload passed signature and snapshot creation, but gsid refused the COW images because `/data` was not on device-mapper; the LineageOS base now keeps its official FBE + metadata encryption (`vendor/Disable encryption` is samsung-only), not built or tested, needs a data format. Since 29/11 private release keys (`scripts/release_keys.sh`, `~/.hyos990-keys`) replace the public AOSP test keys for platform, OTA and AVB signing when present; a build from base and a Format Data install are pending. On 29/11 the OrangeFox recovery (own repo) started decrypting the LineageOS FBE + metadata encryption, PIN-protected CE storage included, with the TEEGRIS keymaster and a HIDL gatekeeper built here from the LineageOS backend (`scripts/gatekeeper_build.sh`). On 29/11 the first full virtual A/B OTA (VABC) was applied with update_engine_client, booted slot `_b` through snapuserd and merged. Incremental A/B OTAs (`ota_payload.sh --base`, `incrementals` in the manifest, offered by the Updater as IncrementRom) passed an end-to-end test on 29/11 (119 MB 0.2.1 → 0.2.2 test build, applied, merged; `docs/ota-updater.md`). OTA payload generation started on 29/11: rhythmcache/payload_packer patched (group, legacy VAB, signing, ZERO
(sparse) blocks), `scripts/payload_packer.sh` and `scripts/ota_payload.sh`, and the `system/OTA payload certificate` module for
`otacerts.zip`; tool not built yet (`docs/virtual-ab.md`).

The LineageOS 24.0 vendor (repository `At30c/HyOS_LineVendor`, to be deleted at the user's
request; GitHub Actions) already syncs the whole source (102 GB) and restores the ccache, but the
free runner (16 GB of RAM, ~118 GB usable) dies in the Soong analysis and only 16 GB remain for
building. Path under test: building isolated modules (HALs). Soong analyzes only the group's
closure, through a patch in the finder (`HYOS_PERMITIDOS`) and a loop that adds whatever is
missing. First group: lights (919 modules, 331 directories). The reduced analysis already
finishes on the runner (4.7 GB peak, against more than 14.4 GB for the whole tree) and, in run
45104826206, the lights HAL (`android.hardware.light-service.samsung`) built in 3 min 23 s
(artifact `vendor-32`). On 23/11/2026 the user **archived the LineageOS vendor** for lack of
resources: the full vendor would need days of runs on the free runner or paid runners. Nothing
was integrated into the port; the repository and the reduced path stay as they are, for an
eventual resumption. See `AGENTS.md`.
On 24/11 the `HyOS_LineVendor` repository no longer exists. The LineageOS Samsung lights HAL
(AIDL V2, `hardware/samsung` `aidl/light`) is now built locally by `scripts/lights_build.sh`
(pinned sources, NDK, VNDK v30, brightness divisor 100 for ExtremeKRNL) and installed by
the `lights/` part of `vendor/LineageOS` in place of the Samsung light service. The SehLights bridge falls back
to `ILights` without the Samsung extension. The official LineageOS 24.0 y2s vendor has no lights HAL
and no Codec2. On 24/11 the Exynos OpenMAX libraries are also built from the LineageOS
tree (`scripts/omx_build.sh`, ARM32, Android.bp evaluated by `scripts/soong_eval.pl`) and
replace the Samsung ones (`omx/` part), and the Samsung software Codec2 is disabled as on
LineageOS (APE/QCELP/WMA/WMV and Dolby AC-4/E-AC-3 decoders lost). Not tested on the device.
See `docs/lights-lineage.md` and `docs/omx-codec2-lineage.md`.
Patch `0010` creates Xiaomi's `thermal_message` (case and ambient temperatures read from the
Samsung `battery` and `ac` zones); validated live with the CIP kernel.

The eSIM disappeared on 22/11 because the modem restored an old NV (`MD5 mismatch`,
`Nv restored` in `/mnt/vendor/efs/nv.log`) and slot 2 went back to the physical tray
(`ril.simslottype2=0`). It was switched back live with `modules/exynos990/sehradio_raw` (Samsung
OEM command `15 14 00 06 01` + `21`/`10`/`20`). Voice came back; data is pending. The
`vendor/eSIM on slot 2` module (`hyos_esim` service, its own SELinux domain) redoes the switch at
boot when tray 2 is empty; device validation pending. On 23/11, the `product/Xiaomi eSIM LPA`
module brought `MIUIEsimLPA` from the global ROM (blobs of `blobs/nezha_global` since 29/12/2026, before `scripts/lpa_global.sh`), to manage the profiles
from Settings. On 23/11 it was tested live: the LPA only works with
`ro.vendor.miui.support_esim=true` (without it HyperOS's telephony declares there is no eSIM) and
with `Settings.Secure is_enable_esim_for_user=1` (the Xiaomi "enable eSIM" switch); with both set
live, it read the TIM profile on slot 2 through telephony's logical channel. Made permanent on 24/11 (`vendor/eSIM on slot 2`
props.txt); the setting is left to the SIM screen switch. See `docs/ims-esim.md`. On 24/11 the physical SIM could not be disabled (the toggle needs IRadio
1.5, the Samsung RIL is 1.4): the `system/Physical SIM toggle` and
`system_ext/Physical SIM toggle (Qualcomm path)` modules power the card down/up with
`setSimCardPower` and keep it visible as disabled; validated live, reboot persistence pending.

OTA through the HyperOS Updater (started on 22/11): `services.jar` now refuses to update a system
app signed with the project key with an APK without that key (protection of the modified Updater
against the Xiaomi store); not tested on the device. The props `ro.hyos.device`,
`ro.hyos.model`, `ro.hyos.version` and `ro.hyos.timestamp` identify the actual device and ROM
(`system/ROM identification` module, `configs/version.conf`, stamped by the `images` stage). On
23/11, the `product/ROM updater` module started querying the manifest in `ro.hyos.ota.manifest`,
downloading the ZIP in parts through a local proxy, installing through TWRP and neutralizing the
Xiaomi servers. `scripts/ota_publish.sh` generates the parts and the manifest and uploads them to a
release. Since 29/11 the Updater uses its own A/B client (update_engine) for builds whose manifest entry has `payload` (A/B OTA ZIP from `ota_payload.sh`, sent as IncrementRom); validated end to end the same day with a local test release (download, MD5, applyPayload, reboot to the other slot, merge). The releases live in the public repository `At30c/HyOS990-OTA`. Nothing was tested on
the device. See `docs/ota-updater.md`.
On 23/11 the feasibility of virtual A/B for OTA without TWRP was checked (read-only):
`update_engine` does not require `boot_a`/`boot_b`; missing are `kexec` in the kernel, slots in
`super`, a boot HAL and `snapuserd` in the first stage. See `docs/virtual-ab.md`. Done on 23/11:
`CONFIG_KEXEC` (patch `0015` of the ExtremeKRNL series) and `ro.vendor.build.ab_ota_partitions`
with only dynamic partitions (`mi_ext/OTA A-B partitions` module); not tested. On 24/11 virtual A/B
was implemented with the HyperOS A/B props (compressed; the boot ramdisk takes the HyperOS first-stage init and snapuserd): the kernel picks the slot from misc (ExtremeKRNL
patch `0017`, only with `hyos.ab=1`), the AOSP boot control HAL is built from source
(`scripts/bootctl_build.sh`, installed by the `bootctl/` part of `vendor/LineageOS`), `vendor/Virtual A-B` adds slotselect (without AVB flags) and the
props, and the packager builds the `_a` layout. Not tested; OTA payloads pending.
First A/B test (24/11): no boot. The HyperOS first-stage init aborted for lack of the empty mount
points of its ramdisk (fixed), and S-Boot ignores the boot.img command line, so `hyos.ab=1` (and
the `androidboot.init_fatal_*` arguments) never reach the kernel; patch `0020` enables the slot
selection through `/hyos990.ab` in the ramdisk. Logs in `out/logs/vab-noboot-20261124/`.
After patching the mi_product AVB flags of the Xiaomi first-stage init and allowing the Samsung
`hal_bootctl_default` to read the Android 17 slot properties, **virtual A/B booted on 24/11**
(slot `_a`, `system_a`... mounted, boot HAL running, libsnapshot state created). OTA payloads and
an update test are pending.

The `product/Panel density` module replaces nezha's density 480 with 588 on the 1440 px panel.
That way the system and the Xiaomi apps, which autodensity scales by multiplying on top of
`ro.sf.lcd_density`, end up the same size (about 392 dp).

The donor's main Atmos uses Qualcomm GEF/PAL. The games plugin contains local PCM processing and
is the first candidate for an isolated ARM64 test with DMS. See `docs/dolby-atmos-hyperos.md`.

The `vendor/HyperOS Dolby control` module makes the MiSound sound effects control the Samsung
DAX3 through an effect wrapper (parameter translation, state across instances, its own
equalizer, neutral misoundfx and Dolby without the offload proxy). It worked live. Since 0.2.8 (04/12/2026) the wrapper saves the Dolby state in
`/data/vendor/hyos_dolby/state` (own SELinux type), so Dolby Atmos stays on after a reboot (tested on the device).

MiSound with our own effects (22/12/2026, `docs/misound.md`): with `soundfx.type=mi` the MiSound app sends its 10-band
equalizer to the misoundfx effect (`setLevel`, floats as text), not to the audio HAL. `vendor/MiSound effect` replaces the neutral
misoundfx with our library (equalizer, pre-gain, limiter, state in `/data/vendor/hyos_dolby/misound`); the host test passes and
`scripts/misound_test_kit.sh` tries it on a phone without an image. Phase 3 (same day) added the scenario, speaker super effect,
virtual surround (mid/side widener), hearing test compensation per ear and SoundID. Not tested on a device.

The isolated HDR10+ probe logs the LUT write in MCD L5. It was checked with `git apply --check`
and still has to run on the device.

In the HDR retest, the Exynos Composer ran the HDR10+ to LUT conversion 100 times, with zero
calls in the HDR10 control. Confirming the write in MCD L5 is still missing. The device stayed
up.

The reboot in the HDR test was a kernel panic in the context of `cat`. The DECON dump is the main
suspect and was removed from the procedure.

HDR10 and HDR10+ were played with the Exynos HEVC decoder and reached SurfaceFlinger in
BT.2020/PQ. The HWC announces both and reports `dv=false`. Confirming that the dynamic metadata is
applied on the panel is still missing. The DECON dump does not include the MCD LUT, and the USB
connection dropped during collection. The retest uses identical gray bands in both formats, after
verifying that the original HDR10+ clip contained black frames. See `docs/aidl-graphics.md`.

The dynamic island uses SystemUI's `cut_out_center_y` as the vertical center of the camera. Since
25/11 the calibration uses 16.33 dp and a cutout recomputed for 588 dpi (the 20 dp of the Samsung
`PUNCHHOLE_VI` were for 480 dpi and put the island ~13 px low), and `product/Samsung dynamic
island` is back with the Xiaomi tablet (`_pad`) set for the compact island (28 dp outline with
matching content; the old 26 dp outline-only RRO broke the battery percentage). Not tested. The bar uses 31 dp (114 px at 588 dpi, chosen by the user on 25/11) with paddings 8.19/4.31 dp (26/11: the 480 dpi conversion cut the clock).

The Product calibration declares `config_biometric_sensors` `0:2:15`. Without it, AuthService
did not register the Samsung HIDL fingerprint and the option disappeared. Live, the sensor
started registering. The FOD interface (props `persist.vendor.sys.fp.fod.*`) is still pending.
The `vendor/Samsung fingerprint on HyperOS` module declares `persist.vendor.sys.fp.vendor`, which
Xiaomi's hardware check requires. Live, the enrollment option appeared. The same module declares
the FOD (`ro.hardware.fp.fod` and position 627,2388 with 186 px, center of the Samsung
`SemUdfpsHelper`), so the sensor is not treated as a rear one. It also disables the Xiaomi
SurfaceFlinger FOD dimming (`ro.vendor.mi_sf.disable_mifod_flag=true`). Enrollment still times
out without detecting the finger; delivering the touch in the reader area to the Samsung HAL is
missing. Investigation resumed on 20/11: `/efs` did not exist at the system root, so the factory
calibration in `/efs/biometrics` (`sec_efs` partition) was inaccessible. The
`system/Samsung EFS mount point` module creates the directory; validation pending. On 21/11,
enrollment started accepting samples (`rem=94`, `rem=88`). Error 48 was a race between the
bridge's `sehRequest(22,2)` (which aborts the HAL wait) and the `Finger Down` interrupt; the
bridge now delays the 22,2 by 80 ms, and enrollment completed. The dimming disappears with
`ro.hardware.fp.fod.c`, already in the vendor module (validated live through the equivalent
`ro.vendor.localhbm.enable` branch). The touch notice and the TSP FOD commands now live in
`services.jar` (`HyosFodTouch`, SehLights module). Device validation pending. State, discarded
approaches and tools (`FodTouch` bridge) in `docs/ultrasonic-fingerprint.md`.

The `vendor/Samsung performance boost` module releases in the HYPER-HAL the Power HAL hints,
refused because of a NUL in the name read from `/proc/self/cmdline`. It also gives a minimum GPU
on touch and on app launch and restores the HyPer permissions of the Samsung `init.rc`. The live
validation took the GPU off 156 MHz.

The `product/Resolution switch` module declares `screen_resolution_supported` 1440/1080 in
`nezha.xml`. Live, WindowManager recognized the switch and the distinct physical modes. Testing
the option in Settings is still missing. On 29/11 the module also sets `persist.sys.miui_default_resolution=1440x3200`: without it, at FHD+ the HyperOS FOD code scaled the 1440 fingerprint position by the current mode and drew the circle below the screen (validated live after a reboot: circle and unlock work; rebuild pending). The calibration converts to dp (base 480) the status bar
dimensions that the Xiaomi overlays carry in px. On FHD+ the clock is no longer cut off (108 px
bar).

The test with the screen on confirmed the scale of 100 applied by the driver: 8429 in SehLights
became 842900 and was rejected. The bridge now sends 0..486 to respect the internal limit of
48600. Validation on the next boot.

On 19/11/2026, the Samsung curve was active on the device and the SehLights HAL received the raw
levels, but returned a Binder error on the write path. The remaining test is correlating a
brightness change with the screen on and the driver log. Collection in
`out/diagnostics/brilho.9t8rMs/`.

The calibration keeps the HyperOS status bar height (144 px on the donor) and keeps the Samsung
cutout. The look needs to be validated with the next Product.

The vendor fstab now carries nezha's `mi_ext` overlays (without the `pangu` layers). Without
them, `hyperos.rustruntime.v5` was missing and GetApps could not update the launcher. Validation
pending.

The module that standardized the Nezha identity per partition was removed. The five ODM fields
come from its own HyperOS build.prop.

The Samsung ODM remains the base of the files. `etc/build.prop` starts from the HyperOS ODM and is
filtered before the ABI and identification modules. System and Product also drop Qualcomm
properties. See `docs/odm-nezha-y2s.md`.

`FingerprintService` goes back to using the AIDL list returned by ServiceManager, without adding
the missing virtual instance.

The HIDL audio service includes the attempt to register the Exynos 3.0 offload. The ARM32 build
and the isolated install passed.

The System module cleans the Qualcomm declarations from the VINTF. The analysis of the Exynos A2DP
registration and of the AVCs is in `docs/battery-audio-20261118.md`.

`product/Debloat` removes `MIUIFindDeviceCN`. The analysis of the audio timeout and of the libc
control messages is in `docs/battery-audio-20261118.md`.

The builder uses ExtremeKRNL's original KernelSU-Next `a54e4fa`. The UAPI 6 diagnostics below
refer to the previous build.

The old Manager warning compares the kernel's UAPI 6 with the app's UAPI 5 (v3.4.2). The official
CI 43999580687 offers a Manager built from UAPI 6 source. APK 33554 was downloaded into
`out/analysis/ksunext-manager.YtEY1F/`. The certificate matches the one the kernel expects and the
native function returns 6. Device validation is still pending.

D2TW uses `aot_enable,0/1` on the command node of the Samsung touch driver. The bridge also writes
`1`/`2` to `/sys/class/sec/tsp/enabled` on every wakefulness change. Without it, touch does not
enter low power and double tap does not wake. Before every screen-off, it sends
`set_low_power_sensitivity,1`. Without it, the chip stopped recognizing most double taps (~3/9
against 10/12 live). See `docs/d2tw-aod-samsung.md` for the checks.

The Product calibration applies the Samsung side margin of 24 dp in `DevicesOverlay.apk`,
keeping the HyperOS vertical paddings. The bar height (31 dp since 25/11, 114 px at 588 dpi) stays in `DevicesAndroidOverlay.apk`.

The builder includes `system_dlkm` in ext4, without `flatten` and `lib`, and `vendor_dlkm` in
EROFS, without `lib`. Both come from HyperOS and go into the fstab and into the list of images to
install.

The vendor A2DP module installs LineageOS 19.1's PCM output and ARM32 HIDL 2.1 provider on both
targets. The preparation uses the catalog's `audio` group and the provider uses the existing HIDL
audio service. See `docs/bluetooth-a2dp.md` for the validation state.

The default and portrait height of the bar went from 32 to 38 dp after a report of a squashed
bar. Cutout and paddings were kept.

The installed Product resolves the bar at 32 dp. The installed A2DP route loads, but the device
is still rejected. The donor declares the Bluetooth Audio AIDL V5 provider, missing from the list
of active services. Graphics still only have instrumentation. No additional functional fix in
this check.

For the pinned KernelSU-Next commit without local tags, the builder reports `v3.4.0-legacy` as the
base tag. The numeric code is still computed by Kbuild.

The packager validates the port state and the EROFS fstab entries before including the ramdisk in
any package with a kernel.

Recovery kernel ZIP in `out/diagnostics/kernel-zip.pAe62G/corrigido/`. The Image is identical to
the one of the ZIP that failed and the ramdisk was fixed to EROFS. The last_kmsg confirms the
failure to mount /product as ext4. Boot still pending.

Composer3 started logging client target slot and present failures. The forced test rejected
frames with WIN_CONFIG -22. The correlation with a toast in normal mode is still pending.

The HyperOS bar got small with the stock heights. The overlay uses 32 dp for the default and
portrait height. Validate on the next boot.

The five vendor and ODM identification values use the HyperOS vendor as the source. The
incremental keys and the three listed bootimage properties were removed from both build.prop
files by the identification module.

The LTE pass uses `-m y2slte -k y -r n -d y` and validates `CONFIG_KSU=y`. From that pass the
builder only uses the DTBO.

The `vendor/Bluetooth A2DP output` module enables the stock media output route. The Qualcomm AVC
has a more specific type in the donor. The permission stays unchanged while the route and the HAL
are validated separately.

The builder exports `headers_install` to `<objects>/usr` before building ExtremeKRNL with
KernelSU-Next. The missing `linux/unistd.h` in that path disabled preinit.

The vendor and ODM build fingerprints now come from the matching files of the extracted HyperOS.
The five product fields follow the Samsung identity.

The HyperOS bar ended up glued to the edges with zero padding. The calibration patch keeps the
SystemUI's original corner margin and uses 5 dp at the top. Validate visually after installing
the new Product.

The `system/Samsung fingerprint feature` module publishes the stock `android.hardware.fingerprint`
declaration. After installing the image, check `pm list features`, `service check fingerprint`
and `dumpsys biometric`.

The `HyosTouchPower` bridge connects the D2TW and AOD settings to the Samsung touch commands. See
`docs/d2tw-aod-samsung.md` for the routes and the validation.

The `vendor/Samsung stock identification` module replicates brand, device, manufacturer, model
and name from the original Samsung vendor to vendor and ODM. The shared SM-G986B base keeps the
original Samsung identity on both targets.

The `ro.miui.product.home` property was empty, leaving the navigation configured for the missing
Launcher3. The Product navigation module selects the Xiaomi launcher and its original overlay.
See `docs/hyperos-navigation.md`.

The `product/Stock display calibration` module applies the Samsung brightness and geometry
resources in three overlays. The isolated build passed. See
`docs/boot-loop-20261117-brightness.md` for the limits of the change.

The inventory of the 84 Product overlays is in `out/analysis/product-overlays.pw89aS/`.
AospFrameworkResOverlay wins on the automatic tables, including the 3500-nit one.
FrameworksResCommon_Sys provides brightness in twelve. See the brightness documentation for the
details.

The user confirmed blur came back. The Product audit confirmed the device still uses the Xiaomi
3500-nit XML, although the installed services.jar matches the port. The local Samsung curve ends
at 800 nits. The AospFrameworkResOverlay RRO provides the float default and the automatic
brightness levels.

The audit of the Xiaomi extension confirmed its own Binder registration in the Qualcomm
executable and decoded the `setPrivacyMode` vector: a single `int64_t` with the new mode. See
`docs/mihwcextension-passblur.md`.

## 17/11/2026 — SehLights bootloop

ART rejected `setLightUnchecked` when starting `MiuiLightsService`. The bridge wrote an integer
to `v0`, which the handler uses as a String tag. The patch now uses its own local, `v6`. Device
validation is still pending. See AGENTS and `docs/boot-loop-20261117-brightness.md`.

## 17/11/2026 — PassBlur depends on the missing Xiaomi AIDL extension

- `out/analysis/blur-live-20261117/` repeats `PassBlur nothing to draw` (192),
  `AidlIntf is null` (192), `retain pending passblur target` (384) and
  `pass blur is NULL/show transparent` (136). The `IMiHwcExtension/default` service does not
  show up in `services.txt`.
- `out/logs/logcat-boot.txt:4628`/`:4754` record `denied { find }` for
  `vendor.xiaomi.hardware.display.mihwcextension.IMiHwcExtension/default`, with
  `tcontext=default_android_service` and `permissive=0`.
- The donor declares that HAL in the Qualcomm Composer manifest, version 2; the matrix accepts
  1-3 and the context is `vendor_hal_hwcextension_xiaomi_service`. The port only copied the V3
  libraries to `system_ext`: there is no service, manifest, context or SELinux type. The Exynos
  Composer only publishes `IComposer/default`.
- The three suspect animation/blur keys are stock (`0`, `disable`) or missing with a fallback
  (`animator_duration_scale`); they were not changed.
- `MiSurfaceFlingerImpl::setPrivacyMode` calls `execMiCommands` with command `1`; the vector has
  not been decoded yet. AIDL V3 hash: `ce8af91aee202e2b3a17c2937288f9d544bead16`.
- The conversion should observe the original calls and tie them to the Exynos Composer state
  (`notifyLayerFlagToHwc`/`hwcExtensionSetFeature` → layer marking and `Composition::CLIENT`),
  without importing the Qualcomm Composer. This hypothesis coexists with the `w27==0` guard
  described below; nothing was fixed.
- Investigation stopped at the user's request: no patch, build, image, package, flash or reboot.
  Full report in `docs/mihwcextension-passblur.md`.

## 17/11/2026 — PassBlur index zero closes the blur chain on one screen

- The dumpsys `out/analysis/blur-live-20261117/surfaceflinger.txt:726` shows
  `MiOutput PassBlur size:2` with `name[0]` = Launcher#2032 and `name[1]` = NotificationShade#109.
  The counter is the `[MiOutputManager+168]` vector, printed by `MiOutputManager::dump`; the
  string @ `0x1450d3` is cross-referenced at `0x616290`, with `x24=0x8E38E38E38E38E39` (inverse of
  9) and stride 2304.
- `checkPassWindowsChange` (@ `0x6163c8`) uses `PassBlur+168` as the index into
  `[MiOutputManager+192]`, confirming that `+192` is the per-PassBlur config.
  `PassBlur::setCurLayerIndex` (@ `0x599f28`) is the only writer of the field and its caller
  (@ `0x6100b0`) passes `N-1`; with two entries, layer 2032 got 0 and NotificationShade got 1.
- `w27` in the `cbz` at `0x615534` comes from `PassBlur+168`. The log
  `PassBlur nothing to draw for ...Launcher#2032` matches `w27==0`, while `0x615580` still treats
  index 0 as a valid case: suspect guard, not fixed.
- Only `AGENTS.md` and `CLAUDE.md` changed; no patch, build, image, package, flash or reboot. It
  remains to decide the fix and, if approved, run `./build.sh y2slte --from base --to images --fast`.

## 17/11/2026 — Brightness fixed with SehLights; global blur confirmed

Live validation closed two brightness failures that were still present: the configuration used
the Xiaomi 1..3500 nits/HBM curve, and the AOSP framework called `ILights.setLightState` on a
Samsung HAL that requires the `vendor.samsung.hardware.light.ISehLights` extension. The new
buildable module `system/Samsung SehLights compatibility` rebuilds the services.jar already
changed by the signature patch, routes only the display to the extension and clamps the raw level
to 0..48600. The other lights keep the AOSP call. Conceptual base/protocol from Salvo Giangreco's
patch in UN1CA/ShitStockModOrSomething, GPL-3.0-or-later, with attribution preserved.

The product module now decodes the stock SM-G986B overlay and generates the real 272-point,
2..800-nit curve. Migration, reapplication, refusal and the isolated jar build passed; hashes and
log are in AGENTS and `docs/boot-loop-20261117-brightness.md`. Global blur was confirmed active
through props, BlurController, Xiaomi calls and `KawaseDualFilterV2`; no redundant prop patch was
created. No image/package/flash/reboot. The user should integrate with
`./build.sh y2slte --from base --to images --fast`.

## 17/11/2026 — Codec2 `mremap` and OMX seccomp coverage

The 281,403-line logcat closes the Samsung Codec2 crash: minijail blocks `mremap`, init gets
SIGSYS and the IComponentStore never registers. The `vendor/Samsung multimedia compatibility`
module now changes only the stock condition `arg3 == 3` to the AOSP form that also accepts
`MREMAP_MAYMOVE`, refusing an unexpected state. OMX is running and registered IOmx/IOmxStore, but
the seccomp extension received the 11 calls still missing that exist in the Samsung stock. The
nonexistent task profiles of the RC are commented out, keeping ioprio; no whole Qualcomm policy or
replacement profile was assumed.

Syntax, the multimedia test, the full port test and isolated application to the real files
passed. See `docs/samsung-codecs.md`, README, port/README and AGENTS. No image/package/flash/reboot;
the fix was not yet integrated into `out`. Command left to the user:
`./build.sh y2slte --from base --to images --fast`.

## 17/11/2026 — Find Device conditions fixed; build left to the user

The installed APK was the new one by hash, but the `StateMachine.run(I)` patch had both conditions
inverted: it preserved exactly FindDeviceState+result 0 and could change other states. compile.sh
now uses `if-eqz v0`/`if-nez p1`, so only FindDevice+0 becomes -1/transitToNext. The real test now
checks the semantics; syntax, build, dependencies, port and the Provision test passed. Collection
in out/logs/finddevice-reincidente-20261117T154034. The first rebuild was interrupted at the
user's request (log 20261117T184412Z.gADsju.log, code 130); the resume from base finished in
out/logs/build/20261117T184557Z.6EPXY4.log, code 0, with the base copied again, 20/20 modules, 3
apps and six EROFS images. system_ext.img was regenerated with the correct conditions;
state/incomplete was removed. No package, flash or reboot; validation on the next boot is pending.

## 17/11/2026 — Return to the account step after the Find Device workaround

The new capture `out/logs/xiaomiaccount-loop-20261117T172141Z/logcat.txt` showed that the
synchronous query to the provider disappeared, but the queue came back from the account step:
`NoAccountOrSkipActivity` → `LoginActivity` → `DefaultActivity` → `FindDeviceSettingsActivity` →
`DefaultActivity` → a new `LoginActivity` in 269 ms. Reading `DefaultActivity$StateMachine.run(I)V`
corrected the semantics: `-1` calls `transitToNext()`, `0` calls `transitToPrevious()`, other codes
call `transitToOthers()`. Since the Find Device result is `0`, the state machine re-entered
`AccountState` and relaunched `XIAOMI_ACCOUNT_WELCOME`. Also, `transitToOthers()` pushes the
current state without consulting `isAvailable(Z)`, which explains why the earlier `isAvailable`
patch was not enough.

The `system_ext/Skip Find Device` module now also edits `run(I)V`: when `mCurrentState` is
`FindDeviceState` and `p1 == 0`, it forces `p1 = -0x1` and branches to `transitToNext()`. The exact
origin of the `resultCode=1000078` seen in the `dumpsys` of the new `LoginActivity` is still
inconclusive, but the branch only depends on the Find Device result `0`.
`tests/test_provision_finddevice.sh` passed with the real APK, including the check of the rebuilt
`run(I)`. Mandatory routine run: `./build.sh y2slte --from base --to images --fast`, log
`out/logs/build/20261117T175550Z.4dDCH7.log`, code 0; `system_ext.img` regenerated and signed,
the other images kept. That build still used the inverted conditions and was superseded by the
resume `20261117T184557Z.6EPXY4.log` described above. No package, flash or reboot. See AGENTS,
README, port/README and `docs/provision-finddevice.md`.

## 17/11/2026 — Provision hang skipped without querying Find Device

MIUIScout in
`out/logs/boot-pos-configuracao-20261117T162314Z/setupwizard-logcat.txt:31037`–`:31050`
identified `Enter APP_SCOUT_HANG state`, `duration=113334ms`, with the `com.android.provision`
main thread stuck in `DefaultActivity$FindDeviceState.getLastSessionUserId(SourceFile:770)` →
`ContentProviderProxy.query` → `StateMachine.getNextAvailableState(SourceFile:1505)`. The query to
`content://com.xiaomi.finddevice.provider/lastSessionUserId` happens at
`DefaultActivity$FindDeviceState.smali:213`, before the normal gates. Since
`getNextAvailableState()` continues when `isAvailable(true)` returns true, the
`system_ext/Skip Find Device` module replaces only that method with `return true`: the step is
skipped without touching the provider. `provision_findDevice_enabled=1` alone would not avoid the
query. The real test `tests/test_provision_finddevice.sh` passed, keeping the original APK intact
and the class count. Mandatory build finished with
`./build.sh y2slte --from base --to images --fast`, own log
`out/logs/build/20261117T170016Z.Xjuh7D.log`: 20/20 modules, 3 apps and six EROFS images;
`system.img` and `system_ext.img` regenerated. No package, flash or reboot. See AGENTS, README,
port/README and `docs/provision-finddevice.md`.

## 17/11/2026 — `epoll_pwait2` added to the ExtremeKRNL kernel

The final 32 MiB logcat (SHA-256
`ae71be16246449fad8454b54969d9797ab7917b29fa1ef83857ed6c3875a2f3f`) closes the current loop: the
HyperOS `libutils.so` calls `epoll_pwait2` through `Looper::pollOnce`, but kernel 4.19 did not
export the syscall. Every `ENOSYS` produces `RenderThread Looper POLL_ERROR` and aborts the
`RenderThread`, including in `system_server`. Our own patch
`patches/kernel/extremekrnl/hyos990/0012-epoll-pwait2.patch` registers syscall 441, implements the
native/compat versions, converts the timeout with validation and keeps the base signal mask. The
series was reapplied, the full kernel built with the original Clang, the mandatory build redid
base/patches/apps/images and the kernel ZIP was generated and checked. `test_build`,
`test_dependencies`, `test_port`, `test_audio_binder`, `test_audio_install`,
`test_graphics_install` and `test_kernel` passed. No flash or reboot; device validation pending.
See AGENTS and docs/logcat-boot-20261117.md.

## 17/11/2026 — `libmediautils.so` removed from audio

A new logcat (`out/logs/logcat-boot.txt`, SHA-256
`e8d92c8895bf7fcc5b4a53d524295ecc9a4eaf8210e0f16bffc6a166e2909d9e`) shows that zygote finished the
preload; the next failure was the `dlopen` of the HIDL 6.0 impl through `libmediautils.so`, which
requires `RefBase::incStrongRequireStrong`, missing from the VNDK30 `libutils.so`. The Samsung
variant also requires that symbol and the HyperOS one still carries Binder NDK, so the fix was to
remove the `dumpMemoryAddresses` diagnostic in the patch
`patches/audio/0003-remove-mediautils-diagnostics.patch` and stop linking the library. The VNDK30
`libbase.so` already provides the log symbols the impls use. Real publication:
`out/audio/y2slte/resultado.WnTZ49`; the audio tests and suites passed.
`scripts/graphics_build.sh` also started using `LC_ALL=C` in `sort`/`comm`, after an ordering
failure. Mandatory routine finished with `./build.sh y2slte --from base --to images --fast`, log
`out/logs/build/20261117T142446Z.hgaFSa.log`: 19/19 modules, apps rebuilt and six EROFS images,
with `system.img` and `vendor.img` regenerated. No package, flash or reboot. See AGENTS and
docs/audio-lineage.md.

## 17/11/2026 — Audio pool fixed and images generated

The service was already strictly HIDL; the remaining failure came from the HyperOS
`libmediautils.so` in the transitive closure, which brought `libbinder_ndk.so`. The build now
prefers VNDK30 and the immutable Samsung extraction before the mutable port area, uses the Samsung
`libmediautils.so` (`74ba0326...`) and rejects Binder NDK in the pool and in the install. Real
result: `out/audio/y2slte/resultado.DMW793`; the audio, dependencies, port and build tests
passed.

**Build routine (changed on 04/12/2026 by the owner):** a full `./build.sh y2slte --from base --to images --fast` is not run after every single fix; build when a test or release package is needed. (Until then it was mandatory after any fix.)
It was run after this fix: 19/19 modules applied, apps rebuilt and six EROFS images generated in
`out/images/y2slte`, without package, flash or reboot. See AGENTS and docs/audio-lineage.md.

## 17/11/2026 — Strict HIDL audio prepared; port interrupted

The fix removed Binder NDK/optional AIDL from the audio service and the libbinder_ndk linking. The
ARM32 result `resultado.wWg8tZ` built, but was not integrated. The integration exposed a mutable
manifest and then a missing transitive dependency, libprocessgroup. The source now points
LINK-INPUTS to the immutable pool and has a pool-v2 revision to prefer VNDK30/close DT_NEEDED; that
last edit was not rebuilt or tested yet because the user asked to stop. port.sh normalizes a
relative --output. Real state: port y2slte incomplete, 13/19 modules, failure in the audio module;
resume from base. No images/package/flash. See AGENTS and docs/audio-lineage.md.

## 17/11/2026 — Boot animation blocked in AudioService

Collection boot-loop-pos-fstab-20261117.EnBPiR confirmed the fixed boot by hash,
partitions/zygote/PMS/system_server and the boot animation. The reboot at 96 s was manual through
ADB, not a timer/loop. The ANR shows the system_server main thread blocked 30 s in the
AudioService/listAudioPorts constructor waiting for IAudioPolicyService. The HAL dies in the
linker: the HyperOS ARM32 libbinder_ndk requires BBinder::setTransactionCodeMap, but the ARM32
libbinder selected from VNDK30 does not provide it; the selector mixed generations. No dex2oat64
because PMS was ready and dexopt reused the cache in 26 ms. Parallel pending items OMX,
DRM/Widevine, Codec2, geo-trans/iorapd, GNSS and TEE were inventoried. Fix not applied; evaluate a
strict HIDL6 service without Binder NDK, not a global modern Binder in the vendor. Only
diagnostics/documentation. See docs/boot-loop-20261117-audio-watchdog.md.

## 17/11/2026 — Short reboot closed: kernel ZIP with an old `fstab`

New collection in boot-loop-curto-20261117.ZYgxIY: the first-stage init failed to mount product
and ended at 2.670 s; the PID 1 panic was a consequence, not the 300 s timer. System tried
ext4/F2FS/EROFS and mounted; product tried only ext4 although its EROFS magic is at 0x400. The
installed boot was read and its SHA256 is identical to the 08:56 kernel ZIP, created before the
current patches: the ramdisk only has ext4 for product/vendor/odm and still fileencryption. The
current port fstab is already correct. Redo only `./build.sh y2slte package --format kernel`; the
user will generate and flash. No code, build, image, package or flash in this investigation.
Pending: hardening the automatic ZIP against an old port. See
docs/boot-loop-20261117-fstab-kernel.md.

## 17/11/2026 — Stock TEEGRIS waits and 300-second timer

At the user's request, the module that skipped the waits was removed and vendor/Restore TEEGRIS
waits was created: it restores/validates the stock order in both RC files. Kernel patch 0011 only
changes the default 60→300 s; cancellation still happens exclusively in the RC
`on property:sys.boot_completed=1`. The ExtremeKRNL migration now applies only the new suffix of
the receipt and the prepared tree already contains timeout 300. The TEEGRIS tests and the real C
test of the timer passed; the plan has 19 modules and does not list the old one. The user asked to
build directly: reapplying the patches was finished, without images/package, leaving
out/port/y2slte/state/incomplete. Resume from base. No full kernel, image, package or flash in this
delivery.

## 17/11/2026 — Timer interrupted the first boot; data is writable

The user generates a logcat manually on every boot. In the current collection, F2FS passed fsck,
mounted rw and dex2oat wrote to data/dalvik-cache with code 0. There was no Java fatal,
system_server crash, watchdog, fatal signal or abort; at 60.427 s the HyOS990 timer itself
requested recovery while ART was still doing the first-boot optimization. So that reboot was the
timer, not a global data failure. There are isolated AVCs in mcRegistry and in the collector
rename. The ABI loops of audio/OMX/geoTrans/DRM, the missing GNSS/OMX/Codec2 interfaces and
VaultKeeper persist; brightness did not take system_server down again. The next test should only
extend/disable the timer. VaultKeeper has 43 PA driver errors in dmesg and 4 exits with 255;
blobs/TA/tee are identical to stock, but the experimental module still brings forward
TEEGRIS.loaded and iccc_ready by removing the stock waits. Restoring that order is an isolated
test, not a proven fix. No kernel/image/package/flash generated. See
docs/boot-loop-20261117-timer-data.md.

## 17/11/2026 — Fatal DisplayDeviceConfig loop fixed in product.img

New collection from TWRP in boot-loop-20261117.avLraW: the media profile and WriteStringToFd fixes
worked; zygote preloaded 18,820 classes. The current loop is system_server/android.display: the
Samsung API 30 table 0..486 becomes float -1..0.029605664 and does not cover backlight
0.000366256..1. The HyperOS float table was ignored for having a Xiaomi physical ID; the Composer
published the Samsung panel as ID 0. A new product module at priority 35 copies the existing table
to display_id_0.xml, with a reapplication/refusal test. After recovering from an interrupted run,
base to images finished; only product.img changed. At the user's request, no package/AP/ZIP/flash.
The audio/OMX/DRM ABI conflicts remain secondary. See docs/boot-loop-20261117-brightness.md.

## 17/11/2026 — Media profile and OMX ABI fixed

A vendor module at priority 35 was implemented that links media_profiles_vendor.xml to the Samsung
media_profiles_V1_0.xml, without overwriting a regular file. The audio installer now prioritizes
the exact LINK-INPUTS entries over leftover vendor libraries and refuses an ambiguous basename.
The test injected an Android 37 libbase and confirmed its replacement by the VNDK30 one with
WriteStringToFd(string,borrowed_fd); the profile test also passed. Real patches/apps, the audio
rebuild and vendor.img finished. The recovery ZIP, the AP for TWRP and the 20261117 kernel ZIP
were generated. The first AP attempt ran out of space; only old inactive .work temporaries were
removed, the retry finished and the previous packages were kept. No flash. Audio Core API
registration and the boot test remain pending.

## 17/11/2026 — ADB validated and the zygote cause closed by the logcat

The user captured out/logs/logcat-boot.txt (2.7 MiB), validating USB ADB-only on the device.
Zygote aborts 4 times in the CamcorderProfile preload: build.prop asks for
/vendor/etc/media_profiles_vendor.xml, which does not exist; the vendor only has the Samsung
media_profiles_V1_0.xml. The fopen CHECK of MediaProfiles.cpp:1743 is the immediate cause; the
timer only reboots at 60 s. Secondary: vendor.media.omx has the symbol
WriteStringToFd(string,borrowed_fd) missing: audio installed at the vendor root a leftover
Android 37/string_view libbase, although current is linked to the VNDK30 that exports the right
symbol. The installer preferred the existing vendor over LINK-INPUTS and kept the conflict. Audio
does not register the core API. SurfaceFlinger/SystemUI draw. At that diagnosis there was no fix
yet; the profile and the OMX ABI were handled in the entry above. See docs/logcat-boot-20261117.md.

## 16/11/2026 — Cross target of the ADB configuration fixed

A new adb-sem-conexao collection shows adbd active/descriptors, but the real composition
mtp,conn_gadget,adb and bind -19; the ss_conn_daemon2 service is missing. The system module's
props.txt mistakenly wrote system/vendor/default.prop, not the real vendor, which kept
mtp,conn_gadget; persistent DATA would also win over the default. Source fixed without a build: a
new RC waits for ro.persistent_properties.ready=true and sets persist.sys.usb.config=adb. The full
port test passed; documentation updated. Still no image/package/flash or validation of the new RC
on the device.

## 16/11/2026 — Image without the apps stage rebooted before the boot animation

After patches of only the debugging module, the resume reapplied 17 modules and invalidated apps;
the suggested command skipped apps and generated a system without com.android.tethering.apex. On
the device, bpfloader fell back to /system/bin/false at 17.15 s, status 1, and reboot_on_failure
called recovery,netbpfload-missing at 17.17 s. Evidence in
out/diagnostics/boot-sem-animation-20261116.5EyjLD. It was not a failure of the USB change. Fix
not run yet: `./build.sh y2slte apps images package --fast`. Pending: making images refuse an
invalid apps state. See the boot loop document.

## 16/11/2026 — Property area fixed; timer and ADB diagnosed

The quick boot failed after loading SELinux: `Failed to initialize property area` and
InitFatalReboot at 4.23 s. policy_query gained validate/sepol_context_check; selinux_compat
restores the ABI bindings and the proven Samsung classifications and requires valid contexts/init
permissions. Real result: 578 props, zero invalid, 14 bindings and 31 associations. Isolated tests
passed; patches/apps reapplied, only system/vendor redone and the package installed by the user.
The next boot reached the boot animation; the reboot at 60.46 s was explicitly the timer because
sys.boot_completed did not reach 1. Zygote aborted 9 times and audio 7 times. ADB started, but
`mtp,conn_gadget,adb` failed the bind with -19: the stock ss_conn_daemon2 does not exist in the
HyperOS system. Temporary debugging now forces USB to adb only. That last change is source only,
without a new build/package/test. Evidence in docs/boot-loop-20261116-property-init.md and
out/diagnostics.

## 16/11/2026 — SELinux and Binder compatibility

The new selinux_compat.sh/policy_query.c queries libsepol/libselinux, compares 415 domains of the
real policies and inventories the contexts/genfs/special rules of the HyperOS vendor. Differences
are not automatic grants: it imports referenced properties/types/attributes/specific permissions
for domains present; it keeps Samsung and requires a HAL/VINTF instance. A new module at priority
850 before the mapping, with ION/PPP and the bridge props. Generated image overrides recorded by
the port; apt groups/deps centralized, everything generated in out and cached by hash. ION was
already allowed: fix the label, without a generic allow on device/system_prop. The host omits
functionfs_seclabel only in the analytic copy. Strict neverallow already fails on the originals;
-N only for analysis, do not claim approval/completeness. Audio fixed through an Apache-2.0 patch
on a copy in out: configure the pool before the C++/NDK initializations, same ProcessState in the
observed build. It keeps both APIs for separate pools; the module checks BUILD-INPUTS. Real
isolated tests of SELinux/reapplication/source/matrix and port/catalog passed. The real y2slte
integration finished base/patches/apps; the resume kept 17 modules and 2 apps without redoing
them. 245 property entries, 51 types and 11 image adjustments; generic ones are still denied. ARM32
audio tested through the relocations of both APIs. No image/package, kernel or flash in this
delivery; boot pending. See docs/selinux-hyperos.md. The audit generates an analytic mapping if it
does not exist yet in the new base. The test covers that. BPF/compile.sh fixed the CAPEX
detection: full listing before the grep, avoiding a false negative from SIGPIPE. Real chain
validated successfully. The donor seapp has 12 missing Qualcomm domains; not imported. Key/TEE
without data; Samsung mac_permissions kept. Complements in out/analysis.

## 16/11/2026 — AIDL loop logs collected

ADB collection in recovery in out/diagnostics/boot-20261116.UK5VVJ, with hashes. SurfaceFlinger
aborts output buffer not gpu writeable; Gralloc fails ion_open with Permission denied, ion AVC
labeled device:s0 in several domains. Prioritize investigating labeling/access before blaming
metadata or RAM. Audio aborts Binder threadpool cannot be shrunk after starting, through
setThreadPoolMaxThreadCount in main. The 60 s timer is the recorded mechanism of the return to
recovery. Empty last_kmsg, persisted dmesg and useful tombstones; separate recovery. No
patch/build/flash. See docs/boot-loop-20261116-aidl.md for evidence/pending items.

## 16/11/2026 — AIDL graphics chain delivered to the builder

The new scripts/graphics_build.sh and configs/graphics build six ARM64 ELFs: allocator V2, mapper
Stable-C, backend Gralloc, Composer V5 contract/service and shim. Four HyperOS runtimes complete
ten; without replacing Mali/HWC2/camera. Reuses the pinned NDK r25c/AIDL 33/Binder headers, central
graphics group. API 33, Binder VINTF marked, V5 hash of the runtime, original V2 hash. The real
build and the audit of DT_NEEDED/direct symbols passed with VNDK selected by prop and Bionic
extracted from ext4/EROFS without root. It does not prove namespaces/ABI at runtime. The new
vendor/AIDL graphics module in patches, --install/--stage install in the builder. It builds if
BUILD-INPUTS changes/is missing; hashes/sources/licenses/NOTICE in out and vendor. Keeps the HIDL
allocator/camera, disables the HIDL Composer/trace, integrates VINTF/RC/contexts without broad
allows/permissive. Real isolated tests of install/corruption/reapplication, groups, catalog and
port passed. Installed in the real y2slte port with modes/contexts checked and the HIDL
camera/allocator identical to the original Samsung. No kernel rebuild, image generation or flash.
apps stage rebuilt (signing/BPF); the resume kept 16 modules without redoing them. Documentation in
docs/aidl-graphics.md. Boot/rendering/AVC on the device pending.

## 16/11/2026 — Integration of the built audio

audio_build.sh concentrates building and installing: --install builds/installs, --stage install
uses the already published current. A new vendor/HIDL 6.0 audio module enabled on both targets
calls the routine in patches; it builds if there is no current. It checks hashes, closes the ARM32
DT_NEEDED by copying missing libs from the build inputs, migrates the audio 5 manifest to 6 and
publishes the interfaces in the Samsung RC. Keeps drivers/groups/capabilities and CIL; the
hal_audio_default_exec context is registered in vendor_file_contexts and the image, with an
existing domain. No broad allow rules. The port includes recipes/results in the hash;
licenses/origin/hashes installed in the vendor. Applied to the real y2slte port through patches,
without a new build. Real isolated test of install/reapplication/corruption; validate
linker/ABI/AVC and audio on the device, without claiming the boot is fixed. See
docs/audio-lineage.md and README. No flash in this delivery.

## 16/11/2026 — Simplified execution and logs

The new scripts/logging.sh: per-run logs in out/logs/build, kernel and per script, stdout/stderr
kept, UTC/status, including dry runs/failures. Initialization in the build and through the catalog
in the other scripts. The native kernel stays visible and saved. Dependency cache by the SHA of
dependencies.sh and the tools root in out/.cache/dependencies; global before
build/kernel/audio, groups in isolated calls, separate install marker. A manual check forces it; a
failure invalidates success. The extractor has extract.done+NUL/hash inventory; it reuses a
complete one, redoes the version if an output is missing; it adopts a legacy one after checking
fs_config/config/stock. Lock outside the restarted directory. Dependency/partition details in the
log, summarized terminal. See docs/execution-logs.md. Synthetic/local tests, without real stocks,
a new kernel or flash; kernel configuration and code intact.

## 16/11/2026 — Audio build implemented and tested

New scripts/audio_build.sh y2slte, stages host/generate/build/all, jobs, port-dir/output; CMake
configurations in configs/audio. The real LTE build finished: hidl-gen built, nine HIDL/four AIDL
packages generated and seven ELF32/ARM (service, 6 core/effects impls and four utilities). Linker
--no-undefined, architecture/paths checked, NOTICE/origin/hashes in the result in out/audio. The
VNDK input comes from the vendor prop; 21 libs from the port/VNDK, without Exynoobs binaries or
Qualcomm drivers. C++ namespace __1, original FmqInternal.cpp with hidden visibility for header
compatibility, diagnostics through the port's libmediautils. Audio group with 37 tools; JsonCpp
found installed, no apt run. The auditor gained --sources and matching tests; syntax/catalog/audio
tests passed. No install in the port or change to VINTF 5/RC, no firmware/flash. Vendor
namespace/ABI at runtime and boot still pending; y2s selectable without a new full build. See
docs/audio-lineage.md; do not confuse building with working audio.

## 16/11/2026 — Audio build dependencies

Central audio group with 31 tools/packages; NDK r25c ARM32/API 30 and AIDL 33.0.2 pinned by
SHA256 and installed locally. Sources extended to 28 projects, fixing the audio/6.0 interface and
transitive ones. The new audio_dependencies.sh audits .bp: 164 modules, no missing definition,
without fully interpreting Soong. audio_sources.sh deps/check-deps/check-build-deps; dependencies
install audio/all installs the prerequisites, prepares the sources and audits. build.sh deps
includes the group. Catalog/audio/syntax tests passed; a C++ example generates ELF32/ARM and AIDL
33 generates a C++ parcelable. libjsoncpp-dev is the only real host absence and is cataloged in
apt; no apt run. Do not confuse closing the declarations with a built HAL: hidl-gen is still
source, HAL generation/build/linking and ABI still pending. No Python/repo/venv, port, images or
flash. See docs/audio-lineage.md.

## 16/11/2026 — Preference for an audio source base

The user prioritized building over installing ready-made binaries. The new
scripts/audio_sources.sh prepare/check/plan, central catalog, shallow/partial Git without
Python/repo. 12 partial Lineage 20/AOSP 13 projects downloaded, 34 MiB in
out/tools/audio-lineage/base-lineage-20.0. HEAD/origin/cleanliness/directories checked,
check/syntax/catalog test passed. It is NOT an autonomous build/complete Android tree yet: ARM32
product, a build system without Python, toolchain and transitive dependencies/generation pending.
Do not present a build command as ready. The Exynoobs 19.1/y2s ZIP downloaded earlier with its
published SHA256 validated; vendor rebuilt and some binaries extracted, kept only as a reference.
Nothing installed in the port; no build/images/flash. See docs/audio-lineage.md.

## 16/11/2026 — Compact groups in the AIDL Composer

The graphics_aidl module was adapted: composer3_contract.cpp calls the new helper
display_config_groups.h, normalizing groups 0..255 by resolution+HWC group. It keeps
IDs/resolution/period/DPI and distinct classes; new and legacy AIDL queries share the cache. The
test with ten Samsung modes and adversarial inputs passed, as did catalog/syntax. The complete
file compiled into an ARM64 object with NDK 29/V5 headers, without linking the library/service. No
install in the port, image or flash; the AIDL chain not yet integrated into the builder. The
current HIDL boot is not fixed just by editing these sources. See the module README and report.

## 16/11/2026 — SurfaceFlinger refresh rate table

See docs/surfaceflinger-refresh-rates.md. AOSP explains the fields and filters; the real Xiaomi
binary contains an asymmetric comparison of the group in the predicate 0x4b7e34: ldr32 candidate at
0x4b7ecc versus ldrb default at 0x4b7ed0. Group 1440 becomes 160 in the default; the non-VRR path
rejects it. loadDisplayModes writes a 32-bit group. A strong static explanation for the empty
list, still without confirming the structure at runtime/a test with a fix. There was no
patch/build/flash; keep the groups per resolution and do not announce 120 Hz at 1440 without
support. The HWC announces 48/60 at 1440, 48/60/96/120 at 1080/720. Buffer/gralloc and audio
remain separate issues.

## 16/11/2026 — Import of the LineageOS audio sources

See docs/audio-lineage.md. 111 selected files obtained in out/analysis/audio-lineage/fontes, with
SHA256SUMS checked and original authorship. AOSP/LineageOS HIDL6 audio/effects implementation and
Exynoobs ARM32 configuration, pinned by commit. This does not install HAL6 yet: a Soong Android
environment, HIDL generation, ARM32 build and a dependency/ABI audit against the current vendor
are missing. The new service requires binder_ndk. Exynoobs uses a physical blob with a different
name; the Bluetooth shim must not be applied blindly. No change to the port, build, images or
flash. Next: a validated binary set and an install module that replaces the old declarations
without duplicating services.

Last update: 17/11/2026.

Additional external research in docs/rescueparty-fastboot.md: the public Qualcomm ABL enters
fastboot if LoadImageAndAuth fails; that does not prove the path on the Exynos S20+, whose Samsung
bootloader is not replaced by the donor system. AOSP documents RescueParty ending in recovery, and
init has a fatal bootloader target. A C30 report from another HyperOS port confirms init/sysrq
panics without a closed initial trigger, with init_fatal_panic=true in that test. No majority cause
established, no patch or flash made during the research.

## Update — fastboot and RescueParty analysis

See docs/rescueparty-fastboot.md: the framework enables HyperRescueparty and services selects
CrashRecoveryModuleXM. RescuePartyXM/Impl and PackageWatchdogImpl use the RescueParty reason,
without a literal Java call to fastboot found. The crashrecovery APEX was also inspected. Native
init contains a monitor that causes a panic through sysrq c if ro.debuggable and boot_timeout is
positive; hypsys uses the BootMonitor/recovery reasons. Those routes are not covered by the RC
module. The Samsung ramdisk and recovery with an appended reason are additional gaps; BCB and the
lack of logs prevent concluding the cause. Fastboot answered is-userspace=no, but without useful
variables/ADB. Only investigation/documentation, without functional changes, reboot or flash;
analysis artifacts in out/analysis/fastboot-20261115.

## Update — AP with userdata/cache for TWRP

`package.sh` now uses the ZIP in a sparse F2FS userdata and a sparse ext4 cache with ORS in the
all/odin formats, plus boot/dtbo/vbmeta; `odin-direct` keeps super in the AP and zip keeps only
ZIPs. The new scripts/recovery_images.sh, without root/FUSE, sizes the temporary image from the ZIP
(auto), without requiring the partition size. build.sh passes --userdata-size (auto or bytes). At
the explicit request, ORS installs /sdcard/HyOS990.zip, then runs format data and reboot system.
Format Data deletes the ZIP too and should recreate data at the partition capacity; that result
depends on TWRP and was not verified on the device yet. It needs to enter TWRP initially; no write
to recovery/misc or flash. The new tools are declared in the catalog, apt origin. The global
install of f2fs-tools did not finish because sudo required a terminal; the apt package extracted in
out/tools/testes/f2fs-apt was used for the real tests without root. The real image, package, build
and dependency tests passed; docs/packages.md and README describe format, data loss and limits. No
new full AP, kernel build or flash. See the history in AGENTS.md.

## Update — vendor encryption

`port/vendor/Disable encryption` was created for y2s/y2slte, priority 10 after the EROFS fstab. It
removes encryption options from the vendor fstab files; package already reuses fstab.exynos990 in
the ramdisk. It keeps AVB and the other options; it does not change the extraction or
decrypt/format data. The synthetic test in `tests/test_vendor_encryption.sh` passed on both
targets, with reapplication; syntax and the LTE plan checked. No new dependencies, package or
flash. The full suite `tests/test_port.sh` and the syntax of build/scripts/tests also passed. Redo
patches/images/package; boot and the cause of the failure are still unconfirmed.

## Mandatory reading and language

Before working on this project, **read [AGENTS.md](AGENTS.md) in full**. That file is the main
record of the rules, decisions, everything that was done, the checks performed and the future
planning. The guidelines apply to every agent, including Claude.
Since 03/12/2026 the root `AGENTS.md` records only base changes (builder, `port/`, `platforms/`,
patches, modules, configs, tests, shared docs), which only the repository owner (At30c) makes; others
ask through a direct channel (an Issue or a direct message). Each device has `devices/<device>/AGENTS.md`
(hardware, what can and cannot be done, record of every delivery, the device memory for agents): read
it before working on that device and record device work there. This applies to us too.

Language: Brazilian Portuguese (pt-BR) is used **only** in the chat with the user. Code,
identifiers, comments, program messages, file names, commit messages and documentation are
written in English.

**Whenever there is a change, document it in the same delivery:** update `AGENTS.md`, keep this
summary consistent and update `README.md` when usage or behavior changes. Record the reason, the
changed files, the checks and the pending items. Do not present planning as finished work.

## Summary of what was done

- Target confirmed: Galaxy S20+ 5G SM-G986B, CSC DBT (initially recorded as SM-G985B/ZTO, which
  does not exist on the Samsung server).
- The project started empty, without Git initialized.
- samloader-rs and HyperOS catalogs were researched; MIUI Updates Tracker was chosen.
- An initial version was written in Python, then moved to `scripts/` and replaced with Bash at the
  user's request. Python, pip and venv must not be reintroduced in the builder. Since 09/12/2026
  the one exception is the NPU model converter (`modules/exynos990/npu/convert/`, outside the
  builder, own environment in `out/tools/npu-convert`).
- `scripts/downloader.sh`: Samsung and HyperOS query and download, version choice, filters,
  HyperOS resuming with curl, MD5, JSON manifest and per-file lock.
- `scripts/dependencies.sh`: the single source of the dependency declarations, groups, versions,
  URLs and hashes; provides listing, checking and local installation.
- Groups: System (verified prerequisites), Samsung (samloader 2.2.0) and HyperOS (jq 1.8.1, Mike
  Farah's yq 4.54.3).
- Tools installed in `out/tools/` per group and recognized by the downloader; SHA-256 checked,
  integrity receipts and reuse on a new run.
- Missing and incompatible dependencies are listed with a count and exit code 1 before the
  operation starts; the diagnostics go to stderr.
- `tests/test_downloader.sh` and `tests/test_dependencies.sh` passed, as did the real install on
  Linux x86_64, the reuse of the binaries and real queries to the HyperOS catalog.
- These documents and the README links were created, with rules of continuous updating and the
  language rule. In that delivery, files and local links were checked, without rerunning
  execution tests since it was documentation.

## State and future work

The user confirmed the Samsung SM-G986B (S20+ 5G) with CSC **DBT**, newest version.
`configs/samsung.conf` records `MODEL=SM-G986B`, `CSC=DBT` and `VERSION=latest`. The downloader
accepts `--config configs/samsung.conf` for query and download; explicit options override the
file, whose content is not executed. Syntax, the configuration tests and the existing suites
passed; the real check returned 17 tools present. No firmware was downloaded in that change.

The user confirmed the donor **nezha**, region **China (CNXM)**, **Fastboot** package. The
references are in `configs/hyperos.conf`, read by
`hyperos list/download --config configs/hyperos.conf`. The user chose to always download the
newest version: the configuration records `VERSION=latest`. Android was not pinned and the
default channel is Stable; `--version OS…` overrides it when given. The configuration accepts
DEVICE, REGION, METHOD, VERSION, ANDROID and BRANCH; explicit options override. `duchamp` was
only an example and is not the chosen donor.

The updated tests, the syntax validation and the check of the 17 dependencies passed. The real
nezha/CNXM/Fastboot query worked; the HyperOS download was only simulated in the tests, without
downloading a full ROM. Compatibility with the SM-G986B will still be investigated. The exact
Samsung version may be pinned after the query, if needed for reproduction.

The next work follows the detailed planning in `AGENTS.md`: choose the references, make and
validate the first real downloads, analyze formats, implement extraction, investigate
compatibility, develop adaptations and packaging and plan device validation with the user.

The first real downloads (Samsung SM-G986B/DBT and HyperOS nezha) were finished and verified on
13/11/2026. Extraction, port, packaging and flash were not implemented. The catalog does not offer
a full history, and the installer's aarch64 support has not been tested on that architecture yet.

## Maintenance references

- [Full record and rules](AGENTS.md)
- [Script usage and examples](README.md)
- [APK/JAR signing and packaging](docs/signing.md)
- [Android 17 BPF on kernel 4.19](docs/bpf-kernel-419.md)
- [Central dependency catalog](scripts/dependencies.sh)
- [Build entry point](build.sh)
- [Build tests](tests/test_build.sh)
- [Downloader](scripts/downloader.sh)
- [Downloader tests](tests/test_downloader.sh)
- [Dependency tests](tests/test_dependencies.sh)

Keep the scripts in `scripts/` (single exception: `build.sh` at the root, which only orchestrates
the stages), and everything downloaded, built or changed in `out/` (`HYOS_OUT_DIR`): tools in
`out/tools/`, firmwares in `out/downloads/`. Respect `HYOS_OUT_DIR`, `HYOS_TOOLS_DIR` and
`--output`. New dependencies must be registered only in the central script, in the matching
group.

## Update — download progress

On 13/11/2026, the downloader started requesting curl's bar in the HyperOS download
(`--progress-bar`). For Samsung, samloader 2.2.0's native bar was confirmed; the direct execution
was kept and a message announcing the start of the download was added. The README documents the
terminal and content-size limitations. Syntax and the existing suites passed with a simulated
transport, without validating the rendering of the bars in a real firmware download. No new
dependencies.

## Update — `build.sh`

On 13/11/2026, at the user's request, `build.sh` was created at the root as the entry point that
runs the stages in order, one at a time (`STAGES` array, `stage_<name>` function). The only stage
was `download`: it pre-checks the selections and `check-deps --config` of both sources and then
calls the downloader for Samsung and HyperOS. The HyperOS version still has no automatic choice
(`--hyperos-version`, `--hyperos-latest` or `VERSION` in the configuration). `--dry-run` only
shows the commands. `tests/test_build.sh` uses a simulated downloader. Syntax, the three suites,
the check of the 17 tools and the real dry run passed; no firmware was downloaded. No new
dependencies.

## Update — newest HyperOS

On 13/11/2026, the user chose to always download the newest HyperOS version:
`configs/hyperos.conf` now contains `VERSION=latest`, and `./build.sh download` works without
additional options. The real query returned OS4.0.5.0.XPACNXM (Android 17, 13.1 GB). The
downloader test was adjusted; syntax, the three suites and the real dry run passed. No ROM was
downloaded.

## Update — `out/` and disk space

On 13/11/2026, at the user's request, the contents of `out/` (a separate ext4 partition, about
115 GB from an earlier ColorOS job, including a vendor backup) were permanently deleted, except
`lost+found`; the user was warned and confirmed. The partition has about 208 GB free. The root
partition, where `downloads/` was, has only 4.3 GB: use `--output` in `out/` for the real
downloads, or another destination change decided with the user.

## Update — unified output in `out/`

On 13/11/2026, at the user's request, everything downloaded, built or changed started going to
`out/` (`HYOS_OUT_DIR`, defined in `scripts/dependencies.sh`): tools in `out/tools/` (moved
without reinstalling) and firmwares in `out/downloads/`. The future stages must follow the same
rule. `.gitignore` ignores `out/`. Tests adjusted and extended; the three suites, the check of the
17 tools and the build dry run passed. No firmware was downloaded. This solves the lack of space on
the root partition (4.3 GB).

## Update — SM-G986B/DBT and downloads finished

On 13/11/2026, `SM-G985B` turned out not to exist on the Samsung server. The user chose
**SM-G986B** (S20+ 5G) with CSC **DBT**; ZTO and EUX have no firmware for that model (tested).
`./build.sh download` downloaded and verified the Samsung firmware
`G986BXXSNHYB1/G986BOXMNHYB1/G986BXXSNHYB2` (7.3 GB, Android 13, `unzip -t` without errors) and
HyperOS nezha OS4.0.5.0.XPACNXM (13.1 GB, Android 17, MD5 checked), both in `out/downloads/`.
Pending: rerunning with existing files, a real resume and the extraction stage.

## Update — extraction and dependencies through the build

On 13/11/2026 `scripts/extractor.sh` (levels 1 and 2: package and super partitions) and
`scripts/progress.sh` (generic bar through `/proc`) were created, with the `extract` stage. The
real extraction generated Samsung ext4 (system, vendor, product, odm) and HyperOS EROFS A/B in
`out/extract/`. Then, at the user's request, every tool got a declared origin in
`scripts/dependencies.sh`: apt first (with sudo), pinned downloads (samloader, yq) and a build of
UN1CA/external_android-tools at commit `f9bef94` (lpunpack, lpmake), an origin the user pointed to
through their UN1CA fork. A new `deps` stage at the start of the build. `erofs-utils` 1.9.1 was
installed through apt with the user's authorization. Never record passwords (rule 11 of
AGENTS.md). Level 3 (ext4/EROFS contents) pending. android-tools is preferably cloned from the
local UN1CA fork (`../ShitStockModOrSomething`, `HYOS_UN1CA_DIR`), without network; the network is
the alternative.

## Update — `scripts/android_tools.sh`

The android-tools build lives in `scripts/android_tools.sh`, derived from UN1CA's
`external/make.sh` (Salvo Giangreco, GPL-3.0-or-later; header kept). The script declares its own
dependencies (pinned origin and apt build packages); the catalog queries `--build-deps`. Logic
adapted from third parties goes into its own file with author and license (rule 12). Builds in
different directories are not byte-identical (embedded paths), but behave identically (checked).

## Update — target level 3, without sudo

On 13/11/2026, `scripts/unpack_partitions.sh` (derived from UN1CA's `extract_fw.sh`) started
unpacking the partition contents into `fs/` and generating `config/fs_config-*` and
`config/file_context-*`. By the user's rule (rule 13), the build does not use sudo, except the
`deps` stage on the first run: mounting is FUSE without root (`fuse2fs`, `erofsfuse`). The S20+ was
extracted without root, with configurations identical to the ones generated with sudo. HyperOS
level 3 is missing. The chat is always in pt-BR, even when reading code in English (rule 1).

## Update — extracted source and kernel

On 13/11/2026, HyperOS level 3 was run without root (EROFS, nine partitions in `fs/` with
`fs_config` and `file_context`). The user decided to build the kernel from Samsung's official
source for the SM-G986B (without the Android 17 patches for now), with legacy KernelSU-Next. The
Samsung package requires a manual download by the user into `out/downloads/kernel/`; the `kernel`
stage was not implemented yet.

## Update — Android 17 kernel requirements

`docs/kernel-requirements-android17.md` (13/11/2026) collects what Android 17 requires from the
kernel on the S20+: capabilities 38 to 40 (zygote in Rust), BPF with a kernel 5.4 lock
(`bpfloader-failed`), vendor FCM 4 outside what is supported, 15 divergences from the official 4.19
configuration, binderfs, cgroup v2 and `close_range`. Use it as the base of the `kernel` stage.

## Update — Android 17 BPF and backports

Section 7 of `docs/kernel-requirements-android17.md` analyzes the real BPF programs of HyperOS 17:
`netbpfload` requires kernel 5.10 (locks to disable in the port), `recvmsg4/6` require a backport
(`983695fa6765`), the loader requires JIT, and Xiaomi's `osrtpPolicy.o` requires `XDP_SOCKETS`.
Linux originals in `patches/kernel/upstream/`; fragment in `configs/kernel/hyos990.config`.

## Update — HALs and HIDL

`docs/hals-hyperos17.md` (13/11/2026): HyperOS 17 still supports HIDL (runtime,
`hwservicemanager` active, clients for almost every S20+ HAL), but the matrices only accept HIDL at
levels 7 and 8. The S20+ vendor is Android 11 (VNDK 30, FCM 4) and requires VNDK v30, missing from
HyperOS. Clients for audio 5.0 and vibrator 1.3 are missing.

## Update — AIDL graphics chain

The `graphics_aidl` source (by the project's author) was copied from the fork to
`modules/exynos990/graphics_aidl/` (commit `b11ead8`, unchanged). It is not yet integrated into the
build (the NDK is missing from the catalog and UN1CA's conventions need adapting).

## Update — kernel source (14/11/2026)

The user downloaded Samsung's official packages. `out/kernel/src/exynos990/` is the unified S20+
5G (y2s, base `HWH9` + incremental `HYB1`, defconfig identical to the factory kernel) and S20+ LTE
(y2slte, from the SWA package) tree, with the device tree list conditioned on `HYOS_DEVICE`. The 5F
was validated against firmware `G985FXXSNHXL1` (identical configuration and device trees); no 5F
package is missing. The compiler is still to be decided (the `Makefile` expects Samsung's internal
JOPP clang/gcc). Details in `docs/kernel-samsung-source.md`.

## Update — Xiaomi kernel interfaces

`docs/kernel-xiaomi-hyperos.md` (14/11/2026): HyperOS 17 uses Xiaomi kernel interfaces (hypsys,
millet, migt, `/proc/mi_*`). The `MiCode/Xiaomi_Kernel_OpenSource` repository only has the 17
family on Android 16 ("W"), without nezha; it publishes `hypsys_netlink` (portable to 4.19), but
not millet or migt. Samsung's freecess is the equivalent of millet in the S20+ kernel.

## Update — kernel backports (14/11/2026)

The `out/kernel/src/exynos990` tree is a git repository (base `b5c6cf7`) with the backports:
capabilities 38 to 40, `close_range`, `pidfd`, `cgroup.kill`, `hypsys_netlink` and the
`gpu_mem_total` tracepoint; the BPF `recvmsg4/6` hooks already existed. Series in
`patches/kernel/hyos990/` (reproducible), fragment in `configs/kernel/hyos990.config`, details and
what was left out (KernelSU, freezer v2, binderfs, fs-verity…) in `docs/kernel-backports.md`.
Verified only by an isolated build with clang 21; the final compiler and the group 6 tools (apt)
remain pending.

## Update — IMS and eSIM (14/11/2026)

`docs/ims-esim.md`: the HyperOS IMS is Qualcomm (QTI HALs missing on Exynos) and is not portable.
The Samsung IMS is possible, but high-risk: the native part resolves (missing `libaresdns` and an
OpenSSL shim for strongswan), and the Java part requires SEP compatibility and an `ImsService`
adapter. The eSIM is feasible with Samsung's `EuiccService`, which uses the AOSP API (four `Sem*`
classes are missing and the system `sharedUserId` has to be solved); the user confirmed eSIM on
the 6B and the 5F. The CN ROM does not have the Xiaomi LPA. Nothing was integrated: the assembly
stage and the APK/dex tools are missing.

## Update — nezha global and radio (14/11/2026)

There is no global HyperOS 4; the nezha global OS3.0.337.0.XPAMIXM (Android 17) is being
downloaded to evaluate Xiaomi's eSIM LPA. The HyperOS radio HAL (qcril, Qualcomm) does not serve
the Shannon modem; the HyperOS 17 framework accepts Samsung's HIDL `IRadio@1.4`
(`docs/hals-hyperos17.md`).

## Update — eSIM LPA from the global ROM (14/11/2026)

The nezha global was downloaded and extracted (the extractor started accepting regional codenames
such as `nezha_global`). The global `MIUIEsimLPA` (`com.miui.euicc`) has the same platform
certificate as the CN base and its dependencies are satisfied: it is the recommended option for
the eSIM (`docs/ims-esim.md`). Integration pending in the assembly stage.

## Update — kernel with CIP and current LLVM, port stage (14/11/2026)

Kernel tree in `out/kernel/merge-tree` (`cip-merge` branch): legacy KernelSU-Next always on
(manual hooks), Samsung protections off (`docs/kernel-samsung-security.md`), CIP
`v4.19.325-cip137` merged and the system clang 21 with `LLVM=1 LLVM_IAS=1` (`docs/kernel-cip.md`).
The full build passes since 15/11/2026 (99 merge and clang 21 errors fixed; series in
`patches/kernel/hyos990-cip/`; default tree of the `kernel` stage). New: `scripts/kernel.sh`,
`scripts/bootimg.sh` (no Python, checked against the factory images), `scripts/port.sh` with
`port/<partition>/<module>/` (priority, no priority = last, priority inheritance by dependency,
AFTER/BEFORE, names with spaces) and the `kernel`, `base`, `patches`, `apps`, `images` and
`package` stages in `build.sh`, with `--from`/`--to`/`--module` and all incremental by fast SHA-256
(port reuses the work_dir and only redoes changed modules; kernel clones At30c/HyOS990-kernel if
the tree is missing, skips without changes, rebuilds only the affected files and only cleans the
objects when the clang version changes). Remote kernel repository not created yet.

The kernel generates `dtbo.img` (y2s) and `dtbo_lte.img` (y2slte) for a single `Image`, like
StockMod; the selection at install time is in `scripts/installer/kernel-dtbo.edify` (tables
identical to the factory ones of both models).

Modern EROFS imported from StockMod's kernel (HyperOS format: `lz4_0padding`), with credits to the
source commits; LZ4 1.9.x with the ARM64 accelerator; enabled in the fragment
(`docs/kernel-cip.md`).

## Update — images, packages and keys (14/11/2026)

The `images` (`scripts/images.sh`, EROFS through sekaiacg's erofs-utils) and `package`
(`scripts/package.sh`: Odin AP `.tar.md5`, recovery zip with the AOSP updater, kernel zip) stages
were implemented; formats in `docs/packages.md`. A real test without a kernel generated both y2s
packages (AP MD5 and a `.new.dat.br` checked); without the HyOS990 kernel there is no boot, and
nothing was written to a device. The lpmake warning "Invalid sparse file format" is harmless and
is now filtered. AOSP test keys in `security/`; the `services.jar` signature patch (explicit base:
UN1CA) is in the `port/system/Platform signature` module (system apps only; `SIGN=true` signs
every APK a module touches in any partition; Android packaging and DEX 041 in `docs/signing.md`;
not tested on a device). The jars touched by modules are signed too (v1, checked with openssl).
AVB of the images with the project key implemented (`scripts/avb.sh`, avbroot 3.37.1, the AOSP
AVB test key; chained boot and dtbo; vbmeta checked before packaging; `--avb-flags`); not tested
on a device. Heavy stages should run outside VS Code (systemd-oomd killed it during a build).
Group 8 of the catalog (`java`, apktool 3.0.3, apksigner and zipalign from build-tools 37.0.0,
checked against the published values) is installed in `out/tools/apk/`. The AP `super.img` is
sparse (header checked).

## Update — Android 17 BPF on kernel 4.19 (15/11/2026)

The kernel version locks were checked across all of HyperOS (binaries, libraries, jars and the
payload of each APEX): they only exist in the `com.android.tethering` APEX. The new module
`port/system/BPF on kernel 4.19` (explicit base: `tethering_legacy` from the user's fork) disables
the 5.4/5.10/5.15 locks of `netbpfload` and the 5.4 lock of `libnetd_updatable.so`, enables the
4.19 variants of `ingress/egress_stats` in `netd.o` for API 37 and disables the ringbuf consumers
of `service-connectivity.jar`; the APEX is rebuilt without mounting (`debugfs`) and re-signed
(payload and container AVB; `sign_apk.sh` gained the APEX type). Details in
`docs/bpf-kernel-419.md`. Checked off the device; **not tested on the device** (the platform
`bpfloader`, in Rust, still has to be observed at boot).

## Update — extraction without the package images or data (15/11/2026)

User rule: after the extraction, the contents of the zip/tar/tgz and the partition images are
deleted. The extractor keeps only `fs/`, `config/` (with `avb/<image>.toml`, the AVB template of the
`images` stage), `partitions/filesystems.txt` and, for Samsung, `stock/` with `boot.img`,
`dtbo.img` and `vbmeta.img`. The `images` stage generates every partition in EROFS from the
work_dir; `avb.sh verify` only checks the factory chain with a given factory package. Details in
`AGENTS.md`.

## Update — device selection in the build (15/11/2026)

`./build.sh y2s --from kernel` and `./build.sh y2slte --from kernel` build for the S20+ 5G
(SM-G986B) and LTE (SM-G985F), respectively. `--device` is equivalent and global; without a
selection the default stays y2s. Invalid or conflicting targets fail before any stage. If there is
a Samsung download with an explicit target, the configuration MODEL must match the target; for
LTE, provide its own `--samsung-config` with a CSC chosen by the user. No CSC was changed. The
kernel also looks for stock/boot.img in the SM-G985F, and the packager uses out/kernel/out/<target>,
treating the dtbo.img of an isolated LTE build as LTE. The universal zip still requires both
DTBOs. Syntax and five suites passed, with simulated selection tests; there was no full build or
real LTE package in this delivery. README and the AGENTS history updated.

## Fix — shared base for LTE and 5G (15/11/2026)

This decision replaces the SM-G985F requirement of the previous section: the user decided that
y2slte uses the same SM-G986B build, changing only the DTBO for LTE. `./build.sh y2slte` accepts
the default SM-G986B/DBT configuration. Port, images, boot and vbmeta use the SM-G986B extraction;
the kernel uses the y2s defconfig for both, with the LTE device tree selection on y2slte. The
package still identifies the right device (G985F) and uses dtbo_lte.img, or the LTE dtbo.img of an
isolated build. Outputs stay separate per target; an SM-G985F extraction is not required. The six
suites and the full dry run `./build.sh y2slte --dry-run` passed. The synthetic package checked the
shared base and the specific overlay; full record in AGENTS.md. Real compatibility on the LTE was
not tested.

## Update — ABI64 and APEX (15/11/2026)

The `vendor/64-bit only ABI` and `odm/64-bit only ABI` modules were created, priority 15 on both
targets: arm64 ABI, empty abilist32, zygote64 and dex2oat64 in the vendor, keeping the native ARM32
drivers. Inspecting 40 APEX/CAPEX confirmed lib32 in 14 of them and an ELF32 linker in the runtime;
the Samsung VNDK v30 is still needed. The DT_NEEDED search found ELF32 candidates, without
validating namespaces/symbols or HALs at runtime. See [analysis and limitations](docs/abi64-apex.md).
The port test was extended with the real modules and synthetic bases on both targets; no
application to the real port, flash or device test in this delivery. Bash syntax and the full port
suite passed, including the new ABI64 cases.

## Fix — Dalvik ARM properties preserved (15/11/2026)

By the user's explicit guidance, do not change or remove `dalvik.vm.isa.arm.variant` and
`dalvik.vm.isa.arm.features`: that may cause boot problems. The exclusions were removed from the
vendor ABI64 module; the test requires the original values on both targets and on reapplication.
This fix replaces the removal recorded in the previous delivery. No application to the real port.
Syntax validation and the full port suite passed with the required preservation.

## Update — Samsung vbmeta preserved (15/11/2026)

The package default changed to flags=3: scripts/patch_vbmeta.sh adapts UN1CA's logic (Salvo
Giangreco, GPL-3.0-or-later, authorship/origin in the header), as in the ShitStockModOrSomething
fork. It only changes byte 123 of the Samsung vbmeta to 03, without re-signing: the original
signature is invalid after the change, the bootloader must be unlocked. scripts/avb.sh
verify-images checks the footers one by one, without claiming coherence with the old descriptors.
--avb-flags 0/1/2 stays as an explicit experiment; it replaces the previous signed default with
flags=0. Syntax and the patch/package/build tests passed, as did the generation with the real stock
and the check of the real ODM footer. Old AP not updated, no flash or new boot. Details and limits
in docs/packages.md.

## Authorized vbmeta flash (15/11/2026)

`out/flash/y2slte/vbmeta.img` was created from the Samsung stock, with only byte 123 changed to
flags=3, checked through the hashes of the other ranges. Flashed with Heimdall 2.1.0 only to
VBMETA, with `--no-reboot`, without sudo: return 0 and `VBMETA upload successful`. Log and SHA-256
in `out/flash/y2slte/`. Boot still unconfirmed; old packages must be redone so they do not
reinstall the previous vbmeta.

## Update — temporary debugging (15/11/2026)

The system/Temporary debugging module is enabled for y2s/y2slte: ro.debuggable=1 and
ro.adb.secure=0 in system/system/build.prop, priority 15 and SIGN=false. It does not change
ro.secure, USB or network ADB. Disable it with ENABLED=false and redo the stages from patches after
the diagnosis. The synthetic tests include both targets and reapplication; no application to the
real port or adbd test on the device. README and port/README document usage and removal. Bash
syntax and the full port suite passed with the new debugging cases.

## Collection in TWRP after the splash (15/11/2026)

Logs collected through ADB, read-only, in out/logs/boot-20261115-132739/: last_kmsg (bootloader),
first_kmsg/sec_log (TWRP kernel 4.19.87 from 2022), reset_summary/reason, recovery, dmesg/logcat and
context. Empty pstore. No preserved HyOS990 kernel panic was identified; the bootloader AVB messages
go on until Starting kernel and do not establish a root cause. No reboot/flash or functional fix;
see the collection README and AGENTS.

## Output sharing the partition (15/11/2026)

../ShitStockModOrSomething/out, empty before, is now a relative link to
../HyOS990/out/shitstockmod. That uses the out partition with tools and outputs in their own
subdirectory; kernel in out/shitstockmod/kernel_tmp-exynos990/. Canonical destination and writing
through the link checked, temporary removed. No build started; README and AGENTS updated.

## Migration to ExtremeKRNL and new collection (15/11/2026)

The kernel stage now uses ExtremeKRNL/ExtremeXT fork At30c commit 50782bcd and all the patches of
StockMod 761303b7 (33 kernel + 1 KernelSU), kept with authorship and hashes. Preparation derived
in scripts/extremekrnl.sh (Salvo Giangreco, GPL-3.0-or-later); URL/commits in the central catalog.
KernelSU pinned to legacy e5f5ec9 because the old gitlink a54e4fa does not accept the imported
module_rc patch. The Image uses the y2s/ksu/ksu_manual configuration; LTE swaps the device trees.
System LLVM, original tables and Samsung boot with the port ramdisk/fstab. The previous CIP kept;
the old fragment not applied by default. An incomplete kernel marker blocks package; provenance
origin.txt and hashes in the complete outputs. Real preparation/config done and a partial build
interrupted; the user waived the build, which was not resumed. No new full kernel, flash or
validated boot. Tests use a simulated make. Details in docs/kernel-extremekrnl.md and AGENTS. New
collection in TWRP in out/logs/boot-20261115-135334/, including four fstab files; the one generated
by TWRP lists EROFS. Empty pstore and no panic of the port kernel identified.

## Update — fatal failures to recovery (15/11/2026)

The system/Failures to recovery module enabled on both targets (priority 1000): reboot_on_failure
becomes reboot,recovery with the reasons kept; critical receives target=recovery. A marker in
system/etc/hyos990 makes package add androidboot.init_fatal_reboot_target=recovery and
androidboot.init_fatal_panic=false to the boot, with bootimg.sh honoring the v2 cmdline/extra_cmdline
and keeping other arguments. It does not change normal reboots, compressed binaries/APEXes, kernel
panics or the bootloader; do not promise coverage of every failure. Synthetic tests in
tests/test_recovery_failures.sh and test_package; no kernel built or flash. Usage/removal in
port/README.md and docs/packages.md; AGENTS has the full record. Syntax and the recovery route,
package and build tests passed, without a real build.

## Original Clang and cleanup (15/11/2026)

The kernel now uses only the Android Clang/LLVM 14 r450784d from the original package of the
ExtremeKRNL tree, including HOSTCC/HOSTCXX. Installed in out/tools/kernel/clang-r450784d by the
deps stage; single catalog entry with URL/SHA-256, a receipt of files/links and a runtime check,
without a system fallback. x86_64-only package. Hash computed on the first HTTPS download; there
was no independent published checksum. Previous kernel objects and images in
build/build-extremekrnl/out/legacy-cip were sent to the trash (space still in use),
sources/logs/patches/AP kept. Do not build without a new request; the tests of this change are
simulated. Details in AGENTS and docs/kernel-extremekrnl.md. Original package installed: Android
build 8490178, clang/LLD 14.0.6 (r450784d), confirmed by the real executables; install without
apt/sudo, without building the kernel. Syntax and the kernel/dependency/build tests passed; real
reuse of the install and check-deps (37 present) confirmed. Empty kernel output.

Collection on 15/11/2026 with manual entry into TWRP: logs kept in
`out/logs/boot-20261115-recovery-manual/`; empty pstore, bootloader last_kmsg, recovery 4.19.87
first_kmsg/sec_log, reset_reason RPON. `/data` mounted with only media, without
bootstat/dropbox/tombstones. No conclusive evidence of the HyperOS failure. Read-only query, no
reboot/flash; details in `docs/rescueparty-fastboot.md` and AGENTS.md.

Native tracing on 15/11/2026: BOOT read from the device confirms the fatal-to-recovery parameters
and a Samsung init with a SHA identical to the analysis. The Samsung InitAborter calls abort; the
HyperOS InitAborter calls InitFatalReboot and RebootSystem, with a configurable target (default
bootloader). Service::Reap can also set a fatal target; the loose RC files analyzed already use
recovery. Still no proven runtime trigger. The installed fstab still has fileencryption=ice.
Artifacts in `out/analysis/fastboot-20261115/`, details in `docs/rescueparty-fastboot.md`. Only
reading/analysis and documentation, without patch, build, reboot or flash.

Log comparison on 15/11/2026: `docs/kernel-xiaomi-hyperos.md` now compares the MiCode
`popsicle-w-oss` branch with ExtremeKRNL. printk/kmsg and ramoops are a common base; Xiaomi uses the
mtdoops/printk_enhance/bootmonitor extensions, Samsung uses sec_debug/debug-snapshot. The donor
modules were checked (mtdoops vermagic 6.12.69), without binary compatibility with 4.19. The
Samsung first_kmsg is zeroed at init; local pstore of 32 KiB split into record/pmsg, without
console_size; the recovery dmesg recorded the backend and an invalid signature. No functional
change or boot test made; the fastboot cause still unconfirmed.

Collection constraint reported on 15/11/2026: worn Power button; the user goes through Download and
flashes the CSC cache to enter TWRP, as on ShitStockMod. The existing last_kmsg shows the
DINFOM/RAMBASE cleanup in Download and an incompatible SDN magic on the next boot; it does not prove
where the port log was lost nor blame the Xiaomi base/cache. The 33 kernel patches are still
identical to the neighbor project's; the StockMod build in out is empty and does not allow comparing
the effective BOOT. Details in `docs/rescueparty-fastboot.md`. No write/reboot made.

Reboot patch implemented on 15/11/2026: our own series `patches/kernel/extremekrnl/hyos990/`, with a
separate manifest and GPL-2.0; applied after the 33 imported patches, intact. The Samsung/Exynos
drivers normalize bootloader/fastboot/bl/fb and recovery with reasons after a comma to recovery.
Download stays available; panic/watchdog and autonomous bootloader decisions are not covered. The
preparer migrates only an intact old receipt; the real tree is already prepared, rerun checked.
The kernel records the new manifest in origin.txt. C test of both pieces, simulated kernel,
dependencies, syntax and patch check passed. No full build or flash: the current BOOT/AP do not
include the change yet. README and the diagnosis detail the limits and the command to rebuild.

Update on 15/11/2026: scripts/kernel.sh started running ExtremeKRNL's build.sh (our own patch 0002):
y2s/KernelSU generates Image+boot with its own ramdisk; the LTE call only dtbs. It keeps the
orchestration options and checks the Image/DTB inside the boot. package requires and adapts that
boot, without restoring the Samsung ramdisk; it applies fstab/recovery/AVB. --stock-boot stays only
for compatibility with a warning. The catalog installs native extreme-mkbootimg/extreme-mkdtimg
pinned by commit/hash; real install finished without sudo, 44 dependencies ready.
Kernel/package/build/dependency tests and syntax passed, plus a rehearsal of the native script with
a simulated make and real packagers, a synthetic Image and a checked ramdisk. No full kernel built,
new real AP or flash. Origin/licenses and procedure documented in the README, docs/packages and the
series README.

Real collection after the patch succeeded on 15/11/2026:
out/logs/boot-20261115-recovery-patch.qTUkeL, last_kmsg preserved the port failure. EROFS mounts
including system_ext; the precompiled SELinux diverges, secilc fails to open
/system/etc/selinux/mapping/30.0.cil and exits 255. SetupSelinux triggers
InitAborter/InitFatalReboot(signal 6), before the framework. The kernel receives bootloader; the log
confirms the bootloader -> recovery patch and sec_reboot(0,recovery). Immediate cause diagnosed, not
RescueParty/panic; there was no SELinux patch in this delivery. Read-only collection and
documentation, no flash/reboot. Details in docs/rescueparty-fastboot.md.

CIL filter implemented on 15/11/2026: scripts/filter_cil.sh and the system/SELinux VNDK
compatibility module, both targets. Selection by the vendor ro.vndk.version, checked against
plat_sepolicy_vers.txt; without pinning 30. The parser keeps the expressions referenced in
vendor/odm and auxiliaries, rejects unknown formats. Applied to the real y2slte port: Samsung
30.0.cil from 2,197 -> 2,194 expressions, 3 unreferenced declarations removed; original kept and
metadata recorded. The synthetic test uses VNDK 31 and passed, including comments/strings,
multiline, ODM and failures without overwriting; syntax validated. No full semantic build,
images/package or flash. Further SELinux errors may still exist. README/port/diagnosis/AGENTS
updated. Final check of the filter: the full port and dependency suites also passed; mapping
generated with uid/gid 0:0, mode 0644 and context system_file.

Heimdall (15/11/2026): the v2.1.0 SendFile code transports bytes, without requiring only sparse or
expanding it. The chat recommendation to necessarily convert userdata/cache to raw was corrected:
keep the generated sparse and drop LZ4. There was no flash validation of those images; the Samsung
receiver decides compatibility. Source and limits in docs/packages.md.

New collection after the splash (15/11/2026): out/logs/boot-20261115-splash.wlDpUx. Device already
in recovery; read-only ADB. Last_kmsg ~84 KiB contains bootloader/Download/DINFOM-RAMBASE
cleanup/incompatible SDN magic; first_kmsg and sec_log are TWRP 4.19.87. Empty pstore, RPON and no
user logs in the mounted data. It did not preserve the port error; the cause of this attempt was
not diagnosed, without automatically attributing it to the earlier SELinux. No reboot/flash/
functional change.

Check after noting the old error (15/11/2026): system read from the device, the mapping 30.0.cil has
the same hash as port/system.img (e95dc059...506d7c), plat_sepolicy also matches. The previously
missing file is already in the installed partition; do not attribute the current splash to the
same error. Apt secilc 3.9-1 extracted in out/tools/testes/secilc-apt and registered in the tests
group: it does not recognize Android's functionfs_seclabel. An exploratory copy removing only that
policycap compiled the CIL set with the filtered mapping, code 0; it is not an Android validation or
a firmware artifact. No real policy/image/device changed. Documentation and dependency tests
updated; logs in out/analysis/selinux-vndk/verificacao.

## Update — autonomous kernel collection on CACHE

Our own ExtremeKRNL patch 0003 implements a kernel task (first attempt after 1 second, then every
30 seconds) and a collection before a normal reboot/shutdown. Four slots per boot in
/cache/hyos990-logs, printk/proc/pstore with limits, fsync; CACHE located through GPT and mounted
ext4 by the kernel. No Android service, RC or proc trigger. The system/Persistent logs on cache
module only prepares the real /cache point and was applied to the LTE port. Ramoops 32 KiB now
split into 16 KiB record, 8 KiB console and 8 KiB pmsg; an old recovery may not read the layout. See
docs/kernel-logs-cache.md: panic does not write VFS, flashing CACHE erases the copies, no guarantee
against a hang/abrupt reset. The module test passed on both targets; three C objects compiled with
the original clang, no Image/boot/AP/flash. Persistence on the device pending. The preparer
migrates a checked 0001+0002 receipt.

## Update — DATA and object reuse

Patch 0004 adds a kernel copy in /data/hyos990-logs, independent of CACHE, with its own four slots,
only if DATA is already mounted ext4/F2FS. It does not mount, unlock or format DATA; Format Data
erases the copy. Patch 0005 and kernel.sh keep the shared checked configuration and separate the
LTE DTBO objects into build-extremekrnl/<target>-dtbo-lte; before, LTE switched the configuration
in the same directory, invalidating dependencies. The preparer recognizes intact prefixes of the
manifest to migrate without deleting changes. Tests with a simulated build check distinct
directories and a second run without calling the build; the collector C object validated with the
original clang. No Image/boot/AP generated nor flash in this delivery.

## Update — ZIP when running only the kernel

build.sh with only the kernel stage calls package --format kernel after the images. The new format
does not require the partition images, but keeps the port fstab, signing and the AVB and stock
piece checks. package.sh stops skipping the ZIP with only the LTE overlay: it creates a ZIP
restricted to the target/model, with an assert before writing. With both overlays it keeps the
universal one. Without writing userdata/cache/vbmeta in the ZIP. Package tests extended with an
isolated LTE without images and a check of the Edify.

## Fix — CACHE independent of the link in the ROM

An ADB check confirmed the installed Image is identical to the local one and contains the
collector; the metadata of the installed system shows /cache as a symlink, refused by the previous
code. Patch 0006 mounts CACHE in /dev/.hyos990-cache-root created by the kernel, without depending
on updating system. In recovery, /cache/hyos990-logs shows up. DATA stays conditional on the mount.
C object checked with the original clang; no full kernel, new package or flash. Persistence requires
a new test.

## Second check — missing logs and patch 0007

Collection out/logs/verificacao-cache-data-20261115.2GxUMI: CACHE/DATA mounted in recovery, without
directories, empty pstore. Installed Image SHA equal to the local
56b75839231144c5004e1efaf65dfac4ec91c6468419a261f341ae6e350b2c39 with patch 0006. The buffers did not
preserve the collector error; the exact cause remains unknown. Patch 0007 fixes following the PID 1
mount namespace (nsproxy with protected references) and retries every second until the first copy;
then 30 seconds. It adds a start diagnostic and a limited destination/errno. Only the C object
compiled; no full kernel, new ZIP, reboot or flash.

## Thorough audit of the collector — patch 0008

See docs/kernel-logs-audit.md. Fixed I/O/mutex in the reboot caller (now a request to the task and
a 3 s deadline), the kthread's initial credentials (override with the referenced PID 1 credentials
and revert; does not disable SELinux), the lack of its own pstore mount, loss of a copy through
truncation and ignored fsync errors. Writing to a root:0600 regular/single-link temporary, then
rename and fsync; root:0700 directories checked, 4 MiB margin, I/O progress validated, missing
sources/failures in the snapshot. A new test compiles the real C functions with a simulated
VFS/wait; kernel objects compiled with the original clang. No Image, ZIP, flash or physical test. A
single collector may still hang on I/O and leave DATA without an attempt; reboot waits only 3 s.
Atomicity per file, not per slot; the temporaries increase usage beyond the ~33 MiB published per
destination.

## 60-second kernel timer

The user corrected the initial idea to start before /init, and reduced the deadline to 1 minute.
Patch 0009 starts a thread in kernel_init_freeable after workqueue_init, before the driver
initcalls; it uses boottime since the kernel started. Without confirmation at 60 seconds,
kernel_restart("recovery") requests a limited log collection and reboots. An atomic state settles
confirmation/expiry. The system/Boot timer module (920) confirms sys.boot_completed through proc,
with the genfscon proc_panic already writable by init. The system must be installed too; only the
kernel on an old ROM causes recovery even if the boot finishes. hyos.boot_timeout 0 disables,
1..3600 changes the deadline; the recognized recovery/charger/download modes are excluded. Real
tests of the C functions with a simulated clock/reboot and the build of both objects passed; module
applied to the LTE port. No full kernel, new ZIP, flash or reboot. See docs/boot-timer.md and the
limits on hard locks, very early resets and first boots longer than 60 seconds.

## Fix — temporary collision in packaging

Error reported in truncate of .work/.recovery.XXXXXX/cache.raw.img. package.sh used a shared .work
and deleted it without a lock, allowing removal during another run. It now locks per destination
(.package.lock), creates an exclusive .work.XXXXXX, keeps failures with a diagnostic path and only
cleans its own directory on success. recovery_images.sh also locks per destination and checks the
refusal to overwrite after the lock. The catalog declares flock for both and mktemp/readlink for
package (apt already present). A deterministic test of two simultaneous runs and real images
passed. No new AP/kernel/flash; repeating only package reuses images. The cause of the collision is
demonstrable in the code, but it was not proven retroactively which process removed the reported
directory.

## First real logs on CACHE and patch 0010

The user confirmed CACHE, not DATA. Collection out/logs/cache-confirmada-20261115.Ssh6Ap preserves a
real slot-0 and a last_kmsg with CACHE/pstore EACCES -13 in the attempts at 33/60 s and DATA ENODEV
-19. Timer expiry at 60.425 s and recovery confirmed. A collector bug was found: the private mkdir
required 0700 even after mounting, when it sees the mode of the ext4/pstore root. Patch 0010 checks
the mount before that mkdir; root:0700 stays required only on the underlying point and on the log
directories. A new C test checks reuse/refusal of the wrong filesystem and a missing mount; object
built, no Image/ZIP/flash. DATA pending: there was no valid mount in the collector's context;
mounting in TWRP does not prove the Android one.

## Splash diagnosis — waiting for TEEGRIS

See docs/splash-teegris-diagnosis.md. The last_kmsg collected in
out/logs/diagnostico-splash-20261115.0SUGit is the same boot already preserved in the previous
collection; it does not validate a later run of 0010. The last post-fs action
init.exynos990.rc:374 starts tz_service; /vendor/bin/tzdaemon exits with status 1 every 5 s. The
block waits for vendor.tzdaemon=Ready and does not move on to late-fs. DATA is latemount, which
explains the collector's ENODEV. The timer recovery at 60 s is a consequence. The internal reason
of the daemon exit is still unknown; the ELF is AArch64, not 32-bit. No functional patch, daemon
run, build or flash in this analysis.

## Authorized test — without the TEEGRIS waits

The user asked to remove the wait. The vendor/Skip TEEGRIS waits module (30, y2s/y2slte,
SIGN=false) removes only wait_for_prop vendor.tzdaemon Ready and vendor.tzts_daemon Ready from the
RC files, with a diagnostic comment; it keeps the services, other waits and existing properties.
Applied to the LTE port, including init.exynos990.rc and teegris_v4.rc. tests/test_teegris_wait.sh
passed on both targets with reapplication. No kernel, images/package or flash; the user should
generate images package. It does not fix tzdaemon, and TEEGRIS.loaded does not prove readiness.
(That module was later removed and replaced by vendor/Restore TEEGRIS waits.)

## New test after removing the TEEGRIS waits

Collection out/logs/apos-teegris-20261115.0bDy9E: the boot advanced, DATA F2FS mounted
successfully at 11.282 s. Next stop: synchronous exec vdc keymaster earlyBootEnded, pid 6545 since
11.315 s, without finishing until the timer. Servicemanager does not find
android.security.maintenance; keystore2 was started at 10.911 s, but the interface is not available.
tz_service still status 1. The TEE/Keymaster chain is a hypothesis, not a proven internal cause. No
additional wait removed in this analysis. The DATA collector now gets EACCES (-13), different from
the previous ENODEV. No flash/build.

## Cause of tzdaemon found in the Xiaomi report

Bugreport kept in cache/mqsas/UnhealthyBootLog, copied to out/analysis/tzdaemon-20261115.AsKiWN:
tzdaemon prints Can't open /dev/tzdev: Permission denied and Exiting, repeatedly. Service UID
system. The mode rule 0666 system:system exists in vendor/ueventd.rc:291, but system/etc/ueventd.rc
imports vendor/etc/ueventd.rc, which does not exist. Last_kmsg confirms the failure to read that
path (and ODM) at 4.314 s. The indicated fix is importing the legacy file at the modern path; not
implemented in this investigation yet. No daemon/chmod/flash was run. SELinux may need a separate
analysis after fixing the import.

## Copy of the original ueventd at the etc path

The user asked for a copy, not an import: the vendor/ueventd configuration module (25, y2s/y2slte,
SIGN=false) copies vendor/ueventd.rc in full to vendor/etc/ueventd.rc, mode 0644, keeping the
original/rules. Applied to the LTE port; test of both targets, identity, preservation,
reapplication and missing source passed. Generate images package to install. No
kernel/images/ZIP/flash in this delivery; the effective reading of the file and TEE readiness still
pending.

## 16/11/2026 — Boot advances, SurfaceFlinger and audio abort

See docs/graphics-diagnosis-20261116.md, collection apos-ueventd-20261116.vCOaXz. Ueventd now reads
vendor/etc; vdc earlyBootEnded exits with status 0 at 16.231 s. The current bootlog shows tzdaemon
talking to the root TA; the copied Xiaomi bugreport is old, do not use its EACCES as a new event.
Zygote/services arrive around 48 s. Tombstone_01: SF SIGABRT
RefreshRateSelector::updateDisplayModes, No matching frame rate modes for primary range. Audio
tombstones 00/02: SIGSEGV null in AudioFlinger::onFirstRef. The 60 s timer interrupts ~12 s after
the advanced phases. The cause of the mode selection still requires HWC/config/library; no
functional patch.

## 16/11/2026 — Audio compatibility

See docs/audio-compatibility-hyperos-s20.md. Nezha uses AIDL V3 audio and Qualcomm PAL/AGM; the S20+
registers HIDL 5.0 audio/effects. The current HyperOS framework ships libaudiohal 6/7/7.1/aidl
without 5.0. The bootlog confirms the Samsung 5.0 registration and the audioserver FactoryHal
looking for higher/AIDL interfaces, Found no HAL version main(Device/Effect) null null, followed by
null in AudioFlinger::onFirstRef. Keep the Samsung drivers; it requires a real framework/HAL
adaptation, not copying Qualcomm or renaming versions. Only local ELF/manifest/log analysis, no
patch/build/flash.

## Audio review: symlinks and binder_ndk

The user asked to examine symlinks, libbinder_ndk and the acceptance of Samsung HIDL. No broken
link found in the audio/binder components examined; they are real ELFs. binder_ndk is mapped in
audioserver and exports AServiceManager_isDeclared LIBBINDER_NDK31, required by libaudiohal; no
matching linker error. The Samsung audio.service is ARM32 and depends on libbinder/libhidlbase, not
binder_ndk directly. The HIDL 5 registration only proves loading/registration; the framework still
does not select 5.0. The local Samsung stock includes libaudiohal@5.0, HyperOS does not. Do not
create symlinks/rename or copy an old library without checking the C++ ABI.
docs/audio-compatibility-hyperos-s20.md extended; no functional patch or flash.

## 19/11/2026 — Fastboot, Composer and KernelSU-Next v3.4.0-legacy

Init failures, fatal RCs and the kernel timer now reboot into fastboot (`bootloader`; patch
`0013`, `system/Failures to fastboot` module; reverted on 26/11/2026 at the user's request:
ExtremeKRNL `0023`, LineageOS kernel `0011` and `system/Failures to recovery` send failures,
the timer and `bootloader`/`fastboot` requests to recovery). The black screen with GPU composition came from the
client target being delivered before `validate` (the Exynos HWC discards it); the Composer3 bridge
now delivers it before accept/present. The kernel uses KernelSU-Next `v3.4.0-legacy` (UAPI 4, code
33294, matching Manager v3.4.0), in its own tree, without changing the KernelSU code. y2slte images
redone at 04:53; no package, flash or device test. Google login still without a cause. Details in
`AGENTS.md`.

On 29/11 the 0.2.0 build (private keys, authenticated ADB) booted encrypted after a bootloop caused by the recovery's `ro.boot.slot_suffix` doubling the partition names (`system_a_a`); `package.sh` now refuses that case and OrangeFox_y2s deletes the property after start-up (not tested). The Updater "install and erase" modes were studied and left as a future addition (`docs/ota-updater.md`).
On 29/11 the HyperOS "enable eSIM" switch failed on the LineageOS base (TeleService used a Qualcomm NV hook), leaving the LPA disabled and the eSIM shown as a physical SIM; `system/TeleService on the Samsung RIL` and a `hyos_esim` property-name fix were validated live (`docs/ims-esim.md`).
On 30/11 a full SELinux sweep (1117 denials) became `vendor/HyperOS SELinux access on LineageOS` (38 rules) and `vendor/Xiaomi rescue partition on prism` (/mnt/rescue on the Samsung prism partition, formatted once). `product/Signature permission allowlist` gives the Xiaomi data-app apps their signature permissions back (the recorder records again). `system/Surface generation after disconnect` (a libgui nop) ends the Pinterest freezes caused by the OMX surface switch. `system_ext/Keep a disabled SIM disabled` stops DefaultSimManager from re-enabling the physical SIM at boot. All of them were validated on the device with 0.2.2 (installed through the Updater, booted, prism mounted on /mnt/rescue, SIM kept disabled). 0.2.2 was published (full package only) and the beta opened: public source repo `At30c/HyOS990` (GPL-3.0, Issues for bug reports) and `docs/beta-status.md`. See `docs/selinux-sweep-20261130.md`.
On 01/12/2026 a TEE-less loader kernel (`lineage_kernel.sh --loader`, `configs/kernel/lineage/loader.config`, patches `0021`/`0022`) made the ShitBootloader kexec boot work on the device: loader in `boot`, real kernel kexec'd from a slot image on CACHE, with TEEGRIS, screen, PIN and the rest working (the earlier full-kernel kexec failed because the secure world initializes once per physical boot). Since the same day the slot images live on prism (`/mnt/rescue/hyos990-boot`): the images stage builds them (`scripts/kernel_slot.sh`, `port/system/Kernel slots for the ShitBootloader`), the recovery zip flashes the loader and the slot `_a` image, and the A/B OTA postinstall (`payload_packer` patch `0003`) writes the new slot kernel. Details in AGENTS.
On 01/12/2026 the builder gained platforms and devices (`devices/<device>/device.conf`, `platforms/<platform>/platform.conf`, `scripts/device.sh`, `./build.sh --list-devices`, module layers base → platform → device with `PLATFORMS=`); phase 1, verified identical for y2slte. Phase 2 (02/12): 34 modules moved to `platforms/exynos990/port/`, 6 to `devices/y2s/port/` (y2slte has `INHERITS=y2s`), 28 HyperOS modules stay in `port/`; module scripts use `HYOS_ROOT_DIR`; same port plan and same image contents (only stamps and zip times). Phase 3 (02/12): hardware values are `device.conf`/`platform.conf` keys (panel, density, FOD, model, rescue partition), expanded in `props.txt` and hashed per module; panel density, resolution switch and fingerprint position moved to the platform layer (device layer keeps 3 hand-tuned modules); same image contents. Guide in `docs/porting.md` (LineageOS kernel and vendor preferred). Phase 4 (03/12): device kernel patches (`KERNEL_DEVICE_PATCHES`, own worktree), `MAINTAINER`/`MAINTAINER_CONTACT` keys (`--list-devices`, `ro.hyos.maintainer`), one kernel ZIP per device (universal S20+ ZIP and `DTBO_NAME` removed: each device has its own Image), platform key `VENDOR_FSTAB`; the builder is open to new devices. Same day: partition keys in `device.conf` (`PARTITION_SCHEME` dynamic/legacy, `AB` virtual/none, only dynamic + virtual built; `PARTITIONS`; super layout and AVB inputs moved from the platform), hardware keys `NFC_CHIP`/`HAPTICS`/`ESIM_SLOT` (+ `FOD_SENSOR`) turning modules on with `REQUIRES=`, and `devices/<device>/AGENTS.md` per device; same module plan for y2s/y2slte.
On 01/12/2026 `port/system/No 2G on the SIMs` removes 2G from both slots at every boot (the eSIM lost service again because the setting is per subscription id); script tested live, not built yet.
On 29/11/2026 the Samsung firmware was removed from the build at the user's request: one vendor base (LineageOS 24.0 y2s) and one kernel (LineageOS + `patches/kernel/lineage`), Samsung-only modules/scripts/tests deleted, fixed Samsung inputs in `configs/avb/` and `configs/samsung-stock/`, out/ cleaned to 129 GB free; 21/21 test suites pass and a real build from base gave the same image contents as 0.2.1. Details in AGENTS.
On 01/12/2026 the 0.2.3 update failed at "Optimizing system": the A/B postinstall `hyos_kernel_slot` was labeled `system_file`, which update_engine cannot execute (exit 127); it is now `postinstall_exec`, and it only warns when the old system's policy (0.2.2) denies the prism write. 0.2.4 carries the fix, with the 0.2.2 incremental base rebuilt from slot `_a` of the phone (`docs/ota-updater.md`). Tested on the device the same day: the incremental applied, the postinstall ran and warned, `boot_b.img` copied by hand, booted slot `_b` with 0.2.4 and merged; published on 02/12 as the latest OTA (full + incremental from 0.2.2).
On 02/12/2026 the ShitBootloader loader gained a kernel rollback (the kernel trial passed on the device the same day: two simulated failed boots, `boot` restored and checked, normal boot; slot rollback still untested): after 2 failed boots an unconfirmed slot rolls back to the other one, and a kernel trial (`/cache/shitbootloader/kernel_trial`) rewrites `boot` from a prism backup with a byte check; kernel patch `0023` makes the automatic failures of a kernel started by the loader restart normally, and `system/Failures to recovery` now asks for `bootloader` (the kernel decides). Next: the slot rollback test with an A/B OTA, then the 0.2.5 OTA that installs the loader.
On 02/12/2026 (0.2.5, tested on the device the same day: OTA applied, postinstall wrote the slot kernel, the automatic install refused because `/cache` needs the `cache` group, fixed in the RC but not rebuilt; trial and kexec passed with a manual run): the system carries the loader (`system/etc/hyos990/loader.img`) and `hyos_rescue.sh loader` installs it in `boot` after a confirmed boot of the active slot (backup on prism `boot_prev.img`, kernel trial, read-back check), so OTA-updated devices get the ShitBootloader; it also fixes `hyos_rescue.sh kernel-slot`, which never ran (`toybox_vendor` has no `getprop`; the slot now comes from `/proc/cmdline`). See `docs/ota-updater.md`.
On 02/12/2026 2G came back on the eSIM: HyperOS rewrites the user network-type reason from `preferred_network_mode<N>` (with GSM) at phone restarts and SIM events; `system/No 2G on the SIMs` now sets the AOSP ENABLE_2G reason through `service call phone` (codes read from `framework.jar` at build). Tested live (eSIM back on LTE), goes into 0.2.5.
On 02/12/2026 the HyperOS camera app work started: `modules/exynos990/camera` (camera.unihal wrapper over the Samsung HAL3 module, Xiaomi vendor tags from `/vendor/etc/hyos_camera.conf`, `scripts/camera_build.sh`) gives the app its lens roles and output sizes (tested live: front camera and lenses work), but photos still depend on the Xiaomi post-processing (MIVI); options and state in `docs/camera-hyperos.md`, not in the port. On 03/12 an app patch (JPEG from the Samsung ISP, 4032x3024) and a logical SAT camera were tested live; the user paused the adaptation (lens switches froze ~1 s; hidden Samsung logical cameras 20/21/23 noted for a resumption).
On 03/12/2026 a battery check found `traced` (no AF_VSOCK) and the Xiaomi `iorapd` (no `/dev/iorap_dev`) restarting every ~5 s since boot: kernel patch `0024` (AF_VSOCK, tested: traced stable), `system_ext/No Xiaomi iorapd`, and `system_ext/SurfaceFlinger privacy mode cache` for the setPrivacyMode log spam (`docs/battery-20261203.md`).
On 03/12/2026 0.2.7 was published (full + incremental from 0.2.4; kernel repo synced with `0020`–`0025`): fingerprint and vibrator HALs, 2G fix, battery fixes, vsock kernel, D2TW low-power sensitivity (`0025`) and the HyperOS NFC service with `vendor/HyperOS NFC on the Samsung chip`; the last two untested on a device.
On 02/12/2026 two HyOS990 HALs were built (not tested on the device): the fingerprint HAL (`modules/exynos990/fingerprint`, LineageOS Samsung AIDL HAL + HyperOS finger events VENDOR 22/23 + `IXiaomiFingerprint` + sec_ts reader mode; `HyosFodTouch` removed from services.jar; `docs/fingerprint-hal.md`) and the vibrator HAL (`modules/exynos990/vibrator`, whole CS40L25 wavetable, AOSP effects, HyperOS ids, composition, table in `/vendor/etc/hyos_haptics.conf`; `product/HyperOS haptics`; `docs/vibrator-hal.md`). Tested on the device the same day with the 0.2.5 incremental: the fingerprint HAL fixed enrollment (and the touch animation), and the vibrator was calibrated with the user (CLICK 58, DOUBLE_CLICK 122, THUD 77, keyboard 9; table updated, not rebuilt at the user's request).
On 01/01/2027 the Galaxy S20 Ultra (`z3s`) joined the builder: `devices/z3s` inherits the S20+ calibration (same factory display values), with its own LineageOS vendor (20/12/2026 nightly), kernel fragment and the LineageOS vbmeta; the OrangeFox_y2s `z3s` variant fixes the missing touch of the y2s recovery on the Ultra; the first z3s ROM ZIP and that recovery are in the owner's Drive test folder (not tested; no tester yet).
On 01/01/2027 sunlight mode started turning on the Samsung mDNIe outdoor table: base module `system_ext/Sunlight mode outdoor contrast` sends `SCREEN_SUNLIGHT` to the DisplayFeature HAL, which writes the mDNIe `lux` (chain tested on the M21s; direct sun test pending; not in an image).
On 01/01/2027 the Game Turbo Wi-Fi low latency (competition mode) started working: base module `system_ext/Game Turbo Wi-Fi low latency` turns the Qualcomm supplicant request into the Android low latency mode of WifiLockManager (tested on the M21s in a game; not in an image).
On 01/01/2027 "Temperatura de cor" started working: the DisplayFeature HAL maps mode 23 to the mDNIe whiteRGB, and the Exynos 9611 kernel patch `0046` applies it outside the AUTO mode (tested on the M21s in the three schemes; S20+ to check; not in an image).
On 01/01/2027 the IMiCharge HAL stopped offering wireless charging where `device.conf` has no `WIRELESS_CHARGING=yes` (the M21s showed the reverse charging options) and the M21s battery protection limit started reaching the driver (`batt_full_capacity` chowned on boot); the M21s device features got a full review (`devices/f41/AGENTS.md`). Tested live, not built.
On 04/12/2026 0.2.8 was published (At30c/HyOS990-OTA, latest; full + incremental from 0.2.7): Dolby state across reboots, fingerprint calibration before enrolling (another fingerprint enrolls again), Wi-Fi SAE upgrade offload off (WPA3/transition networks connect). NFC was confirmed reading cards the same day (the first failures were a disconnected antenna on the test unit). The camera tele work resumed: plan to publish the Samsung HAL's hidden seamless zoom camera 20 as the SAT camera; `modules/exynos990/camera/tests/zoom_probe.c` is built and waits for a device run (`docs/camera-hyperos.md`).
On 04/12/2026 the MediaTek HyperOS 4 ROM of `rodin` was analyzed for the camera: the Xiaomi MIVI framework (provider, HAL core, policy, `libmialgoengine`) is SoC-neutral and meets the platform only through `getAdapterProviderInstance()` in `libmicamera_adapter` (MTK and Qualcomm each ship their own adapter; Qualcomm's wraps `camera.qcom.so` as HAL3). `misat` needs only OpenCL; APU and MTK ISP plugins do not port. (Corrected on 09/12/2026: the ArcSoft RAW HDR / super night / SR plugins were listed here as CPU/OpenCL, but they carry MediaTek NPU models embedded in their libraries, GPU binaries for a newer Mali driver and the `mtk_mm` heap, so they do not port; `docs/camera-hyperos.md`.) Path for the 990: our own Exynos adapter over the Samsung HAL3; the user chose it the same day and the whole chain is now mapped (ABI, structures, metadata, plugin loading and base class, the MTK-only `hwhalproc`/`hwproc`/`hwjpeg` plugins, stream configuration JSONs, mode graphs, vendor tags): the core accepts standard formats, so the S20+ gets its own YUV-only graphs, with JPEG through the Exynos `libhwjpeg`; the RAW plugins need a RAW → YUV step the Samsung HAL lacks. A second platform library, `libmialgoengine_custom.so` (engine buffer allocator, pruning), must be written too; keep `"Soc": "MTK"` in `mivisettings.json`; the core registers `IBGService` itself and adds two mock cameras. Runtime flow, system requirements, the adapter contract, every structure the adapter fills, the core-declared vendor tag sections and the rodin SELinux rules are documented. The ABI headers and the null adapter with its provider service were built and checked offline the same day (`scripts/micam_adapter_build.sh`, compile-time offsets, host vtable test, export/symbol audit); the device load test kit (`scripts/micam_test_kit.sh`, private overlay over /vendor and /odm, nothing written) is ready and waits for the phone. Step 3 followed the same day (not tested on the device): the adapter hands the Samsung HAL3 wide, front and ultra-wide cameras to the framework with their Xiaomi roles, 761 Xiaomi vendor tags (`hyos_micam.conf`), torch and status callbacks. Step 4 followed too: camera sessions over the Samsung camera3 devices, buffers imported through the vendor libui, and a session probe (`hyos_micam_probe`) in the test kit. Tested on the device the same day: the probe passed on the three cameras (60 frames each), and the MIVI stack loads with them once the service carries rodin's C `SetTaskProfiles` (`service/processgroup_compat.cpp`); with our stream configuration (`scripts/micam_stack.sh`: rodin's modes, only the YUV formats the Samsung HAL produces) the HyperOS camera app showed the preview and took a photo through MIVI (no post-processing yet), after the static Xiaomi tags without a value were dropped from `hyos_micam.conf`; a GraphicBuffer ABI crash (the core allocates rodin's 256 bytes) is fixed by loading rodin's libui in the service, not retested. The port module `vendor/Xiaomi MIVI camera` (disabled) replaces the LineageOS provider under the same service name; later the same day the adapter imported buffers on gralloc1, took the core's buffer_handle_t* buffers, held back its metadata-only first request and completed its delta settings with the HAL template, so the Samsung HAL runs, but the core stops after 11 requests and the preview stays dark (realtime plugins of step 5 suspected); later that night the core's logs were enabled (Mivi3LogLevel/LogGroups), mivistreamformat.json got the same format rewrite (the core picks the preview source by format) and the service fixed the engine's MediaTek fd index (MiaPlatformInfo instance exported as {1,1,0}), so the engine maps the buffers; on 05/12 our libmialgoengine_custom.so (MediaTek vtables, no-op pruning), the CPU-only engine plugins with graphs that bypass missing nodes (`scripts/micam_graphs.pl`), HAL buffer management declared to cameraserver (the core asks it for the app buffers; the adapter asks the core for the internal ones) and the cameraserver session tags (clientName) came in; with a kit-only compat mapper fix (real dma-buf size, the owner's decision for the port) the pipeline runs at ~26 fps without crashing, then the realtime signature tag (`com.xiaomi.mivi2.streaming.postSessionSig`) was declared, the engine picked SimplePreview, and with a test-only resize (kit-only memcpy copy calling the service's `hyos_micam_resize`) after mapping the write (the call is (output, input); the app sink is announced with stride 1472 but holds 1440) **the HyperOS camera app showed the live preview** on 05/12 (a real scaler plugin pending; the capture needs the master camera id, now sent as activePhysicalId in the results, untested; the photo graphs end in the software JPEG encoder and the full-size photo needs IBGService, so the port module rather than the kit); the Stable-C mapper now answers raw handles and gives the real DMA-BUF ALLOCATION_SIZE (`docs/aidl-graphics.md`), tested in the kit, not yet in an image. The first photo runs (05/12 night, kit) fixed the Samsung reprocessing stall (STILL_CAPTURE sent as PREVIEW), added companion preview buffers and the multi-frame source port 3 to the photo graphs; on 06/12 a test vendor image with the port module (the device's own vendor/odm plus the module, flashed through fastbootd) gave the **first photo saved by the HyperOS camera app through MIVI** (4032x3024, software JPEG, right colors) after three fixes: `platform_app_36` in the module's SELinux, the photo graphs read port 3 only, and NV21 to NV12 for the photo frames in the adapter (no post-processing yet). The same day the preview scaler left the kit: `service/scaler.cpp` (libyuv bilinear) called by rodin's memcpy plugin, which `scripts/micam_stack.sh` now patches, and `hyos_micam.conf` drops `xiaomi.performance.dump.enabled`, whose FPSChecker write on a buffer-only result made cameraserver close the device when the preview fell below 24 fps; the preview graphs also keep the app's realtime YUV stream in rodin's shape (source -> scaler -> virtualSinkbuffer -> scaler -> app preview sink: a realtime source feeds one node only, and a node output feeding a sink and a node got a sink buffer the memcpy plugin never wrote, which left the preview green), and the scaler runs in 4 parallel bands; tested on the device (odm 5c559d0f): live preview without dropped frames and photos saved with right colors. Post-processing (plan step 5) started the same day: the photo filter and watermark plugins (no MediaTek library) are in the stack and the snapshot graphs drop the Ultra HDR gain map branch that needs RAW HDR; the watermark needed two vendor tags typed int32 (the tag type tool missed primitive key classes), our `hyos_misys_service` (a minimal Xiaomi IMiSysImpl confined to /data/vendor/camera, through which the app copies the watermark layouts; the owner chose that restriction) and swjpegencode fed from the watermark's main output; tested on the device (vendor c5eb79f2, odm e22adb19): photos saved with the frame watermark. The owner's test then found focus, video, beauty, exposure and zoom broken; fixed the same day (bind-mount tested: zoom, tap to focus, beauty panel, video engine running): the adapter sends the HAL the accumulated settings (the core sends partial ones; zoom and exposure compensation reverted) and adds `afMode` to partial results (focus crash), the video modes' private stream gets `stream_prop` 17 and pass-through-only video graphs are collapsed so each sink gets a scaler, the scaler checks buffer layouts against their mapping (video crash), and `beautyVersion` 3 in the conf (beauty crash; no beauty effect until ArcSoft's plugins); vendor 6fe3e36d and odm d263e0da flashed; the owner's test of it: zoom up to 8x, 0.6x dead, video blurred without options. The video preview was fixed the same day by bind mount (not in an image): our engine library prunes the recording and snapshot sink scalers past `xiaomi.video.output.count` like rodin's MediaTek pruner, and every virtual sink gets an `AsdAsyncInstance0` memcpy terminal (the engine only accepts that name as a node without outputs); live video preview with the 1080/30 options; recording stops after ~3 s (preview buffers run out). Recording works since the same day (vendor 4aee346c flashed; 720p HEVC at 30 fps with audio, right colors): the adapter wraps the MIVI session's configureStreams so the recording stream is Exynos NV12M (0x105, the encoders' multi-plane input; the core's NV21 and a single-buffer 0x123 were refused), the mapper sizes its luma buffer and hands its chroma fd to the scaler (`hyos_mapper_nv12m_chroma`). The 60 fps option came the same day (bind-mount test, not in an image): the conf declares the app's Qualcomm-named custom HFR table (1080p60, 4K60) and the adapter adds the Samsung session key recordingMaxFps, without which the HAL sized its ISP buffers for 30 fps; 1080p60 recorded (598 frames in 10 s); the adapter waits for a returned buffer instead of failing a request the framework refuses a buffer for, which closed the camera about once a minute at 60 fps; 4K60 records at about 55 fps (frames dropped, phone at 84-90 °C). The tele zoom probe now links and opens the Samsung seamless zoom camera 20 (Samsung zoom 0.5x-30x), but its stream configuration is refused ("Invalid stream rotation", also on camera 0); unfinished (`docs/camera-hyperos.md`). Pending: zoom past 8x, the 0.6x camera, filter test, our own CPU `hwproc` (BSS, MFNR, scale). See `docs/micam-adapter.md`.
On 06/12/2026 the camera build stopped reading the full rodin extraction: `blobs/<device>/` holds only a recipe (`device-blob.conf`: CN/Global region, HyperOS version, package URL and MD5, vendor build and timestamp; `proprietary-files.txt`: files and SHA-256), and `scripts/blobs.sh fetch` gets the files into `out/blobs/<device>/`. By default a GitHub Actions run (`.github/workflows/blobs.yml`) downloads and extracts the package so the ROM is not downloaded on the user's PC; `--local` does it locally without FUSE. Modules declare `BLOBS=` (MIVI: `BLOBS=rodin`); no Xiaomi binary is committed (`docs/blobs.md`). The workflow passed on 07/12 (run 47746865638, 8 min, files identical to the local ones) after switching the package download to aria2c over several Xiaomi hosts: one connection was throttled to ~0.6 MB/s.
On 06/12/2026 the owner decided to move development to Windows (Windows-only apps): the builder runs in WSL2 Ubuntu, with the repository and out/ on the WSL ext4 filesystem and the phone through usbipd-win. `scripts/wsl_check.sh` (run by `build.sh` under WSL) refuses WSL1, Windows-drive paths and CRLF checkouts; `docs/windows-wsl2.md` lists the setup and what to carry over (release keys, the incremental OTA base). The 0.2.9 OTA is finished on Ubuntu first; nothing tested on Windows yet.
From 10/12 to 12/12/2026 the rear portrait mode was ported in the camera test kit (not in an image): our own capdepth and capbokeh plugins with rodin's ABI call nezha's depth and bokeh libraries, and the portrait preview, photo graph and session run end to end without crashes, but the photo has no blur: nezha's stereo depth and matting run only on Qualcomm's QNN runtime (its CPU backend refuses non-Qualcomm SoCs, not worked around). Paused by the owner on 12/12 (`docs/micam-portrait.md`). On 12/12 the Samsung seamless zoom camera 20 zooms to 16x in the HyperOS camera app without jumps (kit test, not in an image): the fusion plugin no longer crops (it cropped on top of the MIVI service scaler, ~30x look and jumps), and the scaler no longer writes past the app's buffer when its `/proc/self/maps` lookup misses (the app closed); lens switches still shift the framing, and one run froze the SoC (watchdog reset) during a switch, cause unknown (`docs/camera-hyperos.md`).
On 06/12/2026 0.2.9 was published (At30c/HyOS990-OTA, latest; full + incremental from 0.2.8): the Xiaomi MIVI camera app works (tested: preview, photos, focus, zoom to 8x, video 720p/1080p/4K at 30/60 fps; not yet: zoom past 8x (the 0.6x works, confirmed by the owner on 12/12), beauty, Xiaomi processing). On 06/12/2026 the first part of the Windows move was built (not yet run on Windows): `scripts/wsl_image.sh` makes our WSL distribution (`out/wsl/<v>/HyOS990-<v>.wsl`: official Ubuntu 26.04.1 repacked without root, user `hyos` without password and passwordless sudo, systemd, `hyos990-setup`) and `HyOS990-WSL-Setup.exe` (`modules/windows/wsl-installer`, Go) installs WSL when missing, imports the image and opens a window running `hyos990-setup` (packages, repository, `./build.sh deps`, VS Code). Tested under wine with a fake `wsl.exe`. Published as the pre-release `wsl-1` on At30c/HyOS990. On 07/12 `hyos990-setup` failed in `./build.sh deps` on a fresh distribution; fixed and verified there ("Missing or incompatible: none"): `secilc` apt entry, Android Clang pinned by the extracted tree digest (googlesource regenerates the tarball, new archive hash), `lld` for the erofs-utils build, and the orphan `scripts/bluetooth_sources.sh` removed.
On 25/12/2026 the owner moved every build to GitHub Actions, OTA included: `build.yml` (input `ota_base`, default `latest`) now also makes the incremental A/B OTA, its base rebuilt by `scripts/ota_base.sh` from the published full OTA of that version (no saved base needed), and collects the OTA from `out/ota` (the 0.4.1 artifact had none). The PC keeps device tests and small test images (`docs/ci.md`).
On 25/12/2026 the HyperOS boot splash came to the Samsung bootloader (`docs/splash-logo.md`, not tested on the device): the installers run `hyos_up_param` (modules/exynos990/up_param): the recovery ZIP right after boot and dtbo, the A/B OTA postinstall from the new system, and the vendor `hyos_splash` boot service only as the fallback for the update from 0.4.3. It replaces `logo.jpg` in the phone's own up_param with the Xiaomi splash (MI logo, "Powered by Android"; rendered at the panel size by `scripts/up_param_build.sh` from Wikimedia Commons vectors) and removes `svb_orange.jpg` and `booting_warning.jpg` (owner's choice), keeping the first original in prism; written by hand on the owner's S20+ and drawn by S-Boot. `scripts/blobs.sh firmware` takes files of the Samsung firmware tars on the runner (`blobs/y2s`: `BL:up_param.bin`).
On 25/12/2026 the vibrator HAL gained the Xiaomi `IVibratorExt` (`docs/vibrator-hal.md`, not in an image yet): HyperOS asks it from `IVibrator/vibratorfeature` (`ro.vendor.api_level` 29) for RichTap HE dynamic effects and amplitude/strength hints; the HAL now registers that instance, plays both encapsulated layouts on the CS40L25 (clicks by sharpness, continuous vibration following the curves) and applies the hints; tested live with a probe; `sys.haptic.dynamiceffect.richtap=true`.
On 08/12/2026 work started on the photo quality of the Xiaomi camera (single Samsung frames, no post-processing): our own CPU `com.xiaomi.plugin.hwproc` (`modules/exynos990/micam_adapter/plugins/hwproc`: BSS, tile alignment and ghost-rejecting multi-frame merge of the six YUV frames) replaces rodin's MediaTek one. It is built by `scripts/micam_adapter_build.sh` (host test: +5.8 dB, no ghost), installed by `scripts/micam_stack.sh`, and `scripts/micam_graphs.pl` keeps only the port-3 MFNR nodes (ten snapshot graphs change; preview and video graphs are identical). Tested on the device the same day (bind-mount kit, phone in WSL through usbipd-win): six frames per call, merged in 340–560 ms, much less low-light noise and no ghost. Fixes the same day: the plugin keeps the input's chroma order (swapping it for NV21 output ports swapped red and blue, owner's report), the graph rewrite now follows port 3 too (the first rear photo was saved as raw YUV), and the adapter drops Samsung conflicting camera ids that blocked MIVI mock camera 3 (full-size front photos were lost, also on 0.2.9). Front, rear and 0.6x photos are saved through the MFNR. Not in an image yet; zoom past 8x pending. See `docs/micam-adapter.md`.
On 08/12/2026 zoom through the Samsung seamless zoom camera 20 worked in the kit:
- our own fusion pass-through plugins (`modules/exynos990/camera/fusion`, both `libtriple*_interface.so`, reverse engineered, no Samsung blobs) show the master lens;
- the adapter's new `params` line calls the Samsung `set_parameters` extension, which starts the HAL plugin loader;
- the HAL picks ultra wide/wide/tele by the Samsung zoom ratio and crops up to 8x;
- tested with the session probe at 30 fps from 0.6x to 20x with `aeTargetFpsRange` fixed at 30 (otherwise `PIPE_SYNC` drops frames).
- past 8x the same day: the adapter exports the requested ratio (`hyos_micam_fusion_zoom`) and the plugin crops the rest with libyuv (tested at 15x and 30x, 30 fps, 11-16 ms per frame).
Pending: photos, MIVI integration, build/port; nothing is in an image (`docs/camera-hyperos.md`).
On 08/12/2026 the metadata interface of the rodin ArcSoft RAW plugins (RAW HDR, HDR anchor, super night, RAW SR) was mapped offline (`docs/micam-raw-plugins.md`): Android tags, 13 MTK vendor ids (names from the plugins' logs, types and scales from the loads) and 12 Xiaomi tags missing from `hyos_micam.conf`. The Samsung RAW16 already matches `RAW10_GRBG_16B`; the adapter must publish the black level (otherwise RAW HDR forces 256), and lens shading and noise need calibrating on the phone. Raw2Yuv goes on the Mali GPU first, the Exynos ISP later (owner decision). The adapter then got the conf statements `tag ... <id>`, `reserve`, `result` and `derive`. The MTK ids keep fixed ids; the Xiaomi section numbering skips them (it used to land on MTK `0x801e`/`0x8024`). The frame results carry black level 0, white level, CFA, sensor size, RAW bpp, gains (ISO × 10.24, ISP 1x) and the CCT. It is built and host-tested only, not tested on the device. Later the same day the wide camera was calibrated on the phone (new probe options `--rawcount`/`--iso`/`--exposure`, host tool `tests/raw_calibrate.c`). Black is 0 (clipped). Lens shading, from a lamp through paper at 0° and 180° with a radial fit, has corner gains R 1.84, G 1.79, B 1.86 and is in the conf for Samsung 0 and 20. Noise is S ≈ 1.7e-6 × ISO. On the phone, the result values load and the probe runs at 30 fps. The tele (Samsung 52, GRBG) followed: corner gains R 1.77, G 1.67, B 1.69, in the conf as `result 52`. The front (Samsung 1) followed. It was measured with the screen off, because the screen's light reached the paper. Its tilt is the camera's own (the same at 0° and 180°): green corners 1.66 on the left, 1.24 on the right. All maps now keep the tilt common to both orientations. The ultra wide (Samsung 2) followed, with more paper for its ~120° field. Its fall-off levels off past half the radius, so it uses the measured 0/180 map (geometric mean) instead of the radial fit; green corners 1.55–1.90. Every lens now has a map. Camera 20 then got per-lens values: the Samsung HAL names each frame's sensor in `samsung.android.control.runningPhysicalId` (not `activePhysicalId`), and the adapter adds that physical camera's `result` values (tested in the kit: wide → tele → wide maps on a zoom sweep, 29.6 fps, no errors). The Raw2Yuv core followed (`docs/micam-raw2yuv.md`): `plugins/hwproc/raw2yuv.h` with a CPU reference and an OpenCL backend (vendor `libOpenCL.so` via `dlopen`; Khronos OpenCL-Headers pinned in `scripts/dependencies.sh`). It applies our shading map, the frame's WB gains and colour transform, a Malvar-He-Cutler demosaic and a tone curve, and writes BT.601 NV21/NV12. The host test passes (56 dB). On the Mali-G77 a 12 MP frame takes 34–37 ms, against 281 ms on 8 CPU threads, with identical output. Colours match the Samsung ISP's for the same frame; the ISP has more contrast and a radial tone. Not yet in the `hwproc` plugin, the sessions or the graphs.
On 09/12/2026 the photo mode's auto super night worked in the kit (not in an image): a dark scene takes a 6-frame RAW16 burst through the rodin ArcSoft super night plugin, our GPU Raw2Yuv (new `Raw2Yuv*` nodes of our `hwproc`) and the software JPEG encoder. The pieces: the adapter's `night` statement stands in for the scene detector and publishes `xiaomi.supernight.checker`, `request` lists the keys the app needs, FeatureMask bit 8 and RAW16 on `Single:0`, the RAW chain grafted into `frontsinglesnapshot.json`, and our engine library cuts one branch per shot. The ArcSoft plugin cannot fuse here: its OpenCL kernels are only Mali binaries for a newer GPU and driver (MBS2 v44, the G77 driver takes v41), so it passes one frame through and the burst needs our own fusion. Kit tests the same day went further: with the version patched the kernels load, the −61 was a size-0 import caused by `libarc.ion.so` asking for the MediaTek `mtk_mm` heap (renamed `system`, the imports pass), and three AI stages (scene segmentation, scene detection, RGB denoise) are MediaTek NPU only, so the run ends with 1001 and an all-zero RAW; no filter or watermark on night photos yet (`docs/micam-raw-plugins.md`).
On 09/12/2026 the plan for the camera's AI stages became open models on the S20+'s own NPU: the LineageOS vendor already carries the whole Samsung EDEN runtime (`/dev/vertex10`, `eden_runtime` and NNAPI `eden-drv` services; `hal_camera_default` may use the NPU). Its C API was reconstructed from the symbols and from Samsung's `libvpl.so` (`modules/exynos990/npu/eden_api.h`), and `eden_probe` (`scripts/npu_probe_build.sh`, runner `eden_run.sh`) runs and times a TFLite model there. First run the same day (0.2.9): the NPU works, Samsung's NFD model runs in ~7 ms, but the C API only puts precompiled NCP models on the NPU; plain TFLite models (after `convert/eden_compat.py` gets them past three checks in `libeden_model.so`) go to the GPU driver, which refuses them. The on-device compiler is linked only by the NNAPI service `eden-drv`: the NNAPI route is next, not tested. See `docs/npu-eden.md`. The same day a pass-through MediaTek Neuron runtime of our own (`micam_adapter/plugins/neuron`, kit only) let rodin's ArcSoft super night finish a shot when its sky segmentation is skipped (`RawNightHDR_RGB_Run` 0, 10.8 MB JPEG, very dark: the ArcSoft-side metadata is zero); with the segmentation, ArcSoft crashes on a null pointer of its own (`docs/micam-raw-plugins.md`). Feeding it the metadata it reads (RAW rescaled to 14-bit by the new `rawscale` adapter statement, gains, bayer, colour matrix 0x910000ba through a rational `derive`) did not help: its output stays a fixed near-zero pattern, and its version-patched GPU kernels zero their buffers on the Mali-G77 (`cl_knltest`),  That fusion followed the same day (kit, not in an image): the super night node runs our hwproc RAW16 burst merge (`plugins/hwproc/rawmerge.cpp`, CPU, Bayer-quad alignment and noise-weighted merge; the engine feeds one frame per call with the count in `xiaomi.multiframe.inputNum`), and a dark 6-frame burst merged in 436 ms with the noise 2.5x lower and the photo saved; the night RAW is still very dark (exposure per frame pending). Later the same day (kit n42/n43) the adapter's `nightexp` statement put the night burst frames on manual exposure (4×, up to 200 ms and ISO 3200), Raw2Yuv got an automatic development gain (mean linear green to 0.15), and the merge started leaving out frames at another exposure (the first burst frame could still carry the preview exposure); the n43 night photo (6 frames, noise 2.4x lower, luma mean 100 against 35) was judged good by the owner, and the 200 ms frames show handheld blur (`docs/micam-raw-plugins.md`).
On 10/12/2026 the rear portrait work started on nezha libraries (owner: nezha first): a host depth-of-field renderer (`plugins/bokeh`), the 16 nezha symbols rodin lacks exported by the camera service (`service/nezha_compat.cpp`), and the Xiaomi dual calibration format decoded (XOR-obfuscated `com.xiaomi.dcal.*`, OpenCV stereo layout; nezha `capdepth` asks the platform adapter for it). Nothing tested on the device; see `docs/micam-portrait.md`.
On 10/12/2026 the whole rear portrait adaptation was built for a device test (first device run 11/12/2026: probe on `61:2` passed with both sensors; the logical camera is framework id 3 since 11/12 because the MIVI core only opens ids 0..count-1; `docs/micam-portrait.md`, "Adaptation"): logical camera 61 (role 61, Samsung wide 0 + ultra wide 2 opened as two sessions, `logical` in `hyos_micam.conf`), our nezha-layout `/odm/lib64/libhyos_nezha.so` (path rewritten in the two nezha files that open the adapter) giving capdepth a dual calibration (nezha's golden file for now), nezha's capdepth/capbokeh with their libraries from the new `blobs/nezha` recipe, and our YUV portrait photo graph and stream configuration in `scripts/micam_stack.sh`; test with `micam_test_kit.sh run --cameras "3:2"`, then `--app`.
On 11/12/2026 the rear portrait mode (nezha DualBokeh graphs) got our own rodin-ABI `capbokeh`/`capdepth` plugins: nezha's plugins have another vtable and `ImageParams` layout and crashed rodin's engine; our capbokeh calls nezha's `libmiphone_capture_bokeh.so` through its reverse-engineered C API, capdepth is a stand-in (empty depth, no blur yet). Built and in the kit, not run on the device (`docs/micam-portrait.md`).
On 13/12/2026 the WSL distribution got `hyos990-out-mount.service` (WSL image 2): at every WSL start it runs the "HyOS990 out disk" task of `mount_out_disk.bat /install`, so the `out/` disk comes back after a WSL restart (installed on the owner's distribution and the task created; `schtasks /run` from WSL works without elevation; a real WSL restart test is pending).
On 13/12/2026 a ~15 h read-only monitor on y2slte tied the remaining double tap to wake losses to presses the touch firmware flags `04` in the LP dump, first seen mostly in the chip's own charger mode (USB cable), but a controlled test with the cable worked, so the cause of the flag is still unknown; no code change (`docs/d2tw-aod-samsung.md`).
On 13/12/2026 HyperOS "Cast" (Miracast, issue #1) got our own Wi-Fi Display source: `modules/exynos990/wfd` (the `vendor.qti.hardware.wifidisplaysession_aidl` service wfdservice64 needs, RTSP, H.264 on the MFC through our own V4L2 client, MPEG-TS/RTP) built by `scripts/wfd_build.sh`; tested with the test kit (not in an image): the Windows "Wireless Display" receiver shows the screen at 1080p60, 12 Mbit/s. The `wfd` audio HAL module (WFD proxy output, LPCM) and the port modules `vendor/Wi-Fi Display source` (SELinux `hyos_wfd`, audio policy, wfdservice64 at boot) and `system_ext/Wi-Fi Display seccomp` are written and checked offline, not built into an image or tested (`docs/wifi-display.md`).
On 14/12/2026 the Wi-Fi Display audio works on the device: the service announces the audio track and sends `AudioEvent AudioProxyOpened`, which makes wfdservice64 connect the WFD proxy output of the `wfd` audio module; the owner heard the cast sound on the Windows receiver. The vendor and system_ext with the WFD modules (audio events, `vendor.wfdservice64` from a system_ext rc) were written to slot `_b` from OrangeFox (its fastbootd only sees metadata slot 0) and the owner confirmed video and sound from those images (`docs/wifi-display.md`). Not yet in a release or committed. GitHub Actions runs 16 test suites on every push since 13/12 (`.github/workflows/tests.yml`, `docs/ci.md`).
On 14/12/2026 a slow phone and a dead rear camera on y2slte came from the MIVI camera: `hyos_micam_service` kept the core's buffers of failed requests (2.1 GB with no camera open, the phone swapping; `session.cpp` now gives them back), and the images had camera 20 without our fusion plugins, which only the test kit carried (now built with the adapter and installed by `scripts/micam_stack.sh`). Tested on the device through a temporary overlay (rear camera back, no buffer left behind); the 14/12 package and OTA lack both fixes.
On 15/12/2026 0.3.0 was published (At30c/HyOS990-OTA, latest; full + incremental from 0.2.9, the incremental almost full size because the 0.2.9 base was built on the old Ubuntu setup): camera buffer leak and fusion plugin fixes, zoom past 8x, Wi-Fi Display with audio, rebuilt ShitBootloader loader; not installed on a device yet.
On 16/12/2026 two causes were found for y2slte problems: the CPU thermal zones read 10 C after the first deep suspend (the "random reboots" are hardware thermal trips; kernel patch 0026 keeps the TMU running across suspend, in testing; a re-init on resume did not help) and the Dolby wrapper restored its saved state before the effect was configured, crash-looping audio.service (fixed, bind-mount tested). Kernel patch 0027 keeps the hyperos_perf floors 300 ms after a release and raises the GPU floors (702 MHz scroll/animation, 455 MHz touch). Public docs brought up to 0.3.0 with a new docs/changelog.md.
On 17/12/2026 the stuck thermal sensors were traced to the ShitBootloader kexec (the same kernel booted directly kept real readings across forced suspends); kernel patch 0028 keeps the TMU driver out of the loader kernel (CONFIG_HYOS_LOADER) and fixed it on the device; 0026 was removed.
On 18/12/2026 0.3.1 was published (At30c/HyOS990-OTA, latest; kernel 0027/0028, Dolby fix, loader 0.3.3 on the 0029 loader kernel) with a 227 MB incremental from 0.3.0 (about 6 GB before): the near-full incrementals came from `--fast` (lz4) images against an lz4hc base and from payload_packer comparing chunks only at the same offset; payload_packer patch `0004` (shift-aware deltas) and a compression check in `ota_payload.sh` fix both; the incremental was checked by rebuilding the 0.3.1 images from 0.3.0 with payload_dumper (identical). Release images must not use `--fast`.
On 18/12/2026 payload_packer patch `0005` (partly matched chunks split into copies and BSDF2/brotli `BROTLI_BSDIFF` diffs; the original bsdiff call wrote headerless, invalid patches) made the same 0.3.0 → 0.3.1 incremental 13 MB, rebuilt identical by payload_dumper; first device use pending with the next OTA.
On 18/12/2026 the stutter (control center, leaving Spotify) was traced to the nezha `ro.miui.affinity.sfui/sfre=0-5`, which kept the SurfaceFlinger main thread on the Exynos A55/A76 cores; a live `taskset` to 4-7 cut the janky frames from 11.6% to 7.3% and the owner felt it much smoother; module `product/SurfaceFlinger core affinity` (exynos990 layer) sets both to 4-7, not built yet.
On 18/12/2026 the HyperOS UMMS memory service was found spinning (its reclaim writes Xiaomi kernel nodes this kernel lacks); module `product/No Xiaomi memory service` sets `persist.sys.umms.v2=false` (tested live). Kernel `0030` gives zram its lz4 (confirmed on the device) and `0032` fixes the shifted `/proc/vmstat` names (what looked like a drop_caches storm was pgrotated); `lineage_kernel.sh` skips unchanged builds.
On 19/12/2026 `product/App launch core affinity` set `persist.sys.dexpreload.other_cores=4-7` (nezha: 0-5, the A55 cores here; not built yet). The HyperOS animation boost (`libxqos`, `/dev/xr_fbt`) was dropped for lack of the Xiaomi driver; kernel patch `0033` implements the device on the Samsung EMS scheduler and `vendor/Xiaomi thread QoS device` opens the node (tested live: SystemUI p95 51 to 41 ms; `docs/hyperos-perf/thread-qos.md`). Patch `0034` stops the uevent of each automatic brightness step, which kept ueventd busy.
On 19/12/2026 0.3.2 was published (At30c/HyOS990-OTA, latest; full + 23.6 MB incremental from 0.3.1, the first with `BROTLI_BSDIFF`; installed through the Updater on the device first): kernel `0030`/`0032`-`0034`, compositor and app launch core affinity, UMMS off; kernel repository synced. Next: a y2s (SM-G986B) build, never installed on that model, with a tester being sought.
On 19/12/2026 the builder gained one ROM for the S20+ LTE and 5G (`SHARED_DEVICES=y2s` in y2slte, `docs/porting.md`: DTBO chosen by `ro.bootloader`, names set at boot from `ro.boot.em.model`, one OTA manifest per device), and a bug was found: every recovery ZIP since 01/12, the distributed 0.3.0 included, had an invalid installer script ("parse errors", nothing written); fixed, with a syntax check in `package.sh`. 0.3.3 test build, not installed or published yet.
On 20/12/2026 that 0.3.3 ZIP was installed from the recovery over 0.3.2 with the data kept and checked on the LTE (right DTBO, names, kernel), and the builder gained firmware per platform (`HYPEROS_CONFIG`, `PORT_CONFIG` in `platform.conf`, `docs/porting.md`), a first step for Exynos 9611 (M21s/F41); exynos990 keeps nezha.
On 20/12/2026 the platform `exynos9611` and the device `f41` (Galaxy M21s/F41, SM-F415F) got their first complete build (mist OS4.0.7.0 donor, LineageOS f41 vendor, 4.14 kernel from `.github/workflows/kernel-9611.yml`); modules common to both LineageOS vendors moved from `platforms/exynos990/port` to `port`. Not installed on the phone yet; record in `devices/f41/AGENTS.md`.
On 20/12/2026 the M21s booted HyperOS and got live fixes (bring-up, brightness, identity, corners, KernelSU legacy, updater allowlist, SELinux, MID visual level, uclamp UI boost); the control center is now separate (`debug.sysui.use_control_center=1`, which needs `persist.sys.smoothcorner_mishadow_overlay=1` or SystemUI crashes), and the black folder/control center backgrounds were AFBC: the Mali-G72 Vulkan driver cannot sample the AFBC PassBlur buffer the HyperOS launcher imports, so the AIDL allocator makes GPU-only buffers linear when `ro.vendor.hyos.gralloc.no_gpu_only_afbc=1` (exynos9611 only; tested live). The mapper's AFBC modifier decoding is a documented pending item (`docs/aidl-graphics.md`). Record in `devices/f41/AGENTS.md`.
On 21/12/2026 the M21s module `product/MIUI Lite 1` lowers the donor Lite level from 2 to 1 (tested live as smooth as Lite 2, without the Lite 2 restrictions; not built); app lag measured there comes from the HyperOS view blur on the Mali-G72 (~36 ms per frame, 7.6 ms with blur off), blur still on. The same day the M21s got `product/Device features` (mist hardware keys, every AOD mode) and `product/No Xiaomi AI` (XiaoAi looped retrying Xiaomi TEE services). Also `system/Memory tuning for 4 GB` (IMR watermarks scaled, lmkd PSI 700/200 ms, page-cluster 0: app launch 2.42 s -> 1.80 s) and the removal of Qualcomm, China-only and payment apps.
On 21/12/2026 the ShitBootloader 0.3.6 menu runs on the M21s (as `/init` of the same kernel, no kexec; confirmed by the owner, vibration left out), and `BOOTLOADER_MENU=yes` in `devices/f41/device.conf` makes `scripts/package.sh` keep it in every f41 boot.img (checked against the boot of the phone, no full package yet).
On 21/12/2026 double tap to wake started working over the HyperOS AOD (`port/product/Touch low power during AOD`, config_powerDecoupleInteractiveModeFromDisplay; tested on the M21s, S20+ pending) and the M21s fingerprint entry came back (`persist.vendor.sys.fp.vendor`, enrolled and unlocked live).
On 21/12/2026 the MIUI keyboard bar (keyboard switch and clipboard below the keyboard) was enabled for Gboard (`port/system_ext` and `port/product` `Gboard keyboard bar`, docs/miui-keyboard-bar.md; tested on the M21s, boot image check after the next image). On 24/12 two S20+ reports were fixed in the product module (tested with a bind mount, not built yet): a black band until the first key press (the padding is now cleared before drawing, so the IME window resizes) and an always empty clipboard (the plugin app's `InputProvider` allowlists now include Gboard's package and certificates; copy and paste confirmed by the owner).
On 21/12/2026 the M21s kernel got dm-user (patch `0041` of the 9611 series) and `vendor/Virtual A-B` forces io_uring off, so M21s OTAs can be compressed virtual A/B like the S20+ (kernel built on Actions, not flashed yet).
On 21/12/2026 the M21s kernel with dm-user was built (Actions run 50937840108), the M21s images were rebuilt with every module of the day and its first VABC OTA was generated (`out/ota/f41-lineage/HyOS990_f41_0.3.3_ota.zip`, 3.9 GB); the dm-user boot is flashed and booting, the OTA is not applied yet. Planned: a HyOS section in Settings for the project's own mods.
On 24/12/2026 the M21s got the 0.4.3 OTA through the Updater (local manifest) after its kernel was updated with patch `0042` of the 9611 series (the boot timer deadline is 900 s when the slot choice boots a slot not yet successful, the first boot after an OTA): the first `_b` boot finished at about 143 s, merged, and stayed up (the 22/12 loop came from a 36 MB Dalvik heap and the 300 s timer). Baidu and iFlytek survive an OTA in `/data/app` (they came from `product/data-app`); `port/product/Gboard` now removes those copies, and the keyboards the Xiaomi store had updated (Baidu, iFlytek and Xiaomi Type on the S20+), once per device at boot (`hyos_ime_cleanup`, tested on the M21s and by a dry run on the S20+, not in an image yet). See `devices/f41/AGENTS.md`.
On 24/12/2026 0.4.3 was published for the S20+ (At30c/HyOS990-OTA, latest; full package, incrementals from 0.3.3 and 0.4.2), the first release of the 0.4 line, with the owner's go-ahead and without an install on the S20+ first (0.4.2 plus changes tested one by one); changelog, beta status, install guide and the XDA draft updated. The owner installed it the same evening through the Updater (incremental from 0.4.2): slot `_a`, merged, `debug.stagefright.ccodec=4` with the `c2.exynos` codecs listed, Gboard as the default keyboard; video, Gboard and keyboard bar tests by the owner pending (`devices/y2slte/AGENTS.md`). Recovery ZIPs 0.4.3 were packaged the same evening from the 0.4.3 images for the S20+ (`HyOS990_S20Plus_20261224.zip`, now the fresh install in the docs) and the M21s (`HyOS990_f41_20261224.zip`) and copied to the owner's Drive folder, where every recovery ZIP now goes (the 0.3.3 ZIP removed from it); OrangeFox_y2s was rebuilt with the 0.4.3 kernel and the fastbootd A/B change (`0073e18`) and passed on the S20+ (decryption with the PIN, fastbootd `current-slot a`, back to the system); its Drive files were replaced.
On 22/12/2026 (branch bases-0.4.0) the MIVI camera was adapted to the gralloc4 vendor of the 19/12 nightly (import through rodin's libui `GraphicBufferMapper`, mapper queries answered by the service), and the photo JPEG moved to the Exynos hardware encoder (SMFC, `/dev/video12`): the service intercepts the libjpeg compression of rodin's `swjpegencode` (EXIF and ICC kept, libjpeg fallback, `/data/vendor/camera/hyos_jpeg_software` switch) and `hyos_smfc_test` compares it with libjpeg on the device; built and audited, not tested on a device. No Exynos block is called "MPI"; the blocks for the other CPU steps are listed in `docs/micam-adapter.md` ("Hardware JPEG"). The same day the NV21 to NV12 swap of the photo frames (in place, 1:1) and the front camera mirror of rodin's `swflip` (the service replaces `MiSwFlipPlugin::process`; DMA-BUFs found from the mapped addresses) moved to the MSCL hardware scaler, with the CPU as the fallback and `/data/vendor/camera/hyos_mscl_software` as the switch; built, not tested on a device (`hyos_mscl_test`). On 23/12 the copies between the photo nodes (rodin's `miCopyBuffer`, interposed by the service) moved to the MSCL too, and the MFNR alignment and merge moved to the GPU (OpenCL kernels with the CPU's integer arithmetic, so the photo is identical; CPU fallback, `/data/vendor/camera/hyos_mfnr_cpu` switch, device tool `hyos_mfnr`); built and checked on the PC (0 bytes differ), not tested on a device. HyperOS OS4.0.7.0.XPACNXM was downloaded the same night. Later on 23/12 (0.4.1, owner's request) the owner had `out/` cleaned (23 to 46 GB free), 4.0.5.0 was deleted and 4.0.7.0 became the donor (libgui identical, SurfaceFlinger privacy patch accepts the new library, nezha portrait files identical); `vendor/AIDL graphics` came back on the gralloc 4 vendor with a variant over Arm's HIDL allocator and mapper 4.0 (`src/gralloc4`: AIDL allocator V2 and Stable-C mapper, STRIDE computed the same way on both sides because the HyperOS libui refuses a mismatch; host test PASS; `hyos_gralloc4_check` for the device), so the MIVI camera core finds its allocator again; 0.4.1 images built and the whole policy compiled with secilc, OTA prepared (full 6.1 GB, incremental from 0.4.0 604 MB, not published); not tested on a device (`docs/aidl-graphics.md`, `devices/y2slte/AGENTS.md`). The Actions build now falls back to test keys and takes the LineageOS vendor from the mirror (`docs/ci.md`); with the ShitBootloader dependencies installed in the job, run 51317742409 was the first complete Actions build (0.4.1, 2 h 6 min, release keys, 6.6 GB artifact). 0.4.1 was installed the same day through the Updater (whose fallback to the full package after an Updater install is fixed in `UpdateQuery`): `hyos_gralloc4_check` and `hyos_smfc_test` pass, the GPU MFNR is 3.5x slower than the CPU and the MSCL is not exact in the chroma; the camera needed two more fixes, tested with bind mounts (import through the Stable-C mapper instead of AOSP's `gralloc.default.so`, ION fallback for the engine's DMA-BUF heap allocations): preview and photo work. Later on 23/12 (bind mounts): the rear preview comes from the ISP's own 1440x1080 output (anchor stream) copied on the MSCL, the MSCL client tells the driver a frame rate (12 MP jobs about twice as fast), and the photo's quick thumbnail, whose red and blue were swapped (the core memcpys the NV21 quickview frame into the app's YCbCr_420_888 stream, read as U-V), is copied by layout in the app's order (`service/streambuffer_compat.cpp`, `src/yuv_copy.cpp`). Camera 20 (the Samsung camera 0 in its dual seamless zoom mode) cannot capture RAW: its night burst and a 2x photo (RAW super resolution) aborted the HAL, so zoomed photos crashed the camera on 0.4.1; it now has a YUV night (the multi-frame burst at up to 125 ms, frames at another exposure left out of the merge) and no RAW super resolution or RAW HDR, plus a YUV HDR (with "HDR A" and blown highlights in the preview, the burst 1.6 EV under, then our local tone map, `plugins/hwproc/yuvtone.h`; `docs/micam-raw-plugins.md`). A buffer leak (one 18.3 MB buffer per still request of a photo, plus buffers held at the close; 843 MB after a few photos, the phone slow and warm) is fixed, and the mirror stream's copy of every preview frame moved from the CPU to the MSCL. All tested on the device (the HDR only forced, in the dark), not in an image yet. The Samsung HAL's ISP multi-frame still (capture TNR) was researched the same night: our client can enter it (a patched copy of the HAL, STILL_CAPTURE with high quality noise reduction, `dynamicShotHint` 205 with a frame count), but no merged photo came out. The protocol for the follow-up frames is unknown, and on camera 20 the dual-mode reprocessing that also blocks RAW never runs. The CPU MFNR stays, the default again since that evening (`/data/vendor/camera/hyos_mfnr_gpu` puts it on the GPU; `docs/micam-adapter.md`). The camera 20 RAW failure has its cause: in the dual mode the HAL reprocesses processed bayer, whose capture frame lacks the 3AA reprocessing that writes RAW; forcing pure bayer panicked the kernel (camera firmware assert), so camera 20 keeps the YUV processing (`docs/micam-raw-plugins.md`). Nezha's kernel shows its offload blocks (Spectra IPE, the EVA motion and warp engine); the Exynos 990 counterparts are the 3AA's ME and ORB outputs and a free GDC warp device (`docs/micam-adapter.md`). Our own GDC client (`src/hwgdc.{h,cpp}`, grid units measured on the device) now gives the MFNR a sub-pixel warp of each frame (step 3b, on by default since 24/12, off with `/data/vendor/camera/hyos_mfnr_gdc_off`): +2.2 dB on the host test, about +100 ms a photo on the device, and the owner found the photos sharper. 0.4.2 was built with it on 24/12: the image's camera stack was checked against the kit that worked (same adapter, service exports, hwproc, conf and graphics files; only the camera files changed in vendor and odm), and the OTA is prepared, not published (full 6.1 GB, incremental 635 MB from 0.3.3 and 8 MB from 0.4.1; `ota_payload.sh --delta-only` adds an incremental next to an existing full package). Installed the same night through the Updater (local manifest): photos work from the image, but video never recorded on 0.4.0-0.4.2: the HyperOS system's `debug.stagefright.ccodec=1` (the donor vendor sets 4, the LineageOS one nothing) left every Exynos Codec2 codec out of the codec list, so 4K60 HEVC got the 512x512 software encoder. The new `vendor/Exynos Codec2 on LineageOS` sets 4; live, 4K60 HEVC recorded at 59.5 fps on `c2.exynos.hevc.encoder` (`docs/lineage-base.md`). 0.4.2 is not to be published without it: 0.4.3 (built and prepared on 24/12, not published, full 5.9 GB, incrementals 115 MB from 0.4.2 and 674 MB from 0.3.3) carries it, the keyboard bar fixes and Gboard as the system keyboard (`port/product/Gboard`, from the nezha global ROM through `blobs/nezha_global`). An XDA thread draft is in `docs/xda/s20plus-thread.bbcode`.

On 22/12/2026 the MiSound effect (`port/vendor/MiSound effect`) was tested on the S20+ with the kit: equalizer audible; the app hid its other controls because the vendor lacked the donors' properties (Bluetooth, hearing test, SoundID, surround bit, USB), unreadable as `vendor_default_prop` anyway, and its surround switch reads `persist.vendor.audio.3dsurround.enable`, which the effect now writes; the module now sets the properties with readable contexts (`hyos_misound_prop` for the switch). Live with resetprop and SELinux permissive for the test: SoundID and the surround work on Bluetooth headphones (the owner: one of the best features so far); image test pending (`docs/misound.md`).
On 24/12/2026 face unlock through the Samsung hardware moved forward on the S20+ (`docs/face-unlock.md`): the stock S20+ face HAL (G986BXXSNHYB1, same SEC_FR TA as the phone) registers once a VINTF fragment is in the vendor at boot (test vendor image `vendor_face.img` flashed to `vendor_a`; a live `hwservicemanager` restart broke the PIN unlock until a reboot, never again), and with the test client `modules/exynos990/face/tests/hyos_face_test.cpp` the SEC_FR TA opens and answers in TEEGRIS. Blocker: the service finds no camera with the Samsung face tag behind the MIVI adapter. The phone keeps the test vendor; the 0.4.3 vendor goes back before any OTA.
On 25/12/2026 face unlock **enrolled and unlocked on the S20+** (SM-G985F, owner's tests, `docs/face-unlock.md`, "Enrollment and unlock working"): after the two `services.jar` fixes (fingerprint config filter, DEBUG feature), the Samsung session keys are merged into the AOSP list (seccam patch `0004`), the secure provider builds against camera AIDL V2 like rodin's MIVI libraries in the same process, the CPU usage bits are removed from the secure face stream (its buffers are ION-protected; patch `0003`), `libsecfr_model.so` reads `ro.vendor.hyos.face_dev=y2s` (only exact S20/S21/Note20 names get the RGB + dual pixel depth configuration the SEC_FR TA needs), and `services.jar` passes a zero token when the HAL sends none (keyguard). The module installs the Android 13 `libstagefright_foundation` as `libsecfr_foundation.so` (dependency renamed in two face libraries; `LD_LIBRARY_PATH` is lost to AT_SECURE) and runs `hal_face_default` enforcing with the stock S20+ policy recipe; test vendor 7 unlocked in 0.94 s with no face AVC. Enrollment under enforcing, removal (skipped challenge revoke finished in `services.jar`), the enrollment preview (registered through the Samsung `sehSetCallback`, drawn by `HyosSehFace` in `services.jar` on the Surface HyperOS passes) and the HyperOS enrollment success screen (Xiaomi code 19 sent before the first result) were then tested live too. Open: a build (0.4.4).
On 24/12/2026 (night) the camera resets seen during the face tests turned out to be a 0.4.2-0.4.3 MIVI camera regression, not the secure provider: when the Samsung HAL stalled, the adapter ran out of anchor buffers and sent a rear camera request without one, so the HAL wrote the 12 MP frame through MCSC port M1P and the kernel panicked (SysMMU fault). The adapter now never sends such a request without its anchor (waits up to 1 s, else fails it; pool 15); tested by bind mount on the S20+ (19 openings, no reset, two exhaustions caught). Goes into 0.4.4 (`docs/micam-adapter.md`).
On 25/12/2026 the stutter leaving apps on the S20+ was traced, as on the M21s, to HyperOS lmkd triggers set for 12-16 GB phones: the cw kill (75 MB free, no available-memory check) and a reason 55 "free is low with low file page" kill below a 1.5 GB file cache, both reaching the previous app. Live on the S20+ LTE (14 apps x 2): cold launches 22/27 to 8/27, lmkd kills 31 to 0. Modules `platforms/exynos990/port/system/Memory tuning for 8 GB` and `devices/y2s/port/vendor/Dalvik heap of the stock S20+` (the stock S20+ heap), not built (`docs/hyperos-perf/memory.md`).
The owner then felt the stutters a little more often: the LineageOS `init.exynos990.rc` wrote swappiness 60 at boot completed over the HyperOS 100, so the code pages of SystemUI and the launcher were dropped before zram; `platforms/exynos990/port/vendor/Memory reclaim for zram` sets swappiness 160 (stock Samsung) and `watermark_scale_factor` 100; live on the S20+, janky frames 24.4 % to 12.9 %, direct reclaim stalls 57 k to 14 k per run; not built.
Hyper Island traces the same day: the 600 MB lmkd threshold had stopped all kills and the S20+ drowned in zram (half of the SystemUI frames janky); the module now uses 1 GB (19 % live). Every return home allocates about 20 full-screen 1440x3200 buffers (launcher and two invisible overlay windows); EMS power-scenario and HWUI Vulkan changes did not help measurably (`docs/hyperos-perf/memory.md`).
The long SystemUI frames sleep in `vkQueueSubmit` while the Mali driver thread reclaims memory (its pool empty); `Memory reclaim for zram` now writes `watermark_scale_factor` 200 (frames over 50 ms 43 to 13 under pressure).
On 27/12/2026 the HyOS990 AIDL face HAL (`modules/exynos990/face/hal`, `scripts/face_hal_build.sh`, `FACE_UNLOCK=hyos`) replaced the Samsung HIDL face service and its `services.jar` changes on the M21s: tested on the device (enrollment with a live preview after allowing the release fences of SurfaceFlinger and the composer, unlock, removal, the engine hints filtered for HyperOS and the enrollment ring filled step by step; validated in the Actions image of `71d655a`); the S20+ switched to it the same day (`FACE_UNLOCK=hyos` in devices/y2s, built against its libraries) and the owner tested it on 28/12 (Actions image of `5938159`: enrollment with the preview, the ring, unlock), so the HIDL path (`FACE_UNLOCK=samsung`, `port/system/Samsung face unlock in the framework`, the face sensor entries) was deleted (`docs/face-hal.md`).
On 29/12/2026 the media and Hyper Island stutter on the S20+ was traced to memory: `vendor.watermark_scale_factor=200` never applied since 25/12 (init drops a platform property from `/vendor/build.prop`), so the kswapd gap stayed 7 MB and apps fell into direct reclaim (31 stalls/s in TikTok); the property moved to the system module `Memory tuning for 8 GB` (not built). The AOSP lmkd limits of other Xiaomi phones were tried live and left on the phone (`persist.device_config.lmkd_native.*`); a module for them is still to decide (`docs/hyperos-perf/memory.md`).
On 29/12/2026 the GPS was traced (`docs/gnss-broadcom.md`): the Broadcom BCM4775 works but never got orbit data (HyperOS expects Qualcomm XTRA; the framework PSDS had no server) and gpsd could not open two lock files the HAL made 0600; new modules `system/GNSS orbit data from Broadcom` and `vendor/GNSS lock files for gpsd` (`GNSS_CHIP=bcm4775`), both tested live, not built; SUPL still never connects (zero reference cell). The same chip hosts the sensor hub, so its CPU load follows the apps that use motion sensors.
The same day the GPS reference cell was fixed: the powered-down physical SIM slot reports a registered UMTS cell 000/000 that AOSP preferred over the eSIM's LTE cell, so the chip never got a usable cell; `system/GNSS reference cell from the active SIM` (services.jar, after SehLights) refuses cells without a valid country. Tested live: first fix in 2.6 s from a cleared state (54-222 s before); not built.
On 29/12/2026 the "enable eSIM" switch learned to turn the eSIM off and on: `hyos_esim --to-psim/--to-esim` (stock Samsung SimSwitchManager command, Esim -> Psim 0x11) started from the TeleService bridge through `persist.radio.hyos.esim_switch`, and the boot service respects `persist.radio.hyos.esim_off`; both directions validated live as root. On 0.4.5 init dropped the vendor rc triggers ("unexported property trigger"), so they moved to the system rc of `system/eSIM switch triggers`, which also resets the request to `idle`; the Settings switch then worked both ways in a live test (root loop standing in for the rc), not built yet. VoLTE/VoWiFi (PhhIms, krazey/ims, tested on the S20 family) is left for the end of the project at the owner's request.
On 29/12/2026 "Adaptive refresh rate Pro" (nezha's PWM/DC dimming switch, no hardware behind it on the S20+) was hidden (`product/No PWM dimming switch`), and "ignore accidental touch on the edges" was wired on the S20+: the touch HAL turns the HyperOS edge rectangles into the Samsung `set_grip_data` (tested by hand: touches near the edges ignored), bit 0x4 of `ro.vendor.touchfeature.type` turns the option on (fixed after 0.4.5: nezha's ODM sets 247, whose bit 0x40 `shouldRemoveEdgeSettings` hid it, so `devices/y2s/port/odm/Edge touch suppression` now makes it 183, and `port/vendor/Xiaomi touch feature` labels it with nezha's `vendor_touchfeature_prop`, readable by Settings and system_server; tested live with a temporary SELinux rule), and the M21s loses the fake option (its driver has no grip concept 2); not built.
On 30/12/2026 a field check of 0.4.5 on the S20+ after a day away from home (`docs/field-check-20261230.md`) found it stable (no tombstone, GPS first fix 6.1 s) and fixed two things after live tests: `com.android.se` crashed at every boot on the eSE-only LineageOS vendor, leaving com.miui.tsmclient's jobs hanging (1 h 56 min of wakelock), now let through by `port/system/Secure element background start` (sysconfig power save allowlist); and the Samsung face engine's INFO flood (585 lines a second during a scan) is silenced by five `log.tag.sec_fr_*=W` in both face modules. Not built; the CN network validation servers (`connect.rom.miui.com`, `baidu.com`, from the NetworkStack overlay) are still to change.
On 31/12/2026 the face and camera follow-ups of that check: `log.tag.FaceServiceCallback=W` (libFaceService's per-frame line, not our HAL), kernel patch `0036` (the TEEGRIS log forwarding rate limits the SEC_FR trusted app, about 30 lines per camera frame, to 40 every 5 s), `sys_nice` for our camera service (`vendor/Xiaomi MIVI camera`) and a `dontaudit` for cameraserver's libgui lookup of `vendor.perfservice` (the nezha policy does not allow it either); tested on the S20+ with a one-boot test kernel and the rules applied live (six face unlocks, 160 `sec_fr` kernel lines with 1061 dropped, camera photo without those denials), not built.
On 31/12/2026 com.miui.tsmclient joined `port/product/Debloat` and the new `port/product/AOSP network validation` rebuilds the CN NetworkStack overlay without its validation URLs (connect.rom.miui.com, Baidu, QQ, Aliyun), so Android validates through the AOSP Google servers; tested live on the S20+ with a KernelSU module (bind mount over the `mi_ext` overlay of `/product/overlay`): Wi-Fi and mobile data validated with HTTPS in 0.5 to 0.7 s instead of 1.4 to 2.3 s, NFC settings fine; not built, and the test module must be removed after the next build.
On 01/01/2027 0.4.6 (built locally on 31/12: SecureElement start, edge setting, eSIM switch rc, face log tags, kernel `0036`, camera denials, Google network validation, tsmclient removed) was installed on the S20+ from the incremental of the unpublished 0.4.5 and tested (edge setting and eSIM switch work); the XDA text (`docs/xda/s20plus-thread.bbcode`) now points downloads to the Drive folder only and announces the Galaxy S20 Ultra (z3s) as in development (nothing in the builder yet). `beta-status.md` and `changelog.md` are at 0.4.6 and `install.md` names the ZIP by pattern. 0.4.6 was published in HyOS990-OTA the same day (full 5.9 GB, 156 MB incremental from 0.4.3).
On 01/01/2027 the M21s game FPS drops (Clash Royale 40.7 FPS, a third of the time at 30) were traced to the Android boosted color mode: its 1.1 saturation matrix cannot be applied by the Exynos HWC, so SurfaceFlinger composed every layer on the GPU (56.5 FPS with it off). The S20+ fix of 27/11 (Stock display calibration) became the base module `product/No boosted color mode` (RRO without mode 1); tested on the M21s with a KernelSU module, not built.
On 02/01/2027 the builder keeps only the port work_dir of the device being built (the `base` stage of `build.sh` deletes `out/port/<other>-lineage`; images, packages, kernels and OTA bases stay; make a device's OTA before building another one, or `HYOS_KEEP_PORTS=1`), and the output of the module scripts (`apply.sh`, `compile.sh`) goes only to `state/mod/<id>/apply.log`/`compile.log` and the port and build logs (`HYOS_TOP_LOG`), with the end of the log shown when a script fails. The ShitBootloader loader kernel built by `kernel_slot.sh` is quiet too (`kernel-slot/loader-kernel.log`, one result line). The module plan is listed in full only by `port.sh plan` and `./build.sh --dry-run`; builds print one line and keep the list in the log. Tested with the synthetic suites, not yet in a real build. The same day the extractor started reusing a complete HyperOS extraction when its downloaded package is gone (`.stamps/source` keeps the method); The same day the suites that failed for old paths were fixed (`test_dependencies`, with `xz-utils`/`bzip2` added to the apt catalog; `test_provision_finddevice`; `test_graphics_install`, rewritten for the LineageOS install) and `test_audio_binder` (legacy Samsung audio) was removed. The same day `out/` went from 180 to 94 GB and the WSL disk was compacted (208 → 117 GB).
On 02/01/2027 the Galaxy S20 5G (`x1s`, SM-G981B) joined the builder the same way as the z3s: `devices/x1s` inherits the S20+ calibration (the Android-Dumps factory overlay of the S20, an SM-G980F dump, has the same display values), with its own LineageOS vendor (18/12/2026 nightly), kernel fragment (no ToF camera) and the LineageOS vbmeta, and an estimated fingerprint position (32.34 mm in its DTBO); the kernel builds and the vendor is extracted (its HWC library is the S20+ one); the OrangeFox_y2s `x1s` variant built and is in the owner's Drive test folder; the first ROM build is pending, no tester yet (`devices/x1s/AGENTS.md`). The same day `test_dependencies` joined the CI suites (22, runs passed).
