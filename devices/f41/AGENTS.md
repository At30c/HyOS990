# Galaxy M21s / Galaxy F41 (SM-F415F, f41) — device guide and record

In development. Rules and base changes: root `AGENTS.md`. Both phones identify themselves as SM-F415F.

## Hardware

Exynos 9611 (4x A73, 4x A53, Mali-G72 MP3), 4 GB of RAM (owner's unit), 64 GB; AMOLED 1080x2340 60 Hz (EA8076); rear capacitive fingerprint; no NFC,
no eSIM; TEEGRIS. recovery 71106560, cache 209715200, prism 1073741824, boot 61865984, dtbo 8388608 bytes. `super` enlarged to
11854151680 bytes on the owner's unit (repartitioner of At30c/ShiStockModForSomeLowDevices, based on @Astrako's).

## Record

- 20/12/2026 — OrangeFox_f41 starts (screen, touch, adb); `reboot bootloader` goes to recovery with the HyOS990 kernel.
- 20/12/2026 — LineageOS 24.0 of Parbindar7 (24/10/2026) installed on the owner's unit after Format Data. USB shows
  `lineage_f41`; adbd closed every command until the authorization was accepted on the screen. Boots fine: display, Wi-Fi on, 4
  cameras, fingerprint sensor, SELinux and kernel 4.14.357 of that build (no SIM inserted, calls and data not tested).
- 20/12/2026 — Platform `exynos9611` and this device created. Bases: mist OS4.0.7.0 (donor), the LineageOS vendor and odm above,
  kernel 4.14 pinned at `7fafbb053` (18/10/2026): the tree head uses DMA-BUF heaps and that vendor needs `/dev/ion`. No public f41
  build has the newer gralloc4/Codec2 stack yet (XT-OS 4.2 of 21/11 was checked too). Vendor stack: HWC3, allocator/mapper 2,
  OMX, HIDL audio and Bluetooth, keymaster 4.0; like the S20+ base of 21/11.
- 20/12/2026 — First HyperOS build (43 modules, test compression, 6.2 GB ZIP, partitions 7.1 GB of the 11.8 GB group). Not installed. `product/Panel
  brightness` takes the 2..600 nits curve of the LineageOS overlay (backlight 0..365) for the HWC3 display ID, 4633128631561747585 (read on the
  device; not the S20+ one, although both libraries carry the same EDID). `gralloc.universal9611` exports the same symbols as the S20+ one; the AIDL bridge is installed unchanged.
  Boot partition: our kernel directly, no ShitBootloader loader. Kernel gaps against the S20+: `AF_VSOCK` (traced), `dm-user` (A/B updates).
- 20/12/2026 — LineageOS writes its own recovery over OrangeFox at every boot: flash OrangeFox from the fastbootd of that recovery and go
  straight to `fastboot reboot recovery`.
- 20/12/2026 — HyperOS ZIP installed from OrangeFox (INSTALL_SUCCESS). First start refused by S-Boot: Download mode, "VBMETA: no sign
  info". Our vbmeta was the unsigned LineageOS one with flags 3; unsigned ones with flags 0 (LineageOS) and 1 (the owner's One UI
  port) had booted. `configs/avb/vbmeta-SM-F415F.img` is now a header-only vbmeta with flags 1 and `scripts/patch_vbmeta.sh` copies
  unsigned files unchanged (the signed S20+ one still gets flags 3). Flashed with Odin; result of the next start below.
- 20/12/2026 — First HyperOS start (vbmeta fixed): the kernel ran, /data was encrypted and mounted, apexd activated 40 APEXes,
  then two problems. (1) Kernel panic at ~66 s in `init_lru_writeback`: system_perf_init writes a device that is not a loop to
  `/sys/block/zram0/backing_dev` and the Samsung zram writeback reads it as a loop_device; kernel patch `0039` (and `0040`, AF_VSOCK).
  (2) SurfaceFlinger "exited with status 1" every 5 s: the LineageOS `init.exynos9611.rc` starts `bootanim` and `class animation`
  in late-fs, so SurfaceFlinger ran in the bootstrap mount namespace, where libfolme -> libandroid ->
  libcom.android.tethering.connectivity_native.so cannot load (found by running SurfaceFlinger from the installed images in a
  chroot in OrangeFox); module `platforms/exynos9611/port/vendor/No early boot animation`. Test-only module
  `devices/f41/port/system/Bring-up debugging` (ADB without authorization): turn it off before a public build.
- 20/12/2026 — **HyperOS booted on the M21s** (kernel with `0039`/`0040`, vendor without the early boot animation): setup wizard on
  screen, sys.boot_completed=1, display 1080x2340 60 Hz with the panel curve, Wi-Fi scanning, audio output, 24 sensors, 4 cameras,
  fingerprint provider up (no SIM inserted). The images were changed in place and flashed partition by partition from OrangeFox
  (vendor and system have fixed sizes, same mkfs.erofs/avbtool settings as images.sh). Problems found and now in the builder:
  first boot optimizes the apps for longer than the 300 s kernel timer (bring-up rc confirms at zygote); the vendor cannot set
  system properties (ADB props moved to the system build.prop); no Dalvik heap in the f41 vendor, so system_server ran with
  dalvik.vm.heapsize=36m and died with OutOfMemoryError (module `devices/f41/port/vendor/Dalvik heap`); system_server stopped once
  in onSystemReady because the Updater (`product/app`) lacks its privileged allowlist (privapp in log mode for now; to fix in the
  platform signature/updater modules). Many vendor_default_prop read denials (MediaTek `ro.vendor.mtk.*`, `ro.vendor.mi_*` asked
  by the mist framework): harmless, to clean up.
- 20/12/2026 — Display calibration and identity, flashed into the installed product/odm and checked on the device: module
  `devices/f41/port/product/Panel calibration` (LineageOS f41 overlay values kept in `configs/lineage-f41/values`: auto-brightness
  8 levels with the panel nits, rounded corners 60/48 px, waterdrop cutout, 31 dp status bar, 1080x2340 display shape); the ODM of
  mist imports its identity from `/odm/etc/${ro.boot.project_name}_build.prop`, which S-Boot never sets, so the phone showed
  "Redmi"/"mist": `DONOR_ODM_SKU=p19cn` in platforms/exynos9611/platform.conf and the ODM module write that SKU (26021RN18C,
  REDMI Note 17); property_source_order is odm,vendor,product,system_ext,system. The Updater already joins android.uid.updater
  (the shared UID allowlist line is in the image) and has the platform signature; the privileged allowlist warnings remain, under
  investigation (privapp in log mode). KernelSU-Next reports version 30401: its Makefile counts git commits and the CI tree has
  none; to pin. A 4.9 GB `adb exec-in` write corrupted product: flash large images in pushed parts and compare the hash.
- 20/12/2026 — Corner masks: the HyperOS SystemUI draws the screen corners and the camera cutout from the DevicesOverlay
  images `screen_round_corner_{top,bottom}[_rot90|_rot180|_rot270].png` (mist: 1080x279/394 with its round hole) and
  `new_round_height_*`. `Panel calibration/masks.pl` draws them for the F41 (60/48 px corners, the LineageOS waterdrop path in
  pixels at its 420 dpi, 4x4 subsamples), and the Android cutout uses the same path in px. Confirmed on the device by the owner.
- 20/12/2026 — KernelSU-Next v3.4.0-legacy (kernel patch `0004`, version pinned 33294) with the official Manager v3.4.0 33294:
  "Working" on the device, root granted to Shell. The e5f5ec998de8 import reported 30401 and every Manager refused it.
- 20/12/2026 — Brightness slider jumped: the panel level (read as root from /sys/class/backlight/panel/brightness every 20 ms)
  ran in a saw tooth (1..40, back to 1) along the slider. mist sets `config_backlightBit` 11 (com.miui.rom, in
  MiuiFrameworkResOverlay), so LightsManagerImpl.brightnessToColor sends the 0..2047 level and the LineageOS light HAL keeps the
  low byte. `Panel calibration` now sets it to 8 (AOSP 8-bit color); tested by bind mount + framework restart: the panel uses
  7..365 without wrapping. HyperOS also drops temporary brightness changes closer than 16 ms (DisplayPowerController), harmless.
- 20/12/2026 — Brightness, second cause: BrightnessSynchronizer.brightnessFloatToInt (mist framework.jar) maps the float to
  1..MIUI_BRIGHTNESS_ON, read from config_screenBrightnessSettingMaximum_hyper, which the mist AospFrameworkResOverlay sets to
  4095. With backlightBit 8 the color still took the low byte. `Panel calibration` sets it to 255; tested by bind mount and a
  framework restart: the panel goes 1..365 in order and the owner confirmed the slider works. Both values go into the next
  product image (now only bind-mounted until a reboot).
- 20/12/2026 — Updater crash found: ro.control_privapp_permissions is `enforce` (the system_ext build.prop overrides the
  bring-up `log`), and when PermissionService re-evaluates the Updater (first boot, OTA, APK timestamp) it stops system_server in
  onSystemReady because the Updater's 16 signature|privileged permissions are not allowlisted. Checked both ways by bind mount
  and framework restart (new APK timestamp): with the allowlist no warning and no crash, without it the crash comes back. The
  allowlist is now `port/product/ROM updater/files/etc/permissions/privapp-permissions-hyos-updater.xml` (all devices; the S20+
  had the same latent crash at the first boot after each update). The bring-up `log` line was removed.
- 20/12/2026 — SELinux sweep of the running HyperOS: module `platforms/exynos9611/port/vendor/HyperOS SELinux access on Exynos 9611`
  (9 read grants: vendor_default_prop for system_server, zygote, cameraserver, mediaserver, bpfloader, artd; the notch property;
  default_prop for the camera and GNSS HALs). Types are resolved to the vendor type or the versioned public type; the rest
  (turbosched/frc are system_ext types, linkerconfig/aconfigd/dex2oat are not public) is skipped. The whole policy compiles.
- 20/12/2026 — Visual level and blur: mist declares computility level 1 and no background blur; MiuiBooster accepts levels 1..4
  (version 2024..2050). Module `platforms/exynos9611/port/product/HyperOS visual level` sets MID (2) and the blur properties;
  tested live. Blur "cut" and animations missing frames: perfetto showed the SystemUI on the Cortex-A53 cores (top-app
  cpu.uclamp.min 0, latency_sensitive 0: the LineageOS power HAL owns those nodes and gets no hints under HyperOS); 55 frames
  drawn out of 629 animation ticks, 575 with uclamp 20 + latency_sensitive on top-app (module
  `platforms/exynos9611/port/system/UI scheduling boost`). The owner confirmed the animations are fine. PassBlur itself
  works on the F41 (SurfaceFlinger draws wallpaper/launcher/shade pass blurs; no "nothing to draw"); the index-0 guard of the
  S20+ notes does not block here (drawPassBlurIfNeed logs index 0 and still draws, 0x61a00c). Still missing: the glass/blur on
  the cards (tiles panel and slider stay opaque); the glass material switch made them worse and was reverted. Open: why the
  power HAL gets no hints; card blur (view-level MiBlur).
- 20/12/2026 — Separate control center (as on the S20+): MiuiSystemUI forces the unified panel on a CN "Lite 2" phone
  (FORCE_USE_QS_PANEL; mist sets ro.config.low_ram.version=2 and threshold 99 GB) and ignores use_control_panel; only
  `debug.sysui.use_control_center=1` wins. With it SystemUI crashed (SIGSEGV in hwui SmoothCorner::drawSmoothCorner, from
  MiBlurBlend) when the control center opened: SurfaceFlinger initBootProperties writes persist.sys.support_view_smoothcorner
  (and the window/mishadow/hwui corner props) false when min(V1 cpu, gpu computility) <= 3 (mist: 2/1), and libhwui only
  creates the per-RenderThread SmoothCorner when the view prop is true. Xiaomi override persist.sys.smoothcorner_mishadow_overlay=1
  keeps them on. Modules: `platforms/exynos9611/port/product/Separate control center` and the overlay prop in `HyperOS visual
  level`. Tested live; the settings switch to unify the panel again has no effect with the debug property.
- 20/12/2026 — Black background behind folders and the control center transitions: root cause is AFBC. The LineageOS
  gralloc.universal9611 allocates GPU-only buffers (usage 0x300, e.g. the SurfaceFlinger PassBlur target 270x585 handed to the
  launcher) as AFBC (alloc format at +0x50 bit 32; HWC buffers 0xb00 are linear). The HyperOS 4 launcher (Flutter/Impeller on
  Vulkan) imports that AHardwareBuffer, and the Mali-G72 Vulkan driver (1.1.213) reads AFBC as linear with modifier 0
  (scrambled blocks, Impeller texture dump `Mi_ComposeTextures`) or as zeros with an AFBC modifier; EGL clients (hwui,
  SurfaceFlinger) read AFBC fine, the S20+ G77 driver too. Evidence path: SurfaceFlinger PassBlur log (DEBUG_SF_PASS_BLUR poked
  at libsurfaceflinger +0xd5dc76) shows the buffers drawn and queued; `debug.flutter.texture_dump=1` set while the launcher runs
  dumps the Impeller textures to /sdcard/texture_dump; a handle probe showed the alloc format. Ruled out on the way: Lite mode,
  blur algorithm (GaussianV2 is already the SurfaceFlinger choice), V1 levels, Impeller GLES backend, rt_alias, onscreen backdrop,
  SurfaceFlinger on Vulkan (black screen). Fix: the AIDL allocator adds the Mali private usage NO_AFBC (bit 29) to GPU-only
  requests when `ro.vendor.hyos.gralloc.no_gpu_only_afbc=1` (module `platforms/exynos9611/port/vendor/Linear GPU-only
  buffers`); tested live (allocator bound from a tmpfs, since /data is nosuid and init cannot transition from it): folders open
  over the blurred wallpaper. During the tests a crash loop of framework restarts triggered RescueParty (reboot,rescueparty, no
  data or settings lost); persist.sys.disable_rescue=true was set for the rest of the live tests and removed afterwards.
- 21/12/2026 — MIUI Lite 1 and the view blur cost. The test unit has 4 GB of RAM (3.6 GB visible). Lite props removed live
  (ro.config.low_ram.version/threshold_gb deleted): no gain and animations lagged more, reverted. Lite 1 (version 1, threshold
  99 kept; miuix isMiuiLiteV1 is level < 2) felt the same as Lite 2 and drops the Lite 2 restrictions (forced QS panel, no
  Xiaomi multi-window): module `platforms/exynos9611/port/product/MIUI Lite 1`, not built yet. Lag in apps such as the storage
  manager (com.android.fileexplorer): GPU clock is not the cause (some system process holds a 949 MHz min lock, near the
  1053 MHz max; load 80-92 %, 74 °C); perfetto showed every app frame late, ~36 ms draw and ~20 render passes per frame (the
  HyperOS view blur), RenderThread asleep waiting on the GPU in queueBuffer/eglSwap. With
  persist.sys.background_blur_supported=false (live only): 7.6 ms draw, ~1 pass per frame, SurfaceFlinger late frames 465/496
  -> 284/619. Blur stays on in the builder by the owner's decision: in Lite 1 the user can turn it off in Settings. com.miui.voiceassist used
  9 s of CPU in 20 s in the background (not investigated).
- 21/12/2026 — Device features: new module `devices/f41/port/product/Device features` (apply.sh + features.txt) replaces
  values in the donor mist.xml: support_max_fps and smart_fps_value removed (Settings drops the refresh rate option; owner's
  choice), is_only_support_keycode_goto removed (the HyperOS AOD app offered only the 10 s tap mode; the owner confirmed
  every AOD mode is offered after the live test), battery_capacity_typ 6000
  (charge_full_design on the phone), no NFC/SE route, IR, Hall sensor, heart rate sensor or LED color (sensorservice and
  /sys/class/leds checked), single-band GNSS, no LHDC. Missing names fail the build; reapplying gives the same file;
  tests/test_port.sh passed. Applied live through a bind mount (tmpfs, system_file label) and a framework restart; not built.
  AOD itself already worked (display DOZE, SurfaceFlinger powerMode Doze, clock drawn). apply.sh also accepts "-name"
  (removal). Left as is on purpose: support_12bit_backlight (brightness already works with backlightBit 8), display_width and the knock
  area, AOD, camera and display-effect keys (to revisit with the camera and display feature work).
- 21/12/2026 — Xiaomi AI removed. XiaoAi (com.miui.voiceassist) burned CPU: started for a content provider, ~20 s of CPU
  in its initialization retrying com.xiaomi.security.devicecredential.ISecurityDeviceCredentialManager (not registered:
  Xiaomi TEE) and the SdcProvider TEE device id (3 s timeout), then killed by ActivityManager ("timeout publishing content
  providers") and started again on the next query. At the owner's request every Xiaomi AI app goes: module
  `platforms/exynos9611/port/product/No Xiaomi AI` (XiaoAi + overlay/proxy/permissions, mibrain speech engine,
  aiasst vision/service, AIService, AICR, Taplus), and `support_main_xiaoai=false` in the f41 Device features module.
  Props checked: ro.ai.is_hyper_ai is already false and ro.ai.transparent.sandbox.enabled is read only by AIService.
  Tested live with pm disable-user and a framework restart: no crash. Not built.
- 21/12/2026 — RAM management. State (56 min up): 3.6 GB, ~1.3 GB available, zram 4 GB lz4 (~3.9:1) plus the Xiaomi
  memory extension writeback (extm 4.0, 1 GB on dm-49), swappiness 100, page-cluster 3, PinnerService locking 185 MB
  (framework.jar, services.jar and its odex; left as is). The load average of 16-23 is ~16 kernel threads always in D
  state (8 TEEGRIS tz_worker, 5 simpleinteractive governor, RPMB), not CPU load. Workload: 9 apps x 3 rounds with
  am start -W. Every launch was cold. Killers: (1) miui-services ProcessMemoryCleaner (IMR) uses the first value of
  each persist.imr.wm.mb.* list up to 8 GB, values for 8 GB phones, so it killed the previous app on every switch
  ("clean_up_mem"); (2) the HyperOS lmkd (killinfo kill_reason 254, shown as "cw"; min_adj 702) whose PSI stall
  limits persist.sys.mi.psi_complete_stall/partial_stall default to 70 ms, so every launch was a critical event.
  The lmkd prop table (defaults, RAM tiers lowermem <= 4 GB...) was decoded from its property_get calls. Results:
  original 2.42 s average launch; IMR scaled (right after a framework restart, noisy); + PSI 700/200 1.88 s; Xiaomi
  strategy off (persist.sys.mmms.switch=false) 2.02 s, no gain, kept on; + page-cluster 0 1.80 s, swap-in and refaults
  cut by more than half. Launches stay cold: the fixed base takes ~1.1 GB (system_server 347 MB, SystemUI 218 MB,
  SurfaceFlinger 174 MB, launcher 167 MB). Module `platforms/exynos9611/port/system/Memory tuning for 4 GB`.
  At the owner's request the Qualcomm-only apps, China-only apps, Mi Fitness, Services & feedback, Mi Remote and the
  wallet/payment stack go: `product/` and `system_ext/No Qualcomm, Chinese and payment apps` (66 packages disabled live,
  framework restarted, no crash; Gboard stays default; SIM 1 was already out of service before, registration denied).
  Not built.
- 21/12/2026 — Sound effects: mist MiSound investigated (`docs/misound-exynos9611.md`). The CPU engine `libmis6.so` is
  portable but AArch64 only, while the M21s audio HAL is Samsung's closed ARM32 blob (kernel/drivers are 64-bit); on the
  mist itself the CPU engine only handles hearing compensation, ear canal scan, Sound ID and a 10-band EQ (the rest is
  Qualcomm DSP). Plan: 32-bit effect + 64-bit libmis6 service over shared memory. Nothing built.
- 21/12/2026 — Dolby: the S20+ `vendor/HyperOS Dolby control` module now also serves the M21s (moved to
  `port/vendor/HyperOS Dolby control`, PLATFORMS=exynos990 exynos9611). The f41 LineageOS vendor has the same
  `audio_effects.xml` entries (library "dap" = libswdap.so, uuid 6ab06da4-...) but the Samsung DAX3 only in lib (32-bit
  HAL); the wrapper is already built for ARM32. Live test (tmpfs bind mounts, audio HAL restart): the HAL mapped
  libswdap_hyos.so and libswdap.so and DlbDlbEffect answered descriptors; audioserver could not read the Dolby props
  (vendor_default_prop label), which the module relabels at build time, so MiSound's Dolby switch needs the next image.
  Dry run of apply.sh on the real f41 vendor files passed. Mounts removed afterwards. Not built.
- 21/12/2026 — Virtual A/B status (read-only check on the M21s). In place: slot `_a` partitions in super (metadata slot
  count 2, groups group_basic_a/_b), slotselect mounts (system_a ... on dm), `ro.build.ab_update` and the mist
  `ro.virtual_ab.*` props (compression, xor, userspace snapshots, batch writes and io_uring all true), the AIDL
  IBootControl registered, update_engine_lazy present, /metadata/ota with an empty state. Missing for a real OTA:
  (1) kernel 4.14 has no `dm-user` (snapuserd for compressed/userspace snapshots) and no io_uring; `DM_SNAPSHOT=y`, so
  either port drivers/md/dm-user.c (1140 lines, from the 4.19 lineage-universal9830 tree) or build f41 OTAs as legacy
  Virtual A/B (compression and userspace snapshots off for this device, payload with --no-vabc); the io_uring prop
  should go false either way (the nezha donor had it false); (2) nothing: the slot choice already works (corrected the
  same day, see the ShitBootloader entry below; the first version of this entry said it was missing); (3) a single boot partition (kernel updates need the S20+ style slot kernels);
  (4) the OrangeFox_f41 recovery has no A/B awareness or decryption (/data does not mount), so no rescue path besides a
  Heimdall reflash. The KernelSU `bootctl` only speaks HAL 1.0 and cannot query the AIDL HAL. Nothing changed.
- 21/12/2026 — ShitBootloader on the M21s: read-only survey, nothing built or flashed.
  Correction: the slot choice from misc works. `init/hyos_ab.c` (patch `0001`) is in the installed kernel; its log on CACHE
  says "slot _a: priority 15, tries 1, successful 1 ... booting slot _a" and misc has the BCAB table. The
  `androidboot.slot_suffix=_a` at the end of /proc/cmdline is written by that patch, not fixed by the boot image.
  Ready: slot selection, boot timer and CACHE logs (`0008`, `0019`), CONFIG_KEXEC and the kexec patches (`0009`, `0015`-`0018`,
  `0022`, `0023`), the loader hunks (`0021`, `0035`: DECON of dpu20, TMU; never run on a device), prism (1 GiB, still Samsung's,
  label `prism`), `RESCUE_PARTITION` in platform.conf, volume keys, `sec_touchscreen` and `timed_output/vibrator`.
  Memory: running kernel 0x80080000-0x82f28fff, first bank up to 0xbaafffff, `el2_code` at 0x87000000 (2 MiB). A second kernel of
  the same size above it ends near 0x85f30000, so it fits, but `KERNEL_LIMIT` of the SBL slots.c (0x88000000, S20+) must be
  0x87000000 here. AUX range 0x99400000-0xba000000: inside RAM and clear of the Samsung logs (0x91202000-0x91b88000); the
  debug-snapshot addresses are not in the logs and still have to be read. EL3 write-protects the kernel text here too
  (`exynos_protect_kernel_text`), which the SBL already handles by reserving it.
  Missing: (a) SBL: per-model memory limits, its device checks and a build without vibrator firmware (`kernel_slot.sh` requires the
  CS40L25 files); (b) a 9611 loader fragment and `--loader` in `scripts/exynos9611_kernel.sh`, `KERNEL_LOADER_CONFIG`; to be
  removed there: TZDEV, UFS_SRPMB, EXYNOS_KERNEL_PROTECTION, CONTENT_PATH_PROTECTION, SECURE_LOG, SDM, HDCP2, plus camera, MFC, Mali, sound,
  modem, SCSC and USB; FMP stays for UFS; (c) the rescue and kernel slot modules are in the exynos990 layer and edit
  init.exynos990.rc.
  Order: 1) SBL as /init of the current kernel (menu, recovery, Download, logs; no kexec), 2) rescue module and slot files,
  3) loader kernel and kexec. Unknown until tested: PSCI v0.1 CPU handling on kexec, the panel hand-over and TEEGRIS after the loader.
- 21/12/2026 — ShitBootloader stage 1 image built, **not flashed or tested**: `ShitBootloader/scripts/build.sh --base <installed boot>
  --model F415F`, output in `out/shitbootloader/f41/` (.img, recovery .zip, and `boot_original_backup.img`, the boot read from the phone,
  SHA-256 264faf69f0360e1e..., equal to the partition). Checked: kernel, DTB, command line and
  addresses identical to the installed boot, original init intact as `/init.android`, `hyos990.ab` kept, AVB footer present, partition
  size; the installed kernel meets the SBL requirements. Image SHA-256 4ef296e15c7c1017... To check on the first boot:
  menu drawing, touch, volume keys, vibration, screen kept until the boot animation, /cache/shitbootloader logs.
- 21/12/2026 — ShitBootloader stage 1 **flashed and booting** on the M21s (boot partition written as root with read-back check; the previous
  boot is `out/shitbootloader/f41/boot_original_backup.img`). 0.3.3 started Android but counted confirmed boots as failures (log collector mount lost
  with the SBL /dev, then EACCES from SELinux); 0.3.4 fixes it in the SBL, flashed (SHA-256 042d5cf306c8a9af...), boot=confirmed recorded.
  The false failure counter was cleared. Pending: the owner's report of the screen, touch, Volume +/- and vibration. The builder does not
  put the SBL in the f41 boot image yet: a new boot flash from the packages removes it.
- 21/12/2026 — ShitBootloader 0.3.6 on the M21s (boot SHA-256 7a165c3859e50c87...). 0.3.5 made the menu show during the countdown (confirmed by the
  owner; the dpu20 pan does not set up the DECON window), the failed boot counter reads confirmed boots correctly, and 0.3.6 swaps red and
  blue (the selection was orange). Confirmed by the owner:
  colors, pause by touch, tap on "Boot system", Volume + (OrangeFox) and Volume - (Download). Vibration in the menu is not felt (60 ms pulse,
  probably too short for this motor); left out by the owner's choice.
- 21/12/2026 — The packages keep the ShitBootloader: `BOOTLOADER_MENU=yes` in `device.conf` makes `scripts/package.sh` put the menu in the
  boot.img of every f41 package (recovery ZIP, Odin, kernel ZIP). Checked with a kernel ZIP: kernel, DTB and ramdisk identical to the boot
  running on the phone (SBL 0.3.6), only the AVB signature differs (project key). Not flashed. The port work_dir is incomplete (new modules not
  applied yet), so that check used the fstab of the installed boot. Also found: `out/kernel/out-lineage/f41` was older than the installed kernel (before
  KernelSU-Next v3.4.0-legacy); it now holds the output of Actions run 50690406015, the Image of the phone (db0b75d4d22dea0d...), whose
  series is the one in the repository.
- 21/12/2026 — App window corners: HyperOS rounds the window in gestures and open/close animations with the framework
  `rounded_corner_radius{,_top,_bottom}` (SurfaceFlinger showed 60/48 px, the panel radii set by `Panel calibration`; mist: 144 px), which
  looked square. Now 40 dp (110 px) in the four corners; the screen corner masks keep 60/48 px (separate images). Tested with the rebuilt
  DevicesAndroidOverlay bind-mounted and a framework restart, confirmed by the owner. Goes into the next product image.
- 21/12/2026 — Fingerprint: Settings had no fingerprint entry although the LineageOS Samsung AIDL HAL (EGISTEC ET520, rear) was
  registered; HyperOS FingerprintServiceStubImpl.isFpHardwareDetected() needs `persist.vendor.sys.fp.vendor`. New module
  `devices/f41/port/vendor/Fingerprint on HyperOS` (value ET520, the sysfs sensor name). Tested live with setprop: the entry
  appeared, the owner enrolled a finger and unlocked with it. Goes into the next vendor image.
- 21/12/2026 — Double tap to wake over the AOD: the touchscreen (Melfas MSS100) went back to normal mode when the AOD put the
  display in DOZE (power HAL INTERACTIVE hint), so double tap only worked with the screen fully off. Fixed for every device by
  `port/product/Touch low power during AOD` (docs/d2tw-aod-samsung.md); confirmed by the owner with the resource bind-mounted.
  Pending: the HyperOS double tap switch has no effect here (no ITouchFeature HAL; the exynos990 module could serve the Melfas
  driver, which has `aot_enable`, `singletap_enable` and `glove_mode`).
- 21/12/2026 — MIUI keyboard bar for Gboard (`port/system_ext/Gboard keyboard bar` and `port/product/Gboard keyboard bar`,
  docs/miui-keyboard-bar.md): tested live by bind mounts, owner confirmed the bar and the spacing. Live, the changed
  miui-framework.jar made zygote drop the framework boot image; check odrefresh after the next image. While testing, force-stopping
  Gboard made the system switch the default keyboard to com.xiaomi.type (killing the process keeps it).
- 21/12/2026 — dm-user for compressed virtual A/B: kernel patch `0041` backports `dm-user` (from the 4.19 universal9830 tree, Android
  Common Kernel module by Palmer Dabbelt / Google) with the 4.14 mempool API; `CONFIG_DM_USER=y`. Compiled locally on the 4.14 tree
  (W=1, no warnings) and the whole series applies from the pinned commit; kernel built on Actions, not flashed yet.
  `port/vendor/Virtual A-B` now forces `ro.virtual_ab.io_uring.enabled=false` (no io_uring on 4.14; mist said true). With both, OTAs
  can use the default VABC payload like the S20+, instead of a legacy `--no-vabc` one.
- 21/12/2026 — Kernel with `dm-user`: Actions run 50937840108 (series b8e495e7..., `CONFIG_DM_USER=y`), now in
  `out/kernel/out-lineage/f41`; the phone's kernel (run 50690406015) kept in `out/kernel/out-lineage/f41-20261220`. Kernel ZIP
  `HyOS990_kernel_f41_20261221.zip` (boot SHA-256 0293f3d8...): against the flashed SBL 0.3.6 boot (7a165c38...) only the kernel
  differs (DTB, ramdisk with the SBL and command line identical, partition size, AVB footer). Not flashed.
- 21/12/2026 — Images with every module of the day (corners, fingerprint, double tap over the AOD, Gboard keyboard bar, Dolby, Lite 1,
  memory tuning, app removals, io_uring off): base→images 20:50–21:19, then patches→images 21:45–22:12 (all 63 modules redone), no
  `--fast`. First VABC OTA `out/ota/f41-lineage/HyOS990_f41_0.3.3_ota.zip` (3.9 GB, xz, release key, 34 min); a legacy `--no-vabc`
  run was stopped. Not applied: the `dm-user` boot goes first, the payload never carries `boot` (docs/virtual-ab.md). The bring-up
  debugging module is still enabled (test build).
- 21/12/2026 — MiSound settings closed on the phone: empty effect list (no Dolby props in the installed vendor, no Dirac); fixed by the
  Dolby module in the next image (docs/misound-exynos9611.md).
- 21/12/2026 — Live testing notes: shell-fabricated overlays cannot hold dimensions and vanish at a framework restart (tests used
  bind-mounted rebuilt overlays); stacked bind mounts over one target mixed their sources (use a new file per version); the PC had
  8.4 GB free on `out/` before the build, the bring-up copies `out/tmp-img` and `out/tmp-dex` of 20/12 were removed (16 GB free).
- 21/12/2026 — `dm-user` boot flashed (root dd after checking the flashed one was SBL 0.3.6 7a165c38...; read back 0293f3d8..., WRITE OK)
  and booted: kernel `#1 SMP PREEMPT Tue Dec 22 00:55:58 UTC 2026` (run 50937840108), `dm_user_init` in kallsyms, SBL 0.3.6 judged the
  previous boot confirmed (0 failures) and started Android on this kernel, this boot confirmed in the CACHE logs. `ro.virtual_ab.io_uring.enabled`
  is still true until the new vendor (the OTA) is installed. Next: apply the VABC OTA to `_b`.
- 21-22/12/2026 — **In progress (stopped at the owner's request): first VABC OTA on the M21s, slot `_b` does not finish booting.**
  Done: `HyOS990_f41_0.3.3_ota.zip` pushed to `/data/ota_package` (SHA-256 2ae17662... on both sides, `ota_package_file`), applied with
  `update_engine_client --update --offset=720 --size=3877863903 --headers=...`: VABC writer, snapshots of `_b` created, `kSuccess` and
  `UPDATED_NEED_REBOOT` in 491 s (warnings only: one otacerts key tried before the right one, no AVB slot data). misc before the reboot:
  `_a` priority 14 successful, `_b` priority 15, 6 tries, not successful. `_b` boots through first-stage snapuserd
  (`-user_snapshot -io_uring` from the snapshot state written by the old vendor; the 4.14 kernel has no io_uring).
  Errors seen (CACHE logs in `/cache/hyos990-logs`, copied to the session scratchpad):
  1. First `_b` boot: on-device boot image compile (dex2oat `dirty-image-objects`, the changed miui-framework.jar) and app dexopt
     ran past the 300 s kernel boot timer, which rebooted to OrangeFox (`last copy bootloader at 299 s`).
  2. Second `_b` boot: timer confirmed by hand at 80 s (`echo 1 > /proc/hyos_boot_watchdog`), then at 179.99 s
     `init: Service vold has 'reboot_on_failure' option and failed, shutting down system`; the collector recorded `motivo=RescueParty`.
     Read on 22/12: vold did not fail by itself. A shutdown was already running at 179.35 s (init stopped keystore2 and the
     keymaster, then SIGKILLed vold), requested by RescueParty, Android's reboot after a system process crash loop; vold's
     `reboot_on_failure` only makes its kill show up as a failure. Which process crash-looped is not known yet.
  3. Third `_b` boot: rebooted to recovery by hand (shell) at ~100 s.
  4. ShitBootloader 0.3.6 counted every one of these boots as confirmed (`failed boots in a row: 0`): the collector's last copy at a
     reboot writes `boot=confirmed` even when the boot timer or init caused the reboot. To fix in the collector or the SBL check.
  State now: phone in OrangeFox, `_b` tries left unknown (each unconfirmed boot uses one; at 0 the kernel picks `_a`, never tested);
  the merge never started, so `_a` is untouched. The dm-user boot itself is fine (booted `_a` before the OTA). Live bind-mount tests are gone.
- 22/12/2026 — **Cause of the `_b` loop found** (logcat captured live over adb from a fresh `_b` boot): every system_server death is a
  `java.lang.OutOfMemoryError` with growth limit 37748736 (36 MB heap) in several threads (NetworkBoost SLAAppLib, MiuiWifiService,
  NetworkPolicy, AlarmManager, ConnectivityService); RescueParty counted the system_server crashes (4) and rebooted. The `Dalvik heap`
  module wrote its props with `@vendor/build.prop`, a path relative to the vendor root, so they went to a `vendor/vendor/build.prop`
  nothing reads, and the 21/12 vendor had the HyperOS 36m heap again; `Linear GPU-only buffers` lost `ro.vendor.hyos.gralloc.no_gpu_only_afbc`
  the same way. Slot `_a` worked because those props were applied by hand to the installed vendor on 20/12. Fixed: both props.txt
  without the `@` line, and `scripts/port.sh` now refuses `@<partition>/...` that would create a new file inside that partition
  (system excepted). Needs a new vendor image and OTA. Still open: the first boot after an OTA ran past the 300 s boot timer.
- 22/12/2026 — **Intended next steps (1 and 2 done the same day, see the next entry):**
  1. Return to slot `_a`: the owner chose editing the slot table in `misc` from the recovery so `_b` is marked unbootable and the kernel
     picks `_a` (alternative: boot the system until `_b` runs out of tries). Back up `misc` first and read it back after the write.
  2. On `_a`, cancel the pending update (`update_engine_client --reset_status`) so the `_b` snapshots are dropped.
  3. Rebuild from the patches stage (vendor with the Dalvik heap and the AFBC prop in its main build.prop) and generate a new VABC OTA.
  4. Before applying it again, keep the first boot after an update from hitting the 300 s kernel boot timer (on-device boot image
     compile and dexopt took longer), for example a longer deadline for the first boot after an update.
- 22/12/2026 — **Back on slot `_a`, pending update cancelled** (steps 1 and 2 above, at the owner's request).
  - misc is `/dev/block/sda18` (1 MiB). Its `bootloader_control` (offset 2048) before the write, CRC valid: suffix `_b`, `_a` priority 14,
    tries 1, successful; `_b` priority 15, **2 tries left**, not successful; merge_status 0.
  - Backup of the whole partition (SHA-256 480f774aebb87775...) in `out/backup/f41-misc-20261221/misc_before.img`, with the 32-byte tables
    before and after and the decoder used (`bcab.pl`), and on the phone in `/cache/hyos990-misc-before-slot-a.img`. To undo, write it back to
    misc.
  - Written from OrangeFox (root `dd` of the 32 bytes): suffix `_a`, `_a` priority 15 (still successful), `_b` priority 0, tries 0, not
    successful, CRC recomputed (`d73fd87c`). Read back from the disk after dropping the caches: 7 bytes changed in the whole partition, all in the
    table (suffix, the two slot bytes, CRC); partition SHA-256 ef305d1da6bb2bd6...
  - Rebooted to the system: the kernel picked `_a` (`ro.boot.slot_suffix=_a`), `sys.boot_completed=1` about a minute after the reboot, 0.3.3.
    libsnapshot had already handled the boot as a rollback: `Update state: none`, `/metadata/ota/snapshots` and `/data/gsi/ota` empty,
    `persist.sys.abreuse.otastatus=ota_rolledBack`.
  - `update_engine_client --reset_status` (root): exit 0; update_engine logged "Slot switch cancelled", "ResetUpdate resetting update state and
    deleting snapshots" and cleared the update complete marker. The misc table was not changed by it (same CRC).
  - Next: steps 3 and 4.
- 22/12/2026 — **OrangeFox_f41 opens the HyOS990 `/data` and follows the A/B slot** (owner's request, so a failed OTA can be
  inspected and rolled back from the recovery; details in OrangeFox_f41 `AGENTS.md`, commits `2223ab6`, `6cce8f5`).
  - Decryption as in OrangeFox_y2s, with the LineageOS f41 TEE files and a HIDL gatekeeper built here
    (`bash scripts/gatekeeper_build.sh f41 --output out/gatekeeper/f41`, SHA-256 `c16de828…`). Tested: metadata decrypted
    (`dm-8`), PIN accepted with `adb shell twrp decrypt <PIN>`, `/sdcard` readable.
  - `hyos_slot` in the recovery reads and changes the `misc` slot table of the kernel (`hyos_slot`, `set-active _a|_b`,
    `unbootable _a|_b`); the recovery mounts the last booted slot when confirmed, else the confirmed one, and its fstab and
    `twrp.flags` now name the `_a`/`_b` logical partitions (the old bare LineageOS names no longer existed).
  - Found on the way: the F41 S-Boot loads the recovery (and boot) ramdisk at `0x89000000` and writes the device tree at
    `0x8a000000`, so a boot image ramdisk must stay at or below 16 MiB. The first image (17.4 MB) looped on the splash (xz
    cut, kernel panic in `exynos_gpu_cooling_init`); the previous recovery was written back with Odin from Download mode
    (`out/flash/f41/recovery-backup-20261222.img` and its `.tar`). The same limit applies to the HyOS990 f41 boot.img
    (ShitBootloader menu ramdisk), not checked by `package.sh` yet; the installed one has 2,770,632 bytes.
  - Installed recovery: run 51012879804 (`ddfd86b4…`). Key check afterwards (owner's approval): the system booted on `_a`
    (boot completed in about a minute), `/data` on `dm-48`, and `cmd lock_settings verify` with the PIN unlocked user 0
    (`sys.user.0.ce_available=true`, `/data/media/0` with its real names): the recovery did not break the keys.
- 22/12/2026 — OrangeFox_f41 fastbootd now uses the HyOS990 slots (AOSP HIDL boot control HAL in the recovery, OrangeFox_f41
  `2a258e0`, image `e097e97b…`): `current-slot a`, `slot-count 2`, `slot-unbootable:b yes` from the misc table; decryption and
  the PIN still work in that recovery. An intermediate image (`7b00ed5f…`) had a VINTF manifest that did not parse (passthrough
  HAL without `arch`), which kept the keymaster from registering in the recovery only. Logical partitions can now be flashed
  from fastbootd to the right slot (not tried yet).
- 24/12/2026 — **Memory: apps no longer killed on every switch** (owner: improve memory use, dalvik.vm and anything else, as
  a priority; tests on the M21s while the owner was at work, battery 35-37 °C throughout). 0.3.3 on `_a`, 1 day 21 h up.
  - State: 3.5 GB, ~1 GB available, zram lz4 ~5.9:1, load average ~18 from ~16 kernel threads in D state (TEEGRIS
    `tz_worker`, `simpleinteractive`), not CPU. Fixed base: system_server ~350 MB, SurfaceFlinger ~270 MB (212 MB of it
    GPU buffers), SystemUI ~180-240 MB, launcher ~170-200 MB.
  - Benchmark (scratchpad `m21bench.sh`: framework restart, 4 min settle, 10 apps x 2 rounds with `am start -W`): 18 of 19
    launches cold, average 2.31 s, cached processes 11 MB. Every app died with `LOW_MEMORY` from the HyperOS lmkd, kill
    reason 254 "cw", min_adj 702, with ~1 GB available.
  - Read from the lmkd code (`out/analysis/f41-mem/lmkd`, SHA-256 `4b4a42ce…`; `persist.sys.mmms.log.switch` shows
    `MI_LOG_KILLNFO`/`MI_LOG_MEMAVA`): the cw kill is armed while the kernel's free pages are below
    `mi_mms_freemem_throttled_thread` (19200 pages, 75 MB; the M21s keeps 3-20 MB free) and, with
    `persist.sys.mmms.mediummem.thread.enable` false (default), kills without looking at the available memory; with it
    true it also needs memavailable below `persist.sys.mmms.cwpm.thread` (pages, default 192000). Other switches tried:
    `improve_cw_kill`, `cwpm.enable` and a lower throttle alone did not hold (7-9 of 12 cold); `persist.sys.mmms.switch=false`
    was worse (12 of 12 cold, 38 kills).
  - With `mediummem.thread.enable=true` and `cwpm.thread=102400` (400 MB, the lmkd's own previous-app threshold): rounds
    2-3 of 6 apps x 3: 0 of 12 cold, 1 kill (was 9/12 and 23-37); the 10-app benchmark 18/19 -> 7/20 cold, 2.31 s -> 1.83 s,
    the heaviest apps (browsers, Play Store, file manager) still cold at times; ~720-770 MB stayed available.
  - Dalvik: the AOSP 2 GB free-space policy (0.75, 512k, 8m) cut the Java heap of the fixed processes from 260 MB (147 MB
    free) to 171 MB (59 MB free); warm launches 316 ms -> 301 ms (no cost); the resident gain is small (within the noise
    of the PSS totals).
  - In the modules (not built): `platforms/exynos9611/port/system/Memory tuning for 4 GB` (the two lmkd props) and
    `devices/f41/port/vendor/Dalvik heap` (0.75/512k/8m). Live on the phone: the lmkd props (persist) and the Dalvik values
    until the next reboot; the debug log prop removed.
  - Seen on the way: `gpsd` (vendor GNSS) crashed once during the benchmark (tombstone_14, 05:17); churn of useless
    services restarting and being killed (`com.qualcomm.qti.workloadclassifier`, already in the remove list of
    `system_ext/No Qualcomm, Chinese and payment apps`, `com.xiaomi.aiservice`, `aicr:cognitionService`, `com.xiaomi.ab`).
    Still to check: whether the S20+ (8 GB) lmkd has the same cw behaviour.
- 24/12/2026 — **New OTA and the first-boot timer** (owner: new M21s OTA, find where the bootloop comes from). The loop of
  22/12 had two causes: the 36m Dalvik heap (fixed on 22/12 in the module, now in an image) and the 300 s kernel boot timer
  firing during the first boot after the update (ART boot image compile and app optimization).
  - Kernel patch `0042` of the 9611 series: when the slot choice (`init/hyos_ab.c`) boots a slot not marked successful, the
    boot timer deadline goes to 900 s (`hyos_boot_watchdog_trial`, weak stub when the collector is not built); a deadline set
    with `hyos.boot_timeout=` is kept. Built on Actions run 51574111845 (series `3c622c57…`, Image `d1eba008…` with the new
    message); now `out/kernel/out-lineage/f41`, the previous dm-user kernel kept in `out/kernel/out-lineage/f41-20261221`.
    Kernel ZIP `HyOS990_kernel_f41_20261224.zip` (SHA-256 `501de0e9…`): boot header v2, ramdisk 2,770,632 bytes (the
    ShitBootloader menu, same size as the installed one, under the 16 MiB limit).
  - Images 0.4.3 (`./build.sh f41 --from base --to images`, 08:20-08:38) with today's modules: vendor Dalvik 0.75/512k/8m,
    the two lmkd props in system, Gboard in, MiType out. Full VABC OTA `HyOS990_f41_0.4.3_ota.zip` 3,887,316,255 bytes
    (23 min), manifest `out/ota/f41/0.4.3` (no incremental: no f41 base was saved).
  - Not flashed or installed (needs the owner): order planned: back up boot, flash the 20261224 kernel (boot written as root
    with read-back check, or the ZIP from OrangeFox), check a normal boot, then the OTA through the Updater with a local
    manifest, watching the first `_b` boot (`/proc/hyos_boot_watchdog` should show `prazo=900`).
- 24/12/2026 — **0.4.3 installed through the Updater; the first `_b` boot finished within the 900 s deadline** (owner's OK).
  - Kernel: `boot` backed up (`out/backup/f41-boot-20261224/boot_before.img`, `0293f3d8…`, the dm-user boot); the
    20261224 boot (`cc4c03e6…`) differs from it only in the kernel (Image `d1eba008…`; SBL 0.3.6 ramdisk, DTB and command
    line identical; `dtbo` already identical, not written). Written as root with `dd`, read back equal. Normal boot on `_a`:
    `boot_completed` 86 s after the reboot command, `prazo=300` (confirmed slot), SBL: previous boot confirmed.
  - OTA: both parts pushed to `/data/local/tmp/hyos-ota` (MD5 `b5df92a5…`, equal), busybox httpd on 127.0.0.1:8099 and
    `resetprop ro.hyos.ota.manifest` (scratchpad `ota_serve_f41_dev.sh`). The Updater (9.7.5) offered 0.4.3 (3707.2M),
    downloaded it in about a minute, update_engine applied the 2420 operations in 8 min (12:10-12:18, no postinstall) and
    reported `kSuccess`. "Reiniciar agora" in the Updater rebooted; the lock screen notification action did nothing while
    locked.
  - First `_b` boot: `hyos_ab: slot _b not confirmed: 5 tries left` and `HyOS990 boot timer: slot not confirmed yet,
    deadline 900 seconds`; timer confirmed at 76 s (the bring-up rule confirms at `init.svc.zygote=running`),
    `boot_completed` at about 143 s of uptime. misc afterwards: `_b` priority 15, successful; `_a` 14, not successful.
    Snapshot merge completed in 146 s (757 MB of COW). system_server up without a crash, no RescueParty or OutOfMemoryError
    (the 22/12 loop's 36 MB heap is gone: `heapgrowthlimit` 192m). Battery 35-36 °C. Logcat of the boot in
    `out/logs/f41-ota-043-20261224/`.
  - Live checks: Dalvik 0.75/512k/8m, the two lmkd props, Gboard the default keyboard, Sogou and MiType gone, the security
    keyboard kept. Baidu and iFlytek were still installed from `/data/app/BaiduIME` and `/data/app/iFlytekIME` (copies of
    the old `product/data-app`): the new `hyos_ime_cleanup` script of `port/product/Gboard`, run as shell over adb,
    removed both (the service itself waits for the next image).
  - `debug.stagefright.ccodec` stays 1 here: the f41 LineageOS vendor has only OMX (`IOmx/default`) and the software
    Codec2 store, so the exynos990 Codec2 module does not apply.
  - The f41 manifest's changelog is the S20+ one (passed with `--changelog`): an f41 changelog is needed before
    publishing. Open from 22/12: the SBL still counts a reboot by the boot timer or init as confirmed.
- 24/12/2026 — **Recovery ZIP 0.4.3** (owner's request): `./build.sh f41 package --format zip` from the 0.4.3 images
  (no rebuild; 12 min): `HyOS990_f41_20261224.zip`, 4,135,547,026 bytes, SHA-256 `d3df0fd0…6407ada`,
  `hyos_build_info.txt` version 0.4.3, timestamp 1798111978 (the build installed here by OTA), ShitBootloader menu in its
  boot.img, assert on `F415F`. Copied to the owner's public Drive folder with the S20+ ZIP (copy hash checked). Not
  installed from the recovery (the phone runs the same images by OTA); the last recovery ZIP install on this phone was
  20/12. `HyOS990_kernel_f41_20261224.zip` was rewritten under the same name (same kernel, same size).
- 26/12/2026 — **Where the RAM stays** (owner: the Dalvik fix went well, but the system still seems to hold RAM). 0.4.3,
  2 days 7 h up, read-only except a SystemUI and launcher restart. Data in the session scratchpad (`f41mem/`).
  - 3.49 GB, 788 MB available, 10 cached app processes only (max_cached 16): the cache is not what holds the RAM.
  - Kernel ~780 MB: slab 445 MB (**298 MB unreclaimable**), page tables 91 MB, kernel stacks 67 MB (4,198 threads),
    vmalloc 76 MB, zram 224 MB for 1.15 GB swapped. No `/proc/slabinfo` (no SLUB_DEBUG), so the unreclaimable slab cannot
    be split by cache on this kernel.
  - PinnerService locks 185 MB (`Mlocked` 189 MB): `framework.jar` 49 MB, `services.jar` 38 MB and its odex 79 MB, boot
    image and core jars; quota 10 % of RAM.
  - Fixed processes: system_server 370 MB (Java 81 MB), SurfaceFlinger 242 MB (graphics 178 MB; 36 buffers, 117 MB, 11 of
    them full screen), SystemUI 266 MB, launcher 189 MB (graphics 89 MB), Gboard 136 MB.
  - Xiaomi services held at foreground/visible/perceptible priority (never killed by lmkd), about 450 MB:
    mi_connect_service and :idm (FGS, 56 MB), milink crossdevice and audio (34 MB), analytics (19 MB, bound by the top
    app), metoknlp (21 MB), powerinsight (22 MB, persistent), personalassistant (57 MB) and quicksearchbox (64 MB) bound by
    the launcher, market (44 MB), xmsf x3 (82 MB).
  - Restart test (SystemUI killed, launcher force-stopped, 2 min): available 811 -> 965 MB. SystemUI came back at about the
    same size (276 MB; native heap 60 -> 33 MB, Java 54 -> 42 MB, AppContexts 65 -> 53); the launcher 189 -> 97 MB, nearly
    all graphics (89 -> 22 MB, likely recents snapshots). Some growth over days, no large leak: the RAM is held by the fixed
    base.
  - Options (none applied): remove the Xiaomi services with no use here (owner's choice), trim PinnerService to the odex and
    boot image (~87 MB back), a kernel with `/proc/slabinfo` to find the 298 MB of unreclaimable slab.
- 26/12/2026 — **Xiaomi services out, PinnerService trimmed, location to Google, slabinfo kernel** (owner: remove all
  seven services, prepare the PinnerService change and the kernel).
  - Live: mi_connect_service, Milink, analytics, PowerInsight, App Vault and the Xiaomi search disabled as root
    (`pm disable-user` from the shell is refused by HyperOS for system packages): no crash, launcher and SystemUI up,
    available memory +130 MB at once. metoknlp cannot be disabled (HyperOS turns it back on at boot) and was the
    network, fused and geocoder provider: removed for user 0 with the CN config, all three became null (a fabricated
    overlay with the overlay flags did not reach system_server, which takes the zygote-preloaded static overlays).
  - `platforms/exynos9611/port/product/No Xiaomi background services` and its system_ext part (remove.txt, plus
    `hyos_xiaomi_cleanup`, once per device, for the Xiaomi store copies in /data/app: the store had updated the search).
  - `platforms/exynos9611/port/product/Pinner and location providers` (RRO `HyosExynos9611Overlay`, priority 998):
    `config_defaultPinnerServiceFiles` = core-oj, core-libart, surfaceflinger and the odrefresh services odex/vdex (no
    framework.jar and services.jar dex; no prebuilt services odex exists in /system/framework/oat); the network, fused,
    geocoder and geofence overlay flags on (the CN framework fixed metoknlp, and geofence on the MediaTek
    `com.mediatek.location.lppe.main` of the mist donor).
  - Tested before any image: the RRO built with apktool and signed (release platform key), bind-mounted over a copy
    of /product/overlay in init's namespace, framework restarted twice: **pinned 184.7 -> 93.7 MB** (`Mlocked` 189 ->
    98 MB); network and fused on Google Play services even with metoknlp present (version 2 against 1), and with metoknlp
    removed for user 0 the system stayed bound to Google's network, fused and geocode services. metoknlp was given back
    to user 0 afterwards, so a reboot (which drops the bind mount) leaves location working until the new image;
    `/data/local/tmp/hyos_ovl` (copy of /product/overlay, 86 MB) can go once the image has the overlay.
  - Kernel patch `0043` (series `patches/kernel/lineage-universal9611`): `CONFIG_SLUB_DEBUG=y` for /proc/slabinfo, debug
    checks off (`CONFIG_SLUB_DEBUG_ON` not set, no `slub_debug=`). Built on Actions (`kernel-9611.yml`); not flashed.
- 26/12/2026 — **Delay when leaving heavy apps (TikTok) for the launcher** (owner: better in parts, but going home
  from heavy apps takes long).
  - The launcher (com.miui.home 8.01.03, Xiaomi store update in /data/app) is never killed while TikTok runs and gets
    no trim (`trimMemoryLevel=0`, memory level normal), but it is pushed to zram: 66-96 MB of swap after long use, and
    the first return then took 735 ms to its first frame with 14.5 MB swapped in (warm returns 180-230 ms). zram
    writeback (Xiaomi extm, `CONFIG_ZRAM_LRU_WRITEBACK`) is minor: ~20 MB on the backing device, 58 MB read in 2 days.
    kswapd ran at ~48 % CPU (71 min of CPU in 2.3 days) and TikTok kept ~26 % CPU and 663 MB in the background.
  - The HyperOS 4 launcher is a Flutter app on `/system_ext/lib64/libhyper_os_flutter.so`, drawn by Impeller on Vulkan
    (Mali-G72). `debug.flutter.renderer=impelleropengl` (string read from the engine code) forces Impeller OpenGL ES:
    same return time (183-200 ms against 174-226 ms) and twice the graphics memory (134 MB against 63 MB): left at
    the default.
  - Perfetto traces of the return (am start HOME after TikTok; trace_processor v60 in out/tools/testes/perfetto):
    ~390 ms from the intent to the launcher's first frame: TikTok pause ~110 ms, launcher relayoutWindow 128 ms (82 ms
    waiting for the WindowManager lock), finishDrawing waiting 170-217 ms for the same lock. The lock holder was the
    surface placement of the closing transition, whose `createSnapshot` (the recents screenshot of TikTok, captured
    on the GPU under the lock, a new 1080x2340 RGBA buffer each time) took 26-189 ms (three runs: 189, 26, 26 ms).
    Task-list polling queued on the same lock during the switch: com.xiaomi.xmsf getTasks 7-8 times in 6 s,
    SystemUI getRootTaskInfoOnDisplay/getFocusedRootTaskInfo (up to ~200 ms waiting), the launcher getTasks,
    securitycenter getAllRootTaskInfosOnDisplay.
  - **Incident (my test): the M21s fell into recovery.** A test overlay with `config_highResTaskSnapshotScale` 0.5 and
    `config_use16BitTaskSnapshotPixelFormat` true was bind-mounted and the framework restarted: WindowManagerService
    throws when the high-res scale is not greater than `config_lowResTaskSnapshotScale` (0.5 here; message "High-res
    scale must be greater than low-res scale" in services.jar), WindowManagerServiceImpl.init then hit a null WMS,
    system_server crash-looped, and init aborted ("critical process 'zygote' exited 4 times in 10 minutes",
    InitFatalReboot), which our kernel sends to recovery. Rebooted from OrangeFox to the system (the bind mount does not
    survive a reboot): slot `_b` (misc 9f), boot timer confirmed, SBL boot_failures 0, location back on metoknlp, the
    six disabled packages still disabled. Lesson: a system_server crash loop reaches init's fatal limit in ~20 s, so
    check framework value constraints before a live overlay test.
  - Open: half-size 16-bit task snapshots with a valid pair (for example high 0.6, low 0.3) to shorten the snapshot
    capture under the WindowManager lock; not retested.
- 26/12/2026 — **Base rework: MediaTek donor survey** (owner: rework the M21s starting from the base, test a MediaTek
  donor to see how free of Qualcomm it gets; list every model that is not MIUI Lite). Read-only research, data in
  `out/analysis/base-mtk/` (catalog `latest.tsv`, dump props, package heads).
  - 90 devices have HyperOS 4 (Android 17) in the MIUI Updates Tracker catalog. SoC from the public dumps
    (dumps.tadiphone.dev, vendor `ro.vendor.mediatek.*` / `ro.soc.manufacturer` / platform) or, without a dump, from
    the start of the ROM package (Fastboot tgz entry names such as `download_agent`, `preloader_*`, `*_Android_scatter`;
    the payload manifest of the Recovery zip, long partition names only): 30 MediaTek, 47 Qualcomm, 4 XRING, 2 Unisoc.
  - Lite from the dump's `product/etc/build.prop` (older HyperOS builds; recheck in the chosen OS4 ROM): mist
    (Qualcomm, current donor) and leedsa (Redmi 17, MT6768) and steppe (Qualcomm) carry `ro.config.low_ram.threshold_gb=99`
    `version=2`; beryl and charoite carry the middle tier `ro.config.low_ram.middle.threshold_gb=99`; corot, dali,
    degas, duchamp, emerald, goya, klimt, obsidian, rodin, rothko and turner carry no Lite property. 16 MediaTek devices
    have no public dump (Lite not verified): canberra, chagall, dash, dew, klee, koto, lapis, malachite, prague, spinel,
    taiko, tanzanite, tornado, warhol, yili, zadar.
- 27/12/2026 — **Base rework: rodin CN as the donor** (owner: go with rodin if it has a HyperOS 4 package; CN only).
  Not built or tested on the phone yet.
  - Donor: `platforms/exynos9611/hyperos-rodin.conf` (rodin, CNXM, Recovery, OS4.0.5.0.XOJCNXM, 8.0 GB, the newest
    CN HyperOS 4; the Fastboot one is OS4.0.4.0), selected by `HYPEROS_CONFIG` in platform.conf; the mist config is
    kept as `hyperos-mist.conf` (switching back: HYPEROS_CONFIG and `DONOR_ODM_SKU=p19cn`). Downloaded and extracted
    locally (`out/extract/hyperos/rodin/OS4.0.5.0.XOJCNXM`).
  - rodin OS4.0.5.0 CN: no `ro.config.low_ram.*` anywhere (not Lite); computility V2 2/2/2 (MID, same as our
    `HyperOS visual level`); `device_features/rodin.xml`; ODM identity China in the main ODM build.prop (SKU files
    `rodin_${ro.boot.ptcountrycode}_build.prop` only for id/in/ru/tr/tw), so `DONOR_ODM_SKU` is commented out.
    Image sizes: product 5.19 GB, system_ext 1.03, system 0.96, odm 0.89, mi_ext 0.13 (8.2 GB without vendor); the
    removal lists take ~2.7 GB of files out (~2.2 GB of image), about 6.0 GB plus the LineageOS vendor: it fits the
    enlarged super (11.04 GiB) but not the factory one (6.37 GiB) without trimming the 1.2 GB MediaTek ODM.
  - Telephony: the rodin system is MediaTek-flavoured: `MtkTeleService`/`MtkTelephonyProvider`/`MtkMmsService`
    (no AOSP TeleService) and the mediatek-* telephony/IMS jars in the boot classpath, with
    `ro.vendor.mtk_telephony_add_on_policy=0` in system/build.prop (the MediaTek telephony add-on on). On the Samsung
    RIL the first thing to try is the add-on off (1). Not tested.
  - Modules: `MIUI Lite 1` and `Separate control center` are `REQUIRES=DONOR=mist`; `Device features` picks the
    donor's only device_features file and `features-<donor>.txt` (`features-mist.txt` = the former list,
    `features-rodin.txt` new: fpsList [60], no smart fps, 6000 mAh, no NFC/IR/Hall/heart rate/LED/LHDC/AON); tested
    on rodin.xml, reapplication identical. `Panel calibration`: `set_dimen` writes a dimension in every values*
    folder that has it or adds it (rodin keeps the status bar paddings in values-port and has no corner mask
    heights), and the corner masks go to drawable-nodpi when the donor overlay has none; ran on the rodin overlays
    (4 APKs). Removal lists: rodin names (`MIpay`, `AiasstVision`, `MiLinkOS4Cn`) and MediaTek-only apps
    (`MiGameService_GameAI_MTK`, `MiraVision`, `EngineerMode`, `VoiceUnlock`); the MediaTek telephony apps stay.
    The first-stage init patch covers the rodin init (root AGENTS).
  - Next: an Actions build of f41 with rodin, then the boot test (owner's OK to flash); the owner is restoring the
    factory partition table, which shrinks super to 6.37 GiB (device.conf to update from lpdump).
- 27/12/2026 — **Factory partition table restored by the owner** (for the storage). Read in OrangeFox: super 6,539,968,512
  bytes (the LineageOS/OrangeFox BoardConfig says 6,836,715,520), userdata 56.1 GB; boot, recovery, dtbo, vbmeta,
  cache 200 MB, prism 500 MB and metadata as usual. The old metadata (mist install) still sits in super with extents
  past its end: that install is gone (its sizes: product 4.91 GB, system 1.02, system_ext 0.86, mi_ext 0.11, LineageOS
  vendor 0.19, odm 0.5 MB; ~7.1 GB, mist would not fit either). `device.conf`: SUPER_SIZE 6539968512, group 6535774208.
  - The f41 ODM comes from LineageOS (`odm=lineage` in scripts/port.conf), not the 1.2 GB MediaTek ODM of rodin. Estimate
    with our lz4hc,9 EROFS after the removals: product ~3.0-3.2 GB, system ~1.0, system_ext ~1.0, mi_ext 0.12, vendor and
    odm ~0.19: ~5.5 GB of 6.54.
  - Telephony read from the code: MtkTeleService always injects MtkTelephonyComponentFactory (res/xml/telephony_injection:
    GsmCdmaPhone, ServiceStateTracker, call tracker, SMS... from /system_ext/framework/mediatek-telephony-common.jar);
    telephony-common (14 classes) and mediatek-telephony-common switch on `"0".equals(ro.vendor.mtk_telephony_add_on_policy)`
    (default "0"), e.g. RadioConfig loading MtkRadioConfig. New module `platforms/exynos9611/port/system/MediaTek telephony
    add-on off` (REQUIRES=DONOR=rodin) sets 1. `port/system/TeleService on the Samsung RIL` (Qualcomm eSIM hook in the AOSP
    TeleService) is now REQUIRES=DONOR=nezha|mist: rodin has no AOSP TeleService and the M21s has no eSIM.
- 27/12/2026 — **First f41 build with rodin**: Actions run 52039534812 downloaded and extracted rodin (2 + 4.5 min) and
  stopped in patches (fstab.mt6899 not looked up). Fixed with three more rodin cases found by reading the modules
  that use the donor (split MediaTek build.prop, Qualcomm servicetracker); details in the root AGENTS. A local port
  run (base, patches, apps; tools reinstalled with `./build.sh f41 deps`) passed: 65 modules, 12 apps. Raw sizes
  before EROFS: product 4.21 GB, system_ext 1.53, system 1.40, vendor 0.31, mi_ext 0.13, odm 1 MB (7.58 GB; super
  6.54 GB): the fit depends on the lz4hc compression, checked next with a local images stage.
  - Local images stage (lz4hc,9, the Actions compression): product 3.07 GB, system 0.95, system_ext 0.91, vendor 0.17,
    mi_ext 0.13, system_dlkm 8.6 MB, odm 0.4 MB: 5.25 GB in all, 1.29 GB free in the 6.54 GB group (one slot: the
    other one is a virtual A/B snapshot on data).
- 27/12/2026 — **Camera plan with the rodin donor (owner's request to record it)**. With rodin as the donor the
  camera app (product), the MIVI framework and the camera libraries come from the same ROM (on the S20+ the system is
  nezha and the camera rodin); 242 of the 244 files of `blobs/rodin` (OS4.0.4.0) equal the f41 donor's (OS4.0.5.0).
  Three problems remain, none solved by the donor:
  - **Space**: f41 ships the LineageOS ODM, not rodin's (1.2 GB: `odm/lib64` 714 MB, `odm/etc/camera` 264 MB), and
    the images leave 1.29 GB free in super. The ArcSoft libraries alone are 481 MB; the RAW ones (`hdr_raw` 75 MB,
    `raw_sr` 74, `turbo_fusion_raw_super_night` 50, `portrait_hdr_raw` 80: ~280 MB) need a RAW → YUV step and the most
    memory: left out on f41. The YUV-only set (beauty, ultra wide undistort, deblur, filter, watermark) should be about
    150-200 MB; the MediaTek APU models never go in (no APU).
  - **Adapter**: `libmicamera_adapter` is written over the Exynos 990 Samsung HAL3; f41 has the LineageOS 9611 vendor
    HAL (other sensors, ids, formats). Plan: move what differs per device (camera ids and Xiaomi roles, formats, sizes,
    session keys) into `hyos_micam.conf`, so one adapter serves the 990 and the 9611. To check first: what the f41 HAL
    exposes (RAW or not, output sizes, reprocessing), and whether the 9611 scaler and JPEG blocks take the S20+ MSCL and
    SMFC clients (otherwise the CPU paths).
  - **RAM and GPU**: 4 GB and a Mali-G72. A 4 GB profile: the app's own per-device feature switches turn off the modes
    f41 cannot run (so they are not offered), fewer frames in the multi-frame modes, plugins loaded only by the mode that
    uses them. OpenCL kernels build at run time, so "tuned for the G77" should mean speed, not refusal: each plugin is
    measured on the phone; what runs badly stays out or falls back to the CPU.
  - Order: (1) the shared adapter, with preview, photo and video through MIVI on f41 (the S20+ milestone of 06/12);
    (2) the YUV post-processing, one plugin at a time, measuring memory on the phone; (3) the RAW plugins only once the
    S20+ Raw2Yuv is in the photo path (shared work). First the rodin build has to boot on f41.
  - Same day, the owner chose our own plugins over the ArcSoft and MediaTek ones (root AGENTS,
    docs/micam-adapter.md "Own plugins in place of the hardware-bound ones"): on f41 they take the place of the YUV
    ArcSoft set above, in a fraction of its size; the order above stays (shared adapter first).
- 27/12/2026 — **Next after the rodin boot: RAM on 4 GB** (owner). Measure the system first, then tune. Xiaomi kernel
  features of the Exynos 990 series that the f41 series (4.14) lacks: Millet, the frozen framework Greeze uses to
  freeze background apps (990 patch 0013, modules `Millet on Exynos`), `hyperos_perf` (0012, 0014, 0027; vendor
  `HyperOS performance HAL`), the `xr_fbt` thread QoS (0033), LZ4 for zram (0030; check the f41 algorithm) and the
  vmstat name (0032), plus `vendor/Memory reclaim for zram`. f41 has `hypsys_netlink` (0002) and `thermal_message`
  (0003). Candidates in this order: Millet, zram LZ4, then `hyperos_perf` adapted to the 9611.
- 27/12/2026 — **Millet ported to the f41 kernel** (owner: "fique à vontade"): patch `0044` and the two shared Millet
  modules (root AGENTS, `docs/millet-exynos.md`). Not in the first rodin build (run 52047949788, started before), which
  then gives the RAM baseline without Millet; the next build carries it. To check on the phone: `cat
  /proc/millet/millet_stat`, `logcat -s GreezeManager millet`, `dumpsys greezer`, frozen apps in
  `/sys/fs/cgroup/apps/uid_*/cgroup.freeze`, and that a push or a binder call thaws them.
- 27/12/2026 — **First complete f41 build with rodin** (Actions run 52054652403, commit ea154d4, Millet kernel `0044`
  included): recovery ZIP `HyOS990_f41_20261227.zip` (4,283,799,830 bytes, SHA-256 d193c627…), full OTA
  `HyOS990_f41_0.4.4_ota.zip` (4,015,322,978 bytes); hashes checked after the download, ZIP copied to the owner's Drive
  folder. Not installed yet: needs Format Data in OrangeFox (new base, factory partition table) and the owner's OK.
- 27/12/2026 — **rodin installed and refused by the CPU: no MediaTek donor can run on the M21s.** Install in OrangeFox:
  Format Data; the first push to /sdcard panicked the recovery (OOM: after Format Data /data/media does not exist and
  /sdcard is a ramdisk folder, so the 4.28 GB went to RAM; push to /data instead); the ZIP then stopped in
  update_dynamic_partitions because super still held the LP metadata of the old table (11,854,151,680 bytes): a fresh
  header from lpmake (6,539,968,512 bytes, 3 slots, virtual_ab, group_basic_a/_b; old 1 MiB kept in
  out/analysis/f41-super-header/) was written and the install passed. Boot: twice the ShitBootloader started
  /init.android and it died at once with SIGILL ("trap before init(1) group exit, exit_code:4", "Attempted to kill
  init"), then the SBL bootloop prompt sent it to recovery (logs in out/logs/f41-rodin-boot-20261227/). Cause: the
  rodin system is built for Cortex-A55 (ARMv8.2): its first-stage init has 584 ARMv8.1+ instructions (LSE ldaddal,
  casal, swp; ARMv8.3 ldapr), /system/bin/init 457, libc++ 8. The Exynos 9611 (Cortex-A73/A53) is ARMv8.0. The
  Xiaomi Qualcomm "missi" system (mist) ran, so it is built for plain ARMv8.0; the MediaTek system is not. The M21s
  needs a Qualcomm donor; the S20+ (ARMv8.2) is not affected. The phone is in OrangeFox with the rodin install.
- 27/12/2026 — **ISA check of the MediaTek donors** (owner: stay on MediaTek with a SoC of the same instructions). The
  system /bin/init of each public dump (dumps.tadiphone.dev, cgit `plain/system/system/bin/init`; binaries in
  out/analysis/base-mtk/isa/) disassembled for ARMv8.1+ instructions (LSE cas*/ldadd*/swp*/ld{clr,set,eor}*, RCpc
  ldapr*, dot product): Qualcomm mist 4 and nezha 14, each in two functions and no ldapr (the runtime-dispatched
  atomics), so they run on ARMv8.0; MediaTek beryl, charoite, corot, dali, duchamp, goya, klimt, rothko, turner 161-169
  and degas, emerald, obsidian 118 (older Android 14 dumps), rodin 163 (dump) and 584 in the OS4 first-stage init,
  with tens of ldapr: built inline for ARMv8.2. leedsa (MT6768, Lite, EEA/Global) has no system binary in its dump; 16
  MediaTek devices have no dump. No CN, non-Lite MediaTek donor runs on the Exynos 9611.
- 27/12/2026 (night) — **New donor amethyst: the M21s boots HyperOS 4 again** (owner: option C, another Qualcomm CN
  donor that is not Lite; then build locally until it boots, flash freely). Payload manifests read by HTTP range
  (scratch Perl reader of the Recovery zip's payload.bin): every Qualcomm CN candidate has the same system 0.98 GB and
  system_ext 0.82 GB and a 4.81-4.96 GB product, so none is lighter than mist; the dumps show the Lite tiers: spring,
  kunzite and iolite carry ro.config.low_ram.middle.threshold_gb=99, mist the full Lite 2, amethyst and flourite none.
  amethyst (Redmi Note 14 Pro+ China, Snapdragon 7s Gen 3, OS4.0.1.0.XOPCNXM Recovery) was chosen: not Lite, smallest
  payload; its system and first-stage init have only the runtime-dispatched LSE helpers (ldrb of the LSE flag, cbz to
  the LL/SC path) and no ldapr; its first-stage init is byte for byte the mist one (e9cf9a7e…).
  - Module side: `hyperos-amethyst.conf` (and `hyperos-spring.conf`, kept as the middle-tier alternative);
    `features-amethyst.txt` (60 Hz only, 6000 mAh, no NFC/IR/back IR/Hall/heart rate/LED/AON/dual GNSS/LHDC offload, no
    XiaoAi, AOD modes); TeleService on the Samsung RIL and No Qualcomm servicetracker accept amethyst and spring; the
    ODM identity is already the China one (Redmi Note 14 Pro+, 24115RA8EC): no DONOR_ODM_SKU. The MIUI Lite modules stay
    mist only. Local port: 68 modules, 14 apps; images 4.6 GB in the 6.54 GB group (product 2.6, system 0.92, system_ext
    0.76, vendor 0.17, mi_ext 0.11).
  - Two builder bugs found on the way (root AGENTS): the mi_product check of `scripts/hyperos_ramdisk.sh` (8 bytes in a
    row since the rodin change; the movk is 16 bytes after the mov in the mist/amethyst init) and the image identity of
    `scripts/images.sh` (no donor: the first amethyst install booted with the rodin vendor and odm images, model
    24129RT7CC "REDMI Turbo 4").
  - Device (local kernel with Millet, local ZIP 4,030,162,710 bytes, SHA-256 daadc536…; Format Data, ZIP pushed to /data,
    OrangeFox install): boot completed at ~270 s on both installs; model 24115RA8EC / Redmi Note 14 Pro+; SELinux
    enforcing; 1080x2340 at 60 Hz; Wi-Fi on; no crash in the crash buffer; **GreezeManager "Receive millet loop once, gz
    begin to work"**: the 4.14 Millet works. 1915 AVC denials on the first boot (missing service lookups, vendor props),
    for a later sweep. SIM absent on the test unit (to check with a SIM).
  - First memory reading (8 min after the second boot, setup wizard, apps still being optimized, load 17): MemAvailable
    1.40 GB of 3.49 GB; slab 368 MB (SUnreclaim 244), KernelStack 42 MB (2652 threads, 4198 on mist 0.4.3), PageTables
    77 MB; zram 77 MB for 254 MB swapped; system_server 523 MB RSS, SystemUI 343 MB. Not comparable with the mist reading
    of 2 days of use; the real comparison (Millet on, then persist.sys.powmillet.enable=false) after the owner's setup.
    No root yet: Format Data removed ksud (KernelSU manager to reinstall). ZIP on the owner's Drive folder replaces the
    rodin one of the same name. Next: Actions build of this state (owner: back to Actions once it boots), SELinux sweep,
    SIM test, the 4 GB tuning.
  - Actions build of the amethyst state (run 52077966124, commit b8c789c): success in 48 min (build 17 min, full OTA
    16 min); artifact not downloaded (the local build of the same sources is the one installed).
- 27/12/2026 — **amethyst: no card backgrounds in the control center and the notification shade** (owner's report with
  screenshots: the background blur works, the cards and tiles draw nothing). Live, as root (KernelSU Manager v3.4.0
  33294 reinstalled, shell allowed; zram already uses lz4; millet_stat shows the SIG and BINDER messages):
  - the background is the SurfaceFlinger capture blur (SF-MICapture, radius 75) and works; the cards use view-level
    blur: MiuiSystemUI MaterialStyleRepositoryImpl reads Settings.Secure material_style (1 Bionics, 0 Classic, unset the
    default); the default logs "setMiViewMaterialType fail, not support bionic material" and "MiBackgroundStyle ... fail
    to apply material : Disabled";
  - persist.sys.bionic_material_supported and persist.sys.advanced_visual_release are set by no file of the ROM (only
    the Xiaomi libsurfaceflinger and librust_maml_sdk name them); with them true/3 and material_style 0 (Classic) or 1
    (Bionics, isBionicsEnabled=true, glass radius 110) the cards still draw nothing. SurfaceFlinger does create the
    passBlur surfaces (passBlur-<pid> for SystemUI, wallpaper and launcher pass blur shaders; the launcher gets
    on_pass_blur_texture_available_callback). Same open item as with mist on 20/12 (cards opaque there: the Lite SystemUI
    had a solid fallback; this one draws none). Test values reverted. hwui runs Skia OpenGL on the Mali-G72.
  - Next: compare with the S20+ (nezha) control center, then follow the view-level blur from hwui to the passBlur
    buffer of SystemUI.
  - Same day, owner's hint: HyperOS "Texturas avançadas" (Advanced textures, Settings.Secure background_blur_enable) is
    what switches the cards to the view-level blur. With it off the control center shows the regular translucent cards
    (Wi-Fi, data, media, brightness/volume sliders, Smart Hub, round tiles) over the blurred background (screenshot on
    the M21s). `HyperOS visual level` set its default on (persist.sys.background_blur_status_default=true); now false, the
    switch stays in Settings. The view-level card blur itself stays an open item.
- 27/12/2026 — **Status bar at the donor height** (owner's report): the amethyst DevicesAndroidOverlay declares
  status_bar_height_default/portrait (130 px) and rounded_corner_radius* in values/ and values-anydpi/, and
  values-anydpi wins; `Panel calibration` only edited values/. It now writes them with set_dimen (every values* folder
  that has them). Checked on the phone with a KernelSU bind mount of the rebuilt overlay (hyos_statusbar_test, to delete
  once an image carries it): android:dimen/status_bar_height_portrait 31.0dip, rounded_corner_radius 40.0dip. The
  paddings, cut_out_center_y and rounded_corner_content_padding (values-port, values-anydpi) were already right.
- 27/12/2026 — **Milink and Xiaomi interconnectivity kept** (owner: needed for interconnectivity and screen casting):
  app/mi_connect_service, app/MiLinkOS4CnLiteV2 and app/MiLinkOS4Cn out of `No Xiaomi background services`, and their
  packages out of hyos_xiaomi_cleanup. Back in the local port (product/app/MiLinkOS4Cn, mi_connect_service).
- 27/12/2026 — **HyperOS island out of proportion** (owner): the phone values of MIUISystemUIPlugin (island_height and
  small_island_width 34 dp, 93 px at 440 dpi) made the island taller than the 31 dp (85 px) status bar. New module
  `devices/f41/port/product/HyperOS island` (HyosIslandOverlay, from the S20+ `Samsung dynamic island`): the Xiaomi
  tablet "_pad" set, island_height 28 dp (77 px from the 8 px top margin: ends at the bottom of the status bar, covers
  the 83 px waterdrop), small_island_width 46 dp (126 px, over the ~120 px round part of the drop), and the 28x28
  charger_glow_icon. Tested without an image: the overlay alone (apktool + scripts/sign_apk.sh sign) in a KernelSU test
  module that binds a copy of /product/overlay with the extra APK (`/data/adb/modules/hyos_overlay_test`, delete once
  an image carries it); owner: height good now.
- 27/12/2026 — Local build (patches apps images package, 423a5f6 state) installed over the system without Format Data:
  boot in 73 s, com.milink.service and com.xiaomi.mi_connect_service back, advanced textures off by default
  (persist.sys.background_blur_status_default=false), status bar 31 dp.
- 27/12/2026 — Owner: Xiaomi Smart Hub and screen casting work with Milink and the interconnectivity service back.
- 27/12/2026 — The view-level card blur of advanced textures is dropped for the M21s (owner: no hardware for it).
- 27/12/2026 — **SELinux sweep, amethyst** (6 min after boot, 205 distinct denials; data in the scratch notes): the
  only one with a real cost is the HyperOS framework looking up the Qualcomm/Xiaomi perf HALs (IPerf perf2 and HIDL,
  IUniperf: about 2,500 lookups in 6 minutes from system_server, system_app, apps and vendor.perfservice, each a binder
  call). `vendor/HyperOS performance HAL` (the S20+ IPerf/IUniperf HAL) moved to port/ for both platforms; on the 9611
  it answers without the hyperos_perf driver (hints not applied until the driver is ported). The rest is harmless:
  lookups of the touchfeature, micharge, displayfeature and otgswitch HALs (~40 each), property sets of Qualcomm wifi
  and aptX keys, and reads of unset Qualcomm/Xiaomi display, audio and wifi keys (of the 24 most read, only
  ro.vendor.touchfeature.type=183 from the amethyst ODM is set, for a touch HAL the M21s does not have).
- 27/12/2026 — **Xiaomi account login closed the account app** (owner). The login page is a WebView, and the WebView
  failed in every app since that boot: "ResourcesManager: Skip appending shared library asset paths for the Resources
  as its assets are not up to date", then "RuntimeException: Package not found: com.google.android.webview"
  (WebViewDelegate.getPackageId). Trigger: the overlay test module `hyos_overlay_test`, which bound a copy of
  /product/overlay over the mi_ext overlayfs mount. Disabled (`disable` file; delete it once an image carries the
  island), rebooted: the WebView loads and the owner logged in. The island is back to the donor size until the image.
  Side finding, not the cause: the idmap of MiuiFrameworkResOverlay (target com.miui.rom) is rewritten after every
  framework start ("bad fulfilled policies: idmap version 0x00000009, file system version 0x00000019"): zygote creates
  it without the signature policy because `Panel calibration` re-signs that overlay with our key (config_backlightBit;
  amethyst declares 14 bits) while com.miui.rom keeps the Xiaomi certificate, and system_server grants it. Harmless
  with the module off; left as is.
- 27/12/2026 — After the login the account app closed once more building its service cards: FindDeviceStatusManager
  cannot bind the Find Device service (`MIUIFindDeviceCN` is in the shared debloat). Owner: leave it.
- 27/12/2026 — **aptX** (owner asked): the HyperOS Bluetooth stack (com.android.bt APEX, MiuiBluetooth) has the AOSP
  aptX and aptX HD software encoders. aptX is on (codec priority 4001 in dumpsys). aptX HD and LDAC are -1 at run time:
  A2dpCodecConfig.assignCodecConfigPriorities only takes their priorities (5001/6001 in Bluetooth.apk) when
  Vendor.isSplitA2DPSourceAPTXHD/LDAC (Qualcomm split A2DP) is true. aptX HD could be turned on with a smali change in
  the APEX (the builder already rebuilds it); LDAC has no encoder in libbluetooth_jni.so. Owner: yes for aptX HD.
  Tested live (bind mount of the patched Bluetooth.apk in the zygote namespace, com.android.bluetooth restarted):
  aptX HD 5001, kept by the native codec init. In `system/Bluetooth APEX patches` for the next image.
- 27/12/2026 — **Remaining SELinux sweep items** (owner: remove the unsupported HAL lookups, check the Wi-Fi/aptX keys
  and the rest, port the perf HAL for a real test): hyperos_perf kernel driver (`0045`); the Xiaomi charge (battery
  protection on batt_full_capacity), touch (sec_cmd) and display (mDNIe) HALs now built for the 9611 too; the rest
  labeled by `platforms/exynos9611/port/vendor/HyperOS lookups without a vendor side`. The vendor_init denials come
  from build.prop files: vendor_dlkm's ro.product.vendor_dlkm.cert/marketname (the donor identity, 24115RA8EC /
  Redmi Note 14 Pro+) and the vendor's ro.apk_verity.mode and fs_mgr.overlayfs.prefer_cache_backing_storage; none is
  applied; the vendor_dlkm identity is to be cleaned. Device test pending (local build).
- 27/12/2026 — **Local build with the perf driver, the Xiaomi HALs and aptX HD installed** (OrangeFox, over the
  system, no Format Data; `hyos_overlay_test` deleted, the island now comes from the image): boot in 87 s, enforcing.
  /dev/hyperos_perf (hyos_perf_device) receives the hints; a 2 s launch hint written by hand raised the A53 from 1053
  to 1742 MHz, the A73 from 936 to 2080 MHz and the MIF from 845 to 1794 MHz, set the 683 MHz GPU floor and the global
  boost, and everything fell back when it ended. IPerf, IUniperf, ITouchFeature, IMiCharge and IDisplayFeature are
  registered by their hyos_* domains. Bluetooth runs from the rebuilt APEX with aptX HD 5001 (the patched APK passed
  the PackageManager scan). The GPU minimum of 949 MHz seen in /sys/kernel/gpu/gpu_min_clock is the LineageOS power
  HAL's EXPENSIVE_RENDERING request (powerhint.json), active while a blur screen (lock screen, notification shade) is
  shown and dropped otherwise (5 requests, 8.4 s in 4 minutes): left as is.
- 27/12/2026 — Denials after that boot (3.8 min): no IPerf/IUniperf/touch/charge/display lookups and no find denial
  for the absent HALs. The property reads were still ~2 a second: the apps and SurfaceFlinger read ~300 Xiaomi
  vendor properties (ro.vendor.mi_sf.*, ro.vendor.display.*, ro.vendor.audio.*...), not only the 70 of the first
  6 minutes, and some have values from the amethyst odm build.prop (ro.vendor.touchfeature.type=183,
  ro.vendor.fps.switch.default=true...; an earlier "unset" reading came from the shell user, which cannot read them
  either). No vendor or odm program reads any of them. The per-name list was dropped for read grants:
  `HyperOS SELinux access on Exynos 9611` gives appdomain, SurfaceFlinger, audioserver and bootanim vendor_default_prop,
  and its resolver accepts the unversioned types of the HyperOS system_ext policy (vendor_frc_prop,
  vendor_turbosched_prop, vendor_wfd_sys_debug_prop), whose grants had been skipped since 20/12.
- 27/12/2026 — **Face unlock survey** (owner): everything the hardware side needs is on the phone (SEC_FR TA 2.1.1.3
  from F415FXXS2CVK1, secure camera memory, TEEGRIS, `CONFIG_SECURE_CAMERA_USE`, `hal_face_default`, the secure front
  camera `internal/4` of the LineageOS Samsung AIDL provider). Missing: the F415F face HAL files (Samsung server:
  F415FXXS3CXD1 INS / F415FUBS3CWK2 ZTO), the session key and protected buffer patches in a rebuilt 9611 camera
  provider (camera 4 has empty android.request.availableSessionKeys, like the S20+), the services.jar face fixes
  (today only in the Exynos 990 SehLights module), the face sensor entry and the stock face policy.
  `docs/face-unlock.md`, "M21s survey".
- 27/12/2026 — Read grants installed (local build of aa9861f, over the system): boot in 81 s; at 3.7 min, 137 denied
  property reads (505 before), the rest Samsung names (ro.csc.*, persist.sys.omc_etcpath, mdc.*) read by vendor
  services and two Xiaomi ones read by native processes; no HAL lookup denial; aptX HD 5001 and the five HyOS990
  HALs registered. The remaining AVCs are mostly SecurityCenter/PowerKeeper reading /proc of other processes and the
  early-boot linkerconfig/aconfigd reads. Same state sent to GitHub Actions (run 52126372270).
- 27/12/2026 — **Face unlock built for the M21s** (owner: build the four pieces): `devices/f41/port/vendor/Samsung face
  unlock`, `port/system/Samsung face unlock in the framework` (moved out of the S20+ SehLights module),
  `scripts/camera_provider_build.sh` (`modules/exynos9611/camera_provider`) and `FACE_UNLOCK=samsung` with the face sensor
  in `Panel calibration`. The rebuilt camera provider ran on the phone from a bind mount: same 5 HAL devices, camera 4
  with the Samsung session keys. Enrollment and unlock need an image (`docs/face-unlock.md`, "M21s implementation").
- 27/12/2026 — **Xiaomi Share does not find the M21s over Bluetooth; it works on the same Wi-Fi** (owner report: the
  S20+ did not list the M21s). The Xiaomi connection service (`mi_connect_service`, Lyra, 6.0.456 here) only enables its
  BLE medium when the phone supports LE extended advertising: `DiscoveryPowerPolicy`/`AdvertisingPowerPolicy` log
  `not allow, medium_type=2, support=0` because `AdvertisingPlatformBle`/`DiscoveryPlatformBle::GetAbilityState` need
  the BleGovernor flag that `DoInit` fills from `isLeExtendedAdvertisingSupported()` (read from the live process: 0).
  The M21s Bluetooth controller (Samsung; LE features 0x080041ff, no LE Extended Advertising, one advertising set)
  cannot send or receive extended advertising, and the S20+ Lyra advertises only with it (`isLegacy = false`, up to
  1024 bytes). With the two checks patched in the process memory (`tbz` at 0x57ba68 and 0x5a0680 of
  `libmicontinuity.so`) the M21s advertised the 24-byte legacy packet (FCC0 service data) and the S20+ received it, but
  without the extended part that carries the service data it did not list the device, and the M21s never received
  the S20+. Not put in the build. Over Wi-Fi Lyra uses mDNS (`_lyra-mdns._udp`): on the owner's router the M21s
  (2.4 GHz) and the S20+ (5 GHz, same SSID) cannot reach each other (ping and ARP fail both ways, the PC reaches both),
  so neither heard the other. With the S20+ on the M21s hotspot, Lyra found it through mDNS and connected, and the
  owner sent a file from the S20+ to the M21s. Xiaomi Share on the M21s needs both phones on the same network; a
  Bluetooth-only path is not possible with this controller. Lyra verbose logs: Settings.System
  `com.xiaomi.continuity.log` = `verbose` (removed after the test on both phones).
- 27/12/2026 — Face unlock image installed (local build of 2edf431, OrangeFox, over the system): boot in about 2
  minutes, enforcing. `vendor.face_hal` runs as `hal_face_default` and registers `IBiometricsFace@1.0` and
  `ISehBiometricsFace@2.0`; the feature `android.hardware.biometrics.face` is declared and BiometricService lists
  sensor 1 with modality 8 (FaceProvider/defaultHIDL, no HAL deaths); the rebuilt camera provider gives the apps 4
  cameras and keeps the secure camera 4 internal; no new SELinux denials. Enrollment and unlock: owner test pending.
- 27/12/2026 — **Face unlock works on the M21s** (owner test). The first enrollment showed the success screen but
  stored nothing: HyperOS Settings takes any enrollment progress as the end and cancels, and the Samsung HAL reports
  the remaining percentage several times. `HyosSehFace` (`port/system/Samsung face unlock in the framework`) now passes
  on only the final result; with that `services.jar` bound live, the owner enrolled a face and unlocked with it
  (`dumpsys face`: count 1, accept 1). Not in an image yet (the bind mount is gone after a reboot).
- 27/12/2026 — **HyOS990 AIDL face HAL on the M21s** (owner: our own driver instead of the Samsung HIDL service and
  the `services.jar` changes). `FACE_UNLOCK=hyos`: `vendor/Samsung face unlock` builds and installs
  `android.hardware.biometrics.face-service.hyos` (`scripts/face_hal_build.sh`, `modules/exynos990/face/hal`) over the
  F415F `libFaceService.so`; the Samsung service, its hwservice contexts, the face sensor entry of `Panel calibration`
  and the framework module are not installed. Image of `8685784` (OrangeFox): boot in about 2 minutes, enforcing, the
  HAL registers `IFace/default`, BiometricService lists sensor 1 (FaceProvider/default, AIDL). At the first boot the
  framework removed the face enrolled through the HIDL service (the AIDL list is a separate file); the owner enrolled
  again and unlocked from the lock screen (3 accepted). The enrollment preview showed upright and mirrored but froze
  after the first frame: `dequeueBuffer` failed with `EPERM` because the HAL could not use the release fences of
  SurfaceFlinger and the composer; with `fd use` of both allowed live, the preview ran and the enrollment ended (owner
  test), and both rules are in the module's `apply.sh` (not in an image yet). The engine's per-frame hints and what
  HyperOS shows for them are in `docs/face-hal.md` ("M21s test").
- 27/12/2026 — **Face enrollment hints and ring for HyperOS** (owner reports: "couldn't see your face clearly" while
  the face was clearly in the preview; the ring filled only at the end). The face positions the Samsung engine reports
  already match HyperOS Settings (position test: left 1009 "move to the right", right 1011, down 1013 "lower your phone
  a bit"). The HAL now drops INSUFFICIENT while authenticating (the engine's per-frame "no match"), turns vendor 1015
  into TOO_DARK, passes INSUFFICIENT while enrolling only after 2 s without progress (the engine sends it in runs of
  7–10 frames just before it takes a sample), and sends Xiaomi code 19 as ring steps (first result, then each quarter
  of the progress). Tested with the HAL bound over the installed one: unlock without the phrase, the ring fills during
  the enrollment, the phrase gone from the enrollment (owner tests). Not in an image yet.
- 27/12/2026 — **Face HAL validated in an image** (Actions run 52181058331, commit `71d655a`, package
  `HyOS990_f41_20261227.zip` SHA-256 `8c6fbc26…`, OrangeFox, over the system; also in the Drive folder): boot in about
  1.5 minutes, enforcing, both fence rules in the vendor policy, the HAL with the ring steps and hint filter running
  without any bind mount, the stored face kept. Owner test: unlock, then delete and enroll again with a moving preview,
  the ring filling during the enrollment and no "couldn't see your face clearly". New denials, harmless: the HyperOS
  libraries in the HAL process `getattr` the `/mi_ext/product/etc/cust_features` files, Settings reads the HAL's
  process files.
- 27/12/2026 — **OrangeFox Odin package for the M21s** (owner: for the alpha post): `OrangeFox_f41_recovery.tar`
  (SHA-256 `dd9120d8…`), laid out as the S20+ one: `recovery.img` (OrangeFox_f41 run 51040321553 of 22/12,
  `e097e97b…`), `vbmeta.img` (the one the HyOS990 package flashes, `287c5553…`: unsigned, flags 1; this bootloader
  refuses flags 3, see `scripts/patch_vbmeta.sh`) and `cache.img`, sparse: ext4 of 51200 blocks (the 200 MiB
  `cache`; `mke2fs -t ext4 -b 4096 -L cache -O ^metadata_csum,^64bit,^orphan_file,^metadata_csum_seed,uninit_bg -m 0`,
  then `debugfs -w`: `/recovery` 1000:2001 0770 with `command` 0:0 0644 = `--data_resizing` / `--delete_apn_changes`,
  the bytes of the S20+ package; `img2simg`), packed with `tar --format=ustar --owner=0 --group=0`. Owner test: Odin
  on Windows, AP slot, Auto Reboot: the phone booted straight into OrangeFox. In the Drive folder with
  `OrangeFox_f41_recovery.img`, both in its SHA256SUMS. Heimdall 2.1.0 in WSL (the phone attached with usbipd-win)
  detected the phone in Download mode but failed to download the PIT ("Failed to receive PIT file size") and then the
  handshake (-7) until the phone was restarted; nothing was written. The /cache contents before the test are in
  `C:\Users\Ats0c\HyOS990\backups\m21s-cache-20261227\` (Odin replaced the partition).
- 28/12/2026 — After the S20+ test of the face HAL, the `FACE_UNLOCK=samsung` branch of `product/Panel calibration`
  (face sensor entry `1:8:255`) and `port/system/Samsung face unlock in the framework` were deleted (root
  `AGENTS.md`). This device was already on `FACE_UNLOCK=hyos`, so its images do not change.
- 29/12/2026 — The "ignore accidental touch on the edges" option shown on the M21s comes from bit 0x4 of the
  donor ODM `ro.vendor.touchfeature.type` (amethyst 183, rodin 247); the M21s device tree sets no
  `sec,grip_concept` (sec_ts default 1), so `set_grip_data` is refused and the option did nothing.
  `devices/f41/port/odm/No edge touch suppression` clears that bit (others kept). Not built.
- 30/12/2026 — `vendor/Samsung face unlock` props: five `log.tag.sec_fr_*=W` (the Samsung engine logs every frame at
  INFO; the F415F libraries carry the same tags), tested on the S20+ only (`docs/field-check-20261230.md`). The new
  base module `system/Secure element background start` changes nothing here unless the vendor declares an OMAPI
  feature. Not built.
- 31/12/2026 — `vendor/Samsung face unlock` props: `log.tag.FaceServiceCallback=W` (libFaceService's per-frame line,
  same library tag on the F415F); base `vendor/HyperOS performance HAL` hides cameraserver's libgui lookup of
  `vendor.perfservice` (`dontaudit`, policy checked with `secilc` for this port too). Kernel patch `0036` is only in
  the Exynos 990 series; the 9611 kernel (`drivers/misc/tzdev/tz_iwlog.c`) is not changed. Not built or tested here.
- 31/12/2026 — Base `product/AOSP network validation` applies here too (the amethyst overlay has the same China URLs);
  base `product/Debloat` now removes `app/MITSMClient`, which the platform module already removed, so that module
  warns. Not built or tested here.
- 01/01/2027 — **Game FPS drops: whole-screen GPU composition from the Android "boosted" color mode** (owner: Clash
  Royale drops as if performance fell; One UI holds 60). Phone on 0.4.4. Per-sample logger (session scratchpad
  `gamesample2.sh`, `gpusample.sh`: game layer frames from `dumpsys SurfaceFlinger --latency`, clocks, temperatures,
  cooling states, EMS global boost, the three busiest game threads with their CPU, `/sys/kernel/gpu/gpu_busy`):
  - match 1: 40.7 FPS on average, 34% of the samples locked at 30 (the game falls back to 30 after missed
    frames), `Mainloop` always on the big cores at ~28% of one core, GPU 88% busy at 60 FPS, mostly at 949 MHz;
  - match 2 with `/sys/kernel/ems/global_boost` 1: 40.3 FPS, the same (the CPU is not the limit);
  - cause: `persist.sys.sf.color_saturation` 1.1, written by AOSP DisplayTransformManager for
    `display_color_mode` 1 (COLOR_MODE_BOOSTED). The Exynos 9611 HWC cannot apply that matrix
    (`colorTransformHint: 1`, DPP unsupported), so SurfaceFlinger composes every layer on the GPU, the
    full-screen game layer and the HyperOS game dock included (`Comp Type CLIENT`, `usesClientComposition=true`);
  - match 3 after `service call SurfaceFlinger 1022 f 1.0` (live, not kept): both layers DEVICE, 56.5 FPS on
    average, 0% at 30, 79% of the samples at 57 FPS or more, with the phone hotter (big cluster 79 °C, cooling
    state 3-4).
  Then `settings put system display_color_mode 0` (owner's request to find the cause; kept across reboots):
  color mode 0, the service writes saturation 1.0, identity matrix, no client composition. HyperOS color schemes
  go through the DisplayFeature HAL, not this Android mode. Not in the port yet; the S20+ still to check (its
  vendor build.prop sets 1.0, but the service rewrites the persist property from `display_color_mode`).
- 01/01/2027 — Base `product/No boosted color mode` tested here (owner's approval, one reboot): `display_color_mode`
  set back to 1 (saturation 1.1, matrix, GPU composition reproduced), KernelSU test module
  `hyos990_colormodes_test` adding the RRO to a tmpfs copy of `/product/overlay`. After the reboot: overlay enabled,
  saved mode 1 but resolved mode 0, saturation 1.0, identity matrix, every layer `DEVICE` outside the lock screen
  (its blur is GPU composed). The test module is marked for removal and `display_color_mode` is 0 again (kept).
- 01/01/2027 — **Device features review (owner), second pass.** The first pass only looked at the keys picked by
  hand; the owner found the wireless charging option still there, so the whole list was mapped: every key of
  `amethyst.xml` (comments stripped, 133 booleans on) searched in the dex of the 575 APKs/JARs of the port
  (`out/analysis/devfeatures-full/map.txt`, 75 readers). Changes in `Device features/features-amethyst.txt`:
  `support_display_expert_mode` (expert screen sends HAL mode 26, ignored), `support_displayfeature_gamemode` and
  `support_videobox_display_effect` (their ScreenEffect modes are ignored by the HAL), `support_a2dp_latency` (aptX
  Adaptive only) off; `support_touchfeature_gamemode` off (no `fix_active_mode` in the touch cmd_list);
  `cpu_max_freq` 230 (About phone showed "Octa-core Max 2,5GHz"; `/proc/cpumaxfreq` does not exist here, so
  Settings uses the key). Live check: the XML bound over `/product` is only read when zygote preloads
  `miui.util.FeatureParser`, so a bind needs a zygote restart (`setprop ctl.restart zygote`); after it About phone
  shows 2,3 GHz and the color screen lost the advanced/gamut entries. Left as they are, with the reason: `xo_therm`
  9 points to a missing zone (the PowerKeeper XO check stays off; another zone would bring thresholds made for a
  Qualcomm sensor), the SAR values and `display_width` are amethyst's, the camera keys wait for the camera.
  Still visible and doing nothing: "Temperatura de cor" (HAL mode 23, the picked color as ARGB), the Game Turbo
  Wi-Fi latency (MiuiWifiService sends `SET_LATENCY_LEVEL` through the Qualcomm supplicant extension, refused:
  `Failed to excute cmd : GET_LATENCY_LEVEL`), VoIP/stereo/24-bit recording untested (`r_submix` present, the
  recorder has `CAPTURE_VOICE_COMMUNICATION_OUTPUT`; the input profile is 16-bit only). FM radio (S610 tuner,
  `/dev/radio0`) dropped by the owner.
- 01/01/2027 — **IMiCharge: no wireless charging here, and the battery protection limit now reaches the driver.**
  The HAL answered `isWirelessChargingSupported` 1 on every device, so the battery page showed "Opções de
  carregamento" with "Carregamento sem fios reverso". Wireless is now opt-in (`--wireless` from
  `WIRELESS_CHARGING=yes`, S20+ only). `batt_full_capacity` is `root:root 0664` here and the HAL runs as system:
  every protection write failed with EACCES since 27/12 (SELinux allowed it); the module's init file chowns it on
  boot. Tested live (tmpfs bind, service restart, old binary compared the same way): the entry is gone with the new
  HAL; after a live chown SecurityCenter wrote `batt_full_capacity <- 100`. Smart charging was selected and set back
  to "Carregar totalmente". `docs/micharge-aidl.md`. Not built.
- 01/01/2027 — **Color temperature works in every scheme.** "Temperatura de cor" did nothing: the DisplayFeature HAL ignored
  mode 23 (the picked color as ARGB, or 1/2/3 from the preset buttons). The HAL now turns it into `whiteRGB` offsets;
  bound live (tmpfs), it worked in Vivid only: the 9611 mDNIe driver dropped `whiteRGB` outside AUTO (the log showed
  `whiteRGB_store: -17, -12, 0` in NATURAL with no change). Kernel patch `0046` applies the offsets on the white of
  DYNAMIC, STANDARD and NATURAL. Kernel built locally (`scripts/exynos9611_kernel.sh build f41`, Image `327e8258…`, log
  `out/logs/local-f41/kernel-0046.log`); boot rebuilt from the installed one with only the kernel changed
  (`boot_0046.img` `7714836a…`; backup `out/backup/f41-kernel-20270101/boot_before.img` `fa76c816…`), written with
  `dd` and read back equal; boot completed in about 90 s, `update_color_position: 5` at init. The owner saw the
  temperature work in Saturated and Original PRO. The ShitBootloader menu mode has no kernel test (its `test_boot.img`
  and `kernel_trial` belong to the loader mode of the S20+), so the boot was written directly.
- 01/01/2027 — **Game Turbo Wi-Fi low latency works** (base module `system_ext/Game Turbo Wi-Fi low latency`, jar bound
  live). The Game Turbo only asks for it with competition mode and its Wi-Fi option on (Chinese-only UI here): both were
  set through SecurityCenter's own preference provider (`content call --uri content://com.miui.securitycenter.remoteprovider
  --method callPreference --arg SET --extra type:i:1 --extra key:s:pref_gamebooster_competition[_wifi] --extra
  value:b:true`). A Clash Royale match: level 4 at game start ("Android Wi-Fi low latency mode forced on"), level 1 at
  exit ("released"); WifiLockManager mode 4 with power save off in between, 0 after. Competition mode also sends touch
  modes 2/4/5/7 to the touch feature HAL, which only stores them.
- 01/01/2027 — **Sunlight mode turns on the mDNIe outdoor table** (base module `system_ext/Sunlight mode outdoor
  contrast` and DisplayFeature HAL mode 8, both bound live). `service call displayfeature 1 i32 8 i32 1 i32 0 null`
  wrote `lux` 40000 (`lux_store: 40000`, `lux` 1, the ea8076 `LOCAL_CE`); the first try failed because `lux` is
  `root:root` here (live chown, then the module's init file). The module was built on the phone's own
  `miui-services.jar` (`03f8946e…`, with the servicetracker edit): `out/port/f41-lineage` holds an unmodified jar
  (`f1f38161…`, apps stage pending there). Direct sun test pending (it was night); the light sensor reads about 600 lux
  under a flashlight, the controller needs 12000.
- 01/01/2027 — Outdoor table shown to the owner: no visible difference (table on, then five 3 s off/on cycles over a
  dark photo; `lux` 0/1 and `LOCAL_CE` confirmed each switch). `LOCAL_CE` only changes the local contrast block of the
  ea8076 tables. Left off (`lux` 0). The module stays (owner) for an S20+ test.
