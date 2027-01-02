# HyOS990 — builder

Stage-based builder of a HyperOS port for the Galaxy S20+ 5G SM-G986B. `build.sh`, at the root,
is the entry point and runs the stages one at a time. The stages live in `scripts/`:
dependencies, download, extraction, kernel, port assembly/adaptation, module builds, images
and packaging. How the port works on the device is still being validated.

**Installing on a phone:** see [docs/install.md](docs/install.md) (tester guide: bootloader unlock,
OrangeFox, installation, updates, bug reports and the way back to the Samsung firmware).

**Beta status:** [docs/beta-status.md](docs/beta-status.md) (what works and what does not). Changes per
version: [docs/changelog.md](docs/changelog.md). Bug reports:
[Issues](https://github.com/At30c/HyOS990/issues).

**29/11/2026: the Samsung firmware was removed from the build.** The only vendor base is the
LineageOS 24.0 y2s vendor, with the LineageOS kernel; the Samsung downloads/extraction, the
ExtremeKRNL and CIP kernels, the Samsung-only modules and their scripts and tests were deleted
(fixed Samsung inputs: `configs/avb/`, `configs/samsung-stock/`). Sections below that describe
those components (Samsung audio, lights, OpenMAX, SELinux compatibility, ueventd, multimedia,
performance boost, encryption off, ExtremeKRNL patches) are kept as history.

## Guidelines and history

Read [AGENTS.md](AGENTS.md) for the project rules, history, current state and next steps.
[CLAUDE.md](CLAUDE.md) holds the entry instructions and a summary for Claude.
[docs/beta-readiness.md](docs/beta-readiness.md) is the checklist for opening a public beta
(private release keys, authenticated ADB, kernel source, scope, install guide, first real OTA).
[docs/kernel-requirements-android17.md](docs/kernel-requirements-android17.md) collects the
Android 17 kernel requirements surveyed for the S20+.
[docs/hals-hyperos17.md](docs/hals-hyperos17.md) checks the S20+ vendor HALs and HIDL support
in HyperOS 17.
[modules/exynos990/](modules/exynos990/README.md) holds the source of the Exynos 990 AIDL
graphics chain, integrated into the build by `scripts/graphics_build.sh` and by the
`vendor/AIDL graphics` module; details in [docs/aidl-graphics.md](docs/aidl-graphics.md).
[docs/mihwcextension-passblur.md](docs/mihwcextension-passblur.md) records the investigation of
PassBlur's `IMiHwcExtension/default` dependency and the mapping of the Xiaomi calls to the
Exynos Composer.
[docs/kernel-samsung-source.md](docs/kernel-samsung-source.md) describes the official kernel
source and the unified S20+ 5G and LTE tree.
[docs/kernel-xiaomi-hyperos.md](docs/kernel-xiaomi-hyperos.md) lists the Xiaomi kernel
interfaces HyperOS uses.
[docs/kernel-backports.md](docs/kernel-backports.md) describes the kernel backports for
Android 17 (patches in `patches/kernel/hyos990/`).
[docs/ims-esim.md](docs/ims-esim.md) studies IMS and eSIM (Xiaomi × Samsung) and has the
integration plan.

## Windows (WSL2)

Since 06/12/2026 the builder is developed on Windows, inside WSL2 Ubuntu (not native Windows).
Clone into the WSL filesystem (never `/mnt/c`) and run `bash scripts/wsl_check.sh`. Under WSL,
`build.sh` runs it first and refuses WSL1, a repository or `out/` on a Windows drive, and CRLF
checkouts. The release keys and the base of the next incremental OTA must be copied from the old
machine. The phone reaches WSL through usbipd-win (adb and Heimdall). Setup, data to carry over
and USB in [docs/windows-wsl2.md](docs/windows-wsl2.md).

The work stays on the ext4 `out/`; finished files also go to a Windows folder (`%USERPROFILE%\HyOS990`,
`HYOS_WINDOWS_DIR`): `package.sh` and `ota_payload.sh` copy their ZIPs there, and
`bash scripts/actions_artifact.sh [RUN_ID]` downloads an Actions build artifact into it (section 6 of the
guide).

```bash
bash scripts/wsl_image.sh    # out/wsl/<version>/: HyOS990-<version>.wsl and HyOS990-WSL-Setup.exe
```

`HyOS990-WSL-Setup.exe`, run on Windows, imports our WSL distribution: Ubuntu 26.04.1 with the
`hyos` user, no password and passwordless sudo. It then opens a window running `hyos990-setup`,
which installs the packages, clones the repository, runs `./build.sh deps` and opens VS Code.

## macOS (not tested)

The builder does not run natively on macOS: it needs GNU/Linux tools, Linux x86_64 binaries (NDK,
Android Clang, build-tools) and Linux file system tools. The builds already run on GitHub Actions,
which a Mac can start with `gh`; for local work, a Linux VM or container would run the builder
unchanged (on Apple Silicon the x86_64-only tools need Rosetta for Linux or arm64 replacements). adb,
fastboot and Heimdall run natively. Details in [docs/macos.md](docs/macos.md).

## Output directory `out/`

The installation images include HyperOS `system_dlkm` (ext4) and `vendor_dlkm` (EROFS). The
port removes `flatten` and `lib` from `system_dlkm` and only `lib` from `vendor_dlkm`. The
packager uses the image manifest to include both partitions both in `super.img` and in the
recovery ZIP.

Each builder run saves a log in `out/logs/build/`; kernel calls also save stdout and stderr in
`out/logs/kernel/`. There are per-script logs, including failures and dry runs. The main path is
shown in the terminal. Dependencies are checked before the build and the result is reused while
the SHA-256 of `scripts/dependencies.sh` does not change. A manual check with
`bash scripts/dependencies.sh check` ignores that cache. The output of the module scripts
(`apply.sh`, `compile.sh`) goes only to the logs, `out/port/<device>-lineage/state/mod/<id>/apply.log`
or `compile.log` and the build log; the terminal shows one line per module, and a failed module
shows the end of its log. Details in [execution, logs and resuming](docs/execution-logs.md).

### AIDL graphics chain

The modules also reconcile the needed HyperOS vendor contexts with the Samsung ones: a full
audit of the allows of the common domains, properties, services and device labels. Tools in the
`selinux` group of the catalog. See [docs/selinux-hyperos.md](docs/selinux-hyperos.md) for the
selections and limits.

```bash
bash scripts/graphics_build.sh y2slte --install
```

Builds the AIDL V2 allocator, the Stable-C mapper and the AIDL V5 Composer for ARM64 and
integrates them into the port through the patches stage. Accepts y2s, --jobs, --output and
--port-dir; --stage install reuses the publication. Objects/results go to out/graphics/<target>
and logs to out/logs/graphics_build. The enabled module builds automatically when the result is
missing or its inputs change. It keeps the camera HIDL allocator and disables the HIDL
Composer. Dependencies in the graphics group of the catalog; no Python or sudo in the build. See
[docs/aidl-graphics.md](docs/aidl-graphics.md) for checks and limits.

### Wi-Fi Display source (Miracast)

```bash
bash scripts/wfd_build.sh y2slte
```

Builds the HyOS990 Wi-Fi Display session service (`modules/exynos990/wfd`, the
`vendor.qti.hardware.wifidisplaysession_aidl` service HyperOS's wfdservice64 needs for "Cast") and
the `wfd` audio HAL module with the NDK of the audio group, against the port, into
out/wfd/<target>/current. Accepts --jobs, --output and --port-dir. The `vendor/Wi-Fi Display source`
module builds and installs it; `system_ext/Wi-Fi Display seccomp` completes wfdservice64's seccomp
policy. Test properties: `persist.vendor.hyos.wfd.bitrate` (bit/s, default 12000000),
`persist.vendor.hyos.wfd.max_fps` (30 or 60) and `persist.vendor.hyos.wfd.high_profile` (0/1). See
[docs/wifi-display.md](docs/wifi-display.md).

### LineageOS lights HAL

```bash
bash scripts/lights_build.sh y2slte
```

Builds the LineageOS 24.0 Samsung lights HAL (`hardware/samsung` `aidl/light`, AIDL V2) from
pinned sources with the NDK of the audio group, against the port's VNDK v30, into
out/lights/<target>/current (logs in out/logs/lights_build). Accepts y2s, --jobs, --output and
--port-dir. The lights part of the `vendor/LineageOS` module builds it when needed, installs it and disables
the Samsung light service; the SehLights bridge falls back to the AOSP `ILights` call. Tools in
the `lights` group of the catalog. See [docs/lights-lineage.md](docs/lights-lineage.md).

### HIDL gatekeeper for the OrangeFox recovery

```bash
bash scripts/gatekeeper_build.sh   # out/gatekeeper/bin/hw/android.hardware.gatekeeper@1.0-service.teegris
```

TWRP/OrangeFox 12.1 only talks to the HIDL gatekeeper, while the LineageOS vendor ships the AIDL
one. This builds a HIDL 1.0 service (`modules/exynos990/gatekeeper_hidl`) over the unchanged
LineageOS TEEGRIS backend, from pinned LineageOS/AOSP sources, with the audio group's NDK and
hidl-gen (`bash scripts/audio_build.sh y2s --stage host` first). The OrangeFox_y2s project imports
it with `scripts/import_tee.sh`; with it the recovery opens the PIN-protected CE storage.

### Virtual A/B

```bash
bash scripts/bootctl_build.sh y2slte
```

Builds the AOSP default boot control HAL (AIDL `android.hardware.boot` V1) from pinned sources
into out/bootctl/<target>/current. The `bootctl/` part of `vendor/LineageOS` installs it; the
`vendor/Virtual A-B` module marks the logical
fstab entries `slotselect` (without AVB flags) and copies the A/B props of the HyperOS vendor. When the port
fstab has `slotselect`, `package` requires a kernel with ExtremeKRNL patch `0017`, adds `hyos.ab=1`
to the boot command line (the kernel then picks the slot from misc), writes the super partitions
as `<name>_a` and makes the recovery ZIP reset the slot to `_a`. The boot ramdisk then takes the HyperOS
first-stage init and snapuserd (from `init_boot.img` of the downloaded HyperOS package, extracted
once by `scripts/hyperos_ramdisk.sh`), which compressed virtual A/B needs after an update. To go back to the old layout,
disable `vendor/Virtual A-B` and `product/Virtual A-B`. See [docs/virtual-ab.md](docs/virtual-ab.md).

OTA payload for `update_engine` (full update of the dynamic partitions, not tested on the device):

```bash
bash scripts/payload_packer.sh                         # builds the generator into out/tools/ota/
bash scripts/ota_payload.sh y2slte --vendor-base lineage   # out/ota/y2slte-lineage/HyOS990_y2slte_<version>_ota.zip
```

Since 25/12/2026 every build, OTA included, runs on GitHub Actions (`.github/workflows/build.yml`,
[docs/ci.md](docs/ci.md)):

```bash
gh workflow run build.yml --ref bases-0.4.0 -f device=y2slte -f sbl_ref=main -f ota_base=latest
```

The artifact holds the recovery ZIP, the full OTA and the incremental OTA from `ota_base` (`latest`, a
version, or `none`). The incremental base comes from that version's published full OTA:
`bash scripts/ota_base.sh y2slte [--version 0.4.3]` rebuilds it into `out/ota/base/<version>/` (images
checked against the payload hashes), for `ota_payload.sh --base`.

Boot splash for the Samsung bootloader (`up_param` `logo.jpg`, [docs/splash-logo.md](docs/splash-logo.md)): the module
`platforms/exynos990/port/vendor/HyperOS splash logo` builds it with

```bash
bash scripts/up_param_build.sh y2slte   # out/up_param/y2slte/current: vendor/bin/hyos_up_param, vendor/etc/hyos990/splash/logo.jpg
```

and the installers write it: the recovery ZIP during the installation, the A/B OTA postinstall during an update,
and a boot service as the fallback (first original in prism, `up_param_orig.bin`).

The generator is rhythmcache/payload_packer at a pinned commit, with the HyOS990 patches (0001 groups,
VABC and signing; 0002 mixed delta; 0003 postinstall; 0004 shift-aware deltas; 0005 split chunks and
BSDF2 patches) and `Cargo.lock` in
`patches/ota/payload_packer/`. Release images must be built **without `--fast`**: `scripts/images.sh`
records the EROFS compression (`out/images/<device>/compression`), and `ota_payload.sh` refuses `--fast`
(lz4) images (`HYOS_OTA_ALLOW_FAST=1` for tests) and an incremental base with another compression. The payload covers the eight `super` partitions,
compressed virtual A/B (VABC, lz4) by default (`--no-vabc` for legacy, `--method xz|zstd|bz2`), with ZERO
operations for empty blocks. It is signed with `security/aosp_testkey` (`HYOS_OTA_KEY`), whose
certificate `port/system/OTA payload certificate` adds to `otacerts.zip`.
`payload_properties.txt` holds the four `--headers` lines for `update_engine_client`.
A VABC update needs `dm-user` in the kernel (snapuserd mounts the new slot through it); the Galaxy M21s/F41 4.14 kernel has it since
patch `0041` of the 9611 series (21/12/2026). The payload never carries `boot`: on the S20+ its postinstall writes the new slot kernel to prism; the M21s has no kernel
slots, so a new kernel there is flashed separately.
The payload is packed (stored) in an A/B OTA ZIP for the HyperOS Updater; `ota_info.txt` gives its
offset and size (`update_engine_client --payload=file://...zip --offset=N --size=M`), and
`scripts/ota_publish.sh prepare` publishes it with the `payload` entry the Updater needs.
Dependencies: the `ota-payload` group.

### LineageOS OpenMAX and Codec2

```bash
bash scripts/omx_build.sh y2slte
```

Builds the LineageOS 24.0 Exynos OpenMAX libraries (`hardware/samsung_slsi-linaro` `openmax`,
`libstagefrighthw`) for ARM32 into out/omx/<target>/current (logs in out/logs/omx_build). The
module list and flags come from the original `Android.bp` files, evaluated by
`scripts/soong_eval.pl` with `configs/omx/exynos990.conf`; the kernel UAPI headers come from
the port kernel build (or --kernel-headers). Accepts y2s, --jobs, --output and --port-dir. The
omx part of `vendor/LineageOS` replaces the 16 Samsung libraries of the same names and keeps
the Samsung OMX service. As on LineageOS, there is no vendor Codec2: the module's remove.txt
disables the Samsung software Codec2 (APE, QCELP/EVRC, WMA/WMV and Dolby AC-4/E-AC-3 decoders
are lost) and the Google software Codec2 of the swcodec APEX takes over. Tools in the `omx`
group of the catalog. See [docs/omx-codec2-lineage.md](docs/omx-codec2-lineage.md).

### NPU probe (Samsung EDEN runtime)

```bash
bash scripts/npu_probe_build.sh          # out/npu/eden_probe
```

Builds `modules/exynos990/npu/eden_probe.c`, which runs a TFLite model on the Exynos 990 NPU (or
GPU/CPU) through the vendor's EDEN runtime and times it. Run it on the phone with
`modules/exynos990/npu/eden_run.sh`. Tools in the `camera` group of the catalog. See
[docs/npu-eden.md](docs/npu-eden.md).

Open models are turned into INT8 TFLite by a converter that lives outside the builder (the only
place Python is allowed, by the owner's exception of 09/12/2026):

```bash
bash modules/exynos990/npu/convert/setup.sh     # uv + Python env in out/tools/npu-convert (~4 GB)
out/tools/npu-convert/venv/bin/python modules/exynos990/npu/convert/convert.py \
    --onnx MODEL.onnx --out out/npu/converted/MODEL --calib CALIBRATION_IMAGES \
    --mean 0.485 0.456 0.406 --std 0.229 0.224 0.225
```

### MiSound effect (our own equalizer and limiter)

```bash
bash tests/test_misound_effect.sh                   # host test of the effect, then the ARM32/ARM64 builds
bash scripts/misound_test_kit.sh install            # try it on the phone without an image (root, bind mounts)
bash scripts/misound_test_kit.sh status             # mounts, AudioFlinger effects, HyosMiSound log
bash scripts/misound_test_kit.sh remove             # unmount and restart the audio HAL
bash scripts/misound_test_kit.sh presenter-on       # HyperOS Franklin presenter (live prop, soft reboot)
```

`port/vendor/MiSound effect` builds `libmisoundfx_hyos.so`, our implementation of the effect behind the MiSound sound effects
(the app's equalizer, scenarios, speaker effects, virtual surround, hearing test compensation and SoundID, with a pre-gain and a limiter), and points the `misoundfx` entry of `audio_effects.xml` to it. The
kit does the same over a running phone (nothing written to the partitions; a reboot undoes it). See `docs/misound.md`.
### Camera provider for the Samsung face unlock (Exynos 9611)

```bash
bash scripts/camera_provider_build.sh f41 --port-dir out/port/f41-lineage   # out/camera-provider/f41/current
```

Rebuilds the LineageOS Samsung AIDL camera provider of the Exynos 9611 vendor (`android.hardware.camera.provider-service.samsung`)
as one executable with the patches of `modules/exynos9611/camera_provider`: the Samsung session keys in
`android.request.availableSessionKeys` and no CPU usage on the protected buffers of the secure face shot modes. The
board options of the device tree are in `flags-<device>.txt`. Used by `devices/f41/port/vendor/Samsung face unlock`;
same sources, tools (`camera` group) and audio base sources as the secure camera provider of the S20+. See
`docs/face-unlock.md`.

### Exynos adapter for the Xiaomi camera framework (MIVI)

```bash
bash scripts/micam_adapter_build.sh y2slte          # adapter and provider service
bash scripts/micam_test_kit.sh y2slte prepare       # device test kit
bash scripts/micam_test_kit.sh y2slte run           # push, run as root, pull the logs
bash scripts/micam_test_kit.sh y2slte run --cameras 0   # only the main camera
bash scripts/micam_test_kit.sh y2slte run --cameras "3:2"    # also the portrait camera, both sensors
bash scripts/micam_test_kit.sh y2slte run --app        # registered provider; opens the camera app, screenshots
bash scripts/micam_test_kit.sh y2slte run --app --detach --seconds 1800   # runs by itself on the phone
bash scripts/micam_test_kit.sh y2slte collect --stop   # ends a detached run and pulls its logs
```

`micam_adapter_build.sh` builds `libmicamera_adapter.so` and `hyos_micam_service` from
`modules/exynos990/micam_adapter` into out/micam-adapter/<target>/current. It first runs two host
tests: the ABI vtable slots against the rodin listings, and the configuration parser. Then it
builds with the NDK against the port libraries and checks the exports and every imported symbol.

It needs:
- the camera3 and camera metadata headers fetched by `scripts/camera_build.sh`;
- the audio base sources;
- the rodin blobs in out/blobs/rodin (`bash scripts/blobs.sh fetch rodin`, see "Blobs from other
  devices" below; only `libmicamera_aidl_provider.so` and `libcom.xiaomi.metadatautils.so` are
  linked).

It accepts `--jobs`, `--output` and `--port-dir`. The tools are in the `camera` group of the
catalog.

The adapter hands three Samsung camera HAL3 cameras to the framework: wide, front and
ultra-wide. Their Xiaomi roles and tags come from
`modules/exynos990/micam_adapter/hyos_micam.conf`, installed as /vendor/etc/hyos_micam.conf.
It also runs the camera sessions over the Samsung camera3 devices, importing the buffers on the
vendor gralloc1 module. The service loads rodin's libui (`/vendor/lib64/mivi`), whose
GraphicBuffer layout the MIVI core was built with. The build also gives our
`libmialgoengine_custom.so` (the algorithm engine customization library). The HyperOS camera app works through MIVI since 0.2.9 (preview, photos, focus, zoom up to 8x,
video at 30/60 fps; docs/micam-adapter.md, "Device results").

`scripts/micam_stack.sh` assembles the MIVI stack as a vendor/odm tree: our adapter, service and
configuration, the rodin libraries the port lacks (the NEEDED closure, resolved like the vendor
linker), the rodin camera configuration and our `mivivendorstreamconfig*.json` (rodin's, with
only the stream formats the Samsung HAL produces). It also ships the rodin engine plugins that
need only the CPU and the ZSL selectors, and `scripts/micam_graphs.pl` rewrites the engine graphs
to bypass the nodes of the plugins left out (photo graphs keep the software JPEG encoder and read
only source port 0). The port module and the test kit use it. The rear portrait mode also needs the
nezha blobs (`bash scripts/blobs.sh fetch nezha`): nezha's depth and bokeh plugins, our nezha-layout
adapter on /odm/lib64 for their dual calibration, and our portrait photo graph
(docs/micam-portrait.md).

`micam_test_kit.sh prepare` assembles the device test in out/micam-adapter/<target>/test-kit: the
stack plus the session probe (`hyos_micam_probe`). These are Xiaomi binaries, so keep the kit off
any release.

`run` needs ADB and root (KernelSU):
- it overlays the kit on /vendor and /odm in a private mount namespace, so nothing is written
  to the partitions;
- it stops the LineageOS camera provider during the run;
- it runs the session probe on each camera of `--cameras` (default `"0 1 2"`): 60 preview
  frames through our adapter alone, with the last frame saved as I420. `<id>:<physical>` (the
  logical portrait camera, `3:2`) adds a 1920x1080 YUV stream on that physical camera;
- it runs the service without registering it;
- with `--app`, it runs the service registered as the camera provider instead, for the camera app;
- it saves the logs in out/micam-adapter/<target>/test-logs/.

The port module `vendor/Xiaomi MIVI camera` (enabled since 0.2.9, `BLOBS=rodin`) installs the stack
in place of the LineageOS camera provider, with the same service name. See
[docs/micam-adapter.md](docs/micam-adapter.md).

### Blobs from other devices

```bash
bash scripts/blobs.sh list                  # recipes in blobs/ and whether they are fetched
bash scripts/blobs.sh fetch rodin           # GitHub Actions downloads and extracts; only the files come back
bash scripts/blobs.sh fetch rodin --local   # download and extract on this machine instead
```

`blobs/<device>/` holds only a recipe: `device-blob.conf` (device, CN/Global region, HyperOS version,
package URL and MD5, vendor build and timestamp) and `proprietary-files.txt` (the files, with their
SHA-256). `fetch` puts the files in out/blobs/<device>/, checking every hash. By default it runs
`.github/workflows/blobs.yml` through `gh`, so the package is not downloaded on this PC (the recipe
must be pushed first). `--local` downloads it into out/downloads/ and extracts only the needed
partitions, without FUSE. A module declares the recipes it uses with `BLOBS=` in `module.conf`. The
apps stage fetches them before its `compile.sh`. No Xiaomi binary is committed. See
[docs/blobs.md](docs/blobs.md).

### Bluetooth A2DP audio

The LineageOS 24.0 vendor base ships its own Bluetooth audio, so the LineageOS 19.1 A2DP binaries
(and `scripts/bluetooth_sources.sh`, removed on 07/12/2026) are no longer used. See
[docs/bluetooth-a2dp.md](docs/bluetooth-a2dp.md) for the history.

### HIDL 6.0 audio sources

`bash scripts/audio_sources.sh prepare` fetches the selected base of LineageOS/AOSP sources into
`$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0`. `plan` shows the commits and directories;
`check` verifies the existing copy. The catalog's `audio` group gathers the tools and
development libraries:

```bash
bash scripts/dependencies.sh plan audio
bash scripts/audio_sources.sh deps
bash scripts/audio_sources.sh check-build-deps
```

`deps` installs what is needed, prepares the sources and audits the dependencies.
`./build.sh deps` also includes this group. The diagnosis reports what is missing and returns an
error when there are pending items. To build the ARM32 set:

```bash
bash scripts/audio_build.sh y2slte
```

It also accepts `y2s`, `--jobs N`, `--output DIR`, `--port-dir DIR` and
`--stage host|generate|build|all|install`. The default is `all`; the isolated generate/build
stages require the generator already built. Results and logs go to `out/audio/<target>/`, with
`current` pointing to the last finished publication. To build and integrate into the local port,
use `bash scripts/audio_build.sh y2slte --install`. To install only the already built result, use
`bash scripts/audio_build.sh y2slte --stage install`. The audio part of the `vendor/LineageOS` module, enabled
in `patches` for both targets, delegates the install to the same script; it builds when there is
no publication yet. It installs the service, the ARM32 libraries and dependencies, updates
RC/VINTF and registers the existing audio SELinux context. The service is strictly HIDL 6.0,
without Binder NDK. The API 30 inputs use their own pool: VNDK30 first, then the immutable
Samsung extraction and only last the mutable port area. The `DT_NEEDED` closure and the install
refuse `libbinder_ndk.so`; the build also does not link `libmediautils.so`, whose requirement of
`RefBase::incStrongRequireStrong` was incompatible with the VNDK30 `libutils.so`. Patch `0003`
replaces only the diagnostic that called `dumpMemoryAddresses`, and the install removes a
leftover of the library when it still belongs to the module. The exact linking inputs win over
vendor leftovers; an ambiguity by name stops the install. The build, the isolated install and
the full reapplication up to `images` were validated on 17/11/2026 with
`./build.sh y2slte --from base --to images --fast`; 19/19 modules applied and six EROFS images
generated in that revision. The stage ends at the images. It uses Bash, Git, Perl, CMake and
native tools, no Python. State and limits in [docs/audio-lineage.md](docs/audio-lineage.md).

Everything the project downloads, builds or changes goes to `out/`, a separate partition with
room for firmwares and images: the tools in `out/tools/`, the firmwares in `out/downloads/` and,
in the following stages, the extracted, adapted and generated files. Outside `out/` there are
only the scripts, configurations, tests and documentation. `HYOS_OUT_DIR=/path` changes that
root for every script; `HYOS_TOOLS_DIR` and `--output` still override only the tools or the
downloads. `out/` is ignored by Git.

## Stage-based build

`build.sh` runs the stages in the official order, delegating each one to the matching script in
`scripts/`. Without an explicit stage, it runs all of them, in this order:

1. `deps`: installs the missing dependencies (see [Dependencies](#dependencies)); it may ask for
   the sudo password. In a dry run (`--dry-run`), it only shows the plan.
2. `download`: calls `scripts/downloader.sh` for the HyperOS donor (`configs/hyperos.conf`, or the platform's own `HYPEROS_CONFIG`, docs/porting.md). The
   Samsung firmware is no longer downloaded since 29/11/2026.
3. `extract`: calls `scripts/extractor.sh` for HyperOS (package, super and partition contents,
   without root) and `scripts/lineage_vendor.sh` for the pinned LineageOS 24.0 y2s vendor, into
   `out/extract/`.
4. `kernel`: `scripts/lineage_kernel.sh` builds the LineageOS kernel
   (`android_kernel_samsung_universal9830` at the pinned commit) with the `patches/kernel/lineage`
   series, Android Clang/LLVM 14 r450784d, and writes Image, DTB image and DTBO to
   `out/kernel/out-lineage/<device>/`. The same tree is the `lineage` branch of
   `At30c/HyOS990-kernel` (public). The ExtremeKRNL and CIP kernels were removed on 29/11/2026
   (their history stays in AGENTS and `docs/kernel-*.md`).
   `bash scripts/lineage_kernel.sh y2slte --loader` builds the ShitBootloader loader kernel instead
   (`configs/kernel/lineage/loader.config`, no secure world; `out/kernel/out-lineage/y2slte-loader/Image`),
   which only shows the SBL menu and starts the real kernel with kexec. It is not part of the stages.
   Both variants skip the build when nothing changed: `out-lineage/<variant>/inputs.sha256` keeps a key
   of the pinned commit, the series, the defconfig and fragment names, the loader fragment, the DTB/DTBO
   tables, the compiler, the make arguments and the script; with the same key and intact outputs the
   script prints "Kernel unchanged" and exits. A local edit inside the kernel checkout is not part of
   the key: delete that file to force a build.
5. `base`: copies each partition base (`scripts/port.conf`) to the work_dir
   `out/port/<device>-lineage/`; it only copies again the partition whose extraction changed.
   Only the device being built keeps its work_dir: the base stage deletes
   `out/port/<other device>-lineage/` (7 to 14 GB each); images, packages, kernel objects and OTA
   bases stay. The OTA of a device reads its work_dir, so make it before building another device,
   or keep every work_dir with `HYOS_KEEP_PORTS=1`.
6. `patches`: applies the modules from `port/<partition>/<module>/` by priority and
   dependencies; only changed modules (fast SHA-256) are redone.
7. `apps`: runs the `compile.sh` of the changed modules (APK/JAR) and installs the result.
8. `images`: `scripts/images.sh` generates the images in `out/images/<device>/` (an unchanged
   partition reuses the original; a changed one becomes LZ4 EROFS).
   When the port has `platforms/exynos990/port/system/Kernel slots for the ShitBootloader`, `scripts/kernel_slot.sh` runs
   first: it builds the loader kernel, the real kernel boot.img wrapped by the ShitBootloader
   (`HYOS_SBL_DIR`, default `../ShitBootloader`) and the loader boot.img in
   `out/package/<device>/kernel-slot/`, and puts the slot image and the loader in
   `system/etc/hyos990/boot_slot.img` and `loader.img`. The loader kernel build prints only its result line
   (its make output goes to `out/package/<device>/kernel-slot/loader-kernel.log` and the build log;
   a failure shows the end of that log). Since 0.2.5 the system writes that loader to
   `boot` by itself after a confirmed boot (`hyos_rescue.sh loader`, backup and kernel trial; see
   [docs/ota-updater.md](docs/ota-updater.md)), so OTA-updated devices get it too.
   The recovery zip then flashes the loader to `boot` and the slot image to CACHE and prism, and
   `scripts/ota_payload.sh` adds the postinstall that writes the new slot kernel to prism.
   If an update or the loader fails, `bash scripts/rescue_zip.sh <device> --boot BOOT.img --dtbo DTBO.img`
   makes two recovery ZIPs: a plain boot.img with the slots unchanged, and the same plus a return to
   slot `_a`.
   A device with `BOOTLOADER_MENU=yes` (Galaxy M21s/F41) has no loader: `package` puts the ShitBootloader menu
   (same `HYOS_SBL_DIR`) as `/init` of its own boot.img, on the same kernel.
9. `package`: `scripts/package.sh` generates the AP `.tar.md5` (Odin), the recovery zip (AOSP
   updater) and the kernel zip in `out/package/<device>/`.

The default AP now installs through the **already installed TWRP**: it carries a sparse F2FS
`userdata.img` with the ZIP at `/sdcard/HyOS990.zip` and a sparse ext4 `cache.img` with an
OpenRecoveryScript, plus boot/dtbo/vbmeta. After flashing, enter TWRP: it runs **install ZIP →
Format Data → reboot system**. In Odin, disable Auto Reboot to enter recovery manually.
**This flow replaces the device data and formats /data after installing, deleting the ZIP too.**
The builder does not flash and does not write recovery/misc.

```bash
./build.sh y2slte package --format odin
```

`--format all` is the default; `zip` generates only ZIPs. The old AP with the super written
directly stays in `--format odin-direct`. `--userdata-size auto` sizes the temporary image from
the ZIP; it does not need the partition size. It is TWRP's Format Data that must recreate /data
with the real capacity, still not validated on the device. `--userdata-size BYTES` is accepted
too. Install the new tools with `./build.sh deps` before packaging. More details in
[packages](docs/packages.md).

To run only part of it: `./build.sh apps`, `./build.sh --from patches --to apps`, or
`--module "partition/name"` (in patches it forces the module to be redone; in apps it builds only
that one). Stages 4 to 7 are incremental; see [port/README.md](port/README.md) and
`scripts/port.sh plan` for the module order. After finishing any bug fix, use
`./build.sh y2slte --from base --to images --fast`: the routine copies the base again, reapplies
the modules, rebuilds the apps and generates the images, without creating a package, flashing
or rebooting the device.

Signing: every APK and JAR a module adds or changes, in any partition, is aligned and signed with
the project key (APK with v1+v2+v3, JAR with v1) (`security/`, for now the AOSP test key;
another one with `HYOS_SIGN_KEY=<name>`), unless `SIGN=false` in `module.conf`. The
`system/Platform signature` module makes the system accept that key as the platform key for
system apps (base: the UN1CA signature patch). Standalone tools:
`scripts/sign_apk.sh sign|align|verify|check|cert-hex` and `scripts/dex_info.sh FILE` (classes
per dex, including DEX 041). Details in [docs/signing.md](docs/signing.md).

AVB: the images get footers signed with the project AVB key (`security/avb/`, `HYOS_AVB_KEY`).
By default, the package keeps the Samsung vbmeta and changes only the flags byte to `3`, without
re-signing (`scripts/patch_vbmeta.sh`, derived from UN1CA, by Salvo Giangreco,
GPL-3.0-or-later). The image footers are checked one by one (`scripts/avb.sh verify-images`); the
signature of the modified vbmeta is not cryptographically valid. It requires an unlocked
bootloader. `--avb-flags 0` keeps the previous experimental signed mode, without validated
acceptance by the Samsung bootloader. See [package AVB](docs/packages.md). With 10 GB of RAM,
run the `images` and `package` stages outside VS Code or in their own group:
`systemd-run --user --scope -p MemoryHigh=5G -p MemoryMax=7G --same-dir ./build.sh package`.

The version selections are checked before the first stage, so nothing gets installed when the
build would fail anyway for lack of a choice.

```bash
./build.sh --help
./build.sh --list
# Validate and show the commands, without downloading anything:
./build.sh download --dry-run
# Download the HyperOS donor at its latest version:
./build.sh download
# Pin a specific HyperOS version:
./build.sh download --hyperos-version 'OS…'
```

The HyperOS configuration uses `VERSION=latest`, the user's choice: the build downloads the
newest version available. `--hyperos-version` and `--hyperos-latest` override it. If a HyperOS configuration without `VERSION` is
used, the build requires one of these options and stops before any check or download.

Before downloading, the build checks the selection and runs `check-deps` with the configuration, which validates the dependencies and the file contents without network
access. Only then does it start the download. Any failure stops the build with a
nonzero code.

Other options: `--hyperos-config` and `--output DIRECTORY`, passed to the downloader. Resuming, MD5 and progress bars stay with the
downloader; after an interruption, run the same command again. `--dry-run` does the checks but
only shows the download commands.

## Building for a specific device

| Target | Device | Model |
|---|---|---|
| `y2s` | Galaxy S20+ 5G (default) | `SM-G986B` |
| `y2slte` | Galaxy S20+ LTE | `SM-G985F` |
| `f41` | Galaxy M21s / Galaxy F41 (Exynos 9611, in development; boots HyperOS since 20/12/2026) | `SM-F415F` |

The devices are data, not code (01/12/2026): `devices/<device>/device.conf` (model, maintainer, platform,
LineageOS vendor, kernel fragment, DTBO table, optional device kernel patches, partitions (scheme,
A/B, super layout), AVB inputs, panel, fingerprint and hardware keys such as the NFC chip) and
`platforms/<platform>/platform.conf` (kernel source and series, DTB table, vendor fstab), read by `scripts/device.sh`. `./build.sh --list-devices` lists them with their
maintainers and reports a broken `.conf`.
Port modules come in three layers, base (`port/`: HyperOS itself), platform
(`platforms/exynos990/port/`) and device (`devices/y2s/port/`, inherited by y2slte with `INHERITS=`),
applied together by priority; a later layer replaces a module with the same name. A module with
`REQUIRES=<KEY>=<value>` only applies to devices with that hardware. Each device keeps its guide and
record in `devices/<device>/AGENTS.md`; base changes are reserved to the repository owner (requests
through an Issue or a direct message, see `AGENTS.md`). Porting guide, with the preference for LineageOS
kernels and vendors: [docs/porting.md](docs/porting.md).
Recovery and updates: [docs/orangefox.md](docs/orangefox.md) (why our OrangeFox) and
[docs/virtual-ab.md](docs/virtual-ab.md) (why virtual A/B, and what a device needs).

### LineageOS 24.0 vendor base (the only one since 29/11/2026)

The build uses the official LineageOS 24.0 y2s vendor and the LineageOS kernel
(`docs/lineage-base.md`); the Samsung vendor base, the ExtremeKRNL kernel and the Samsung firmware
were removed on 29/11/2026. The kernel tree with the HyOS990 series is also the `lineage` branch
(default branch) of `At30c/HyOS990-kernel`: the LineageOS tree at `97369af7bbd6` as one base
commit, then one commit per patch of `patches/kernel/lineage`. The work_dir is
`out/port/<device>-lineage`, the images `out/images/<device>-lineage`; the `odm` partition is the
LineageOS `vendor/odm` (`scripts/port.conf`). Packages go to `out/package/<device>-lineage`, with
the official LineageOS boot.img as ramdisk base and the LineageOS kernel. A few fixed Samsung
inputs stay in the repository: `configs/avb/` (factory vbmeta, boot/dtbo/odm AVB templates) and
`configs/samsung-stock/` (brightness/panel overlay values, fingerprint feature XML).

```bash
# Extract the HyperOS donor and the pinned LineageOS 24.0 vendor:
./build.sh extract
# LineageOS kernel, then the port up to the recovery ZIP:
./build.sh y2slte kernel
./build.sh y2slte --from base --to package --format zip
```

### ROM identification (`ro.hyos.*`)

HyperOS identifies itself as nezha. The `ro.hyos.*` props tell the actual device and ROM
(modeled on ShitStockMod's `ro.unica.*`):

| Prop | Source | Example |
|---|---|---|
| `ro.hyos.device`, `ro.hyos.model` | init, from `ro.boot.em.model` (`system/ROM identification` module) | `y2slte`, `SM-G985F` |
| `ro.hyos.build_device` | `system/ROM identification` module (build target) | `y2slte` |
| `ro.hyos.version` | `configs/version.conf` (`VERSION`), stamped by the `images` stage | `0.1.0` |
| `ro.hyos.codename` | `configs/version.conf` (`CODENAME`, optional) | — |
| `ro.hyos.timestamp` | stamped by the `images` stage (`scripts/stamp_rom.sh`) | `1795400000` |
| `ro.hyos.ota.manifest` | `configs/version.conf` (`OTA_MANIFEST`, optional; the Updater replaces `{device}` with `ro.hyos.device`) | — |

`ro.hyos.timestamp` is the basis of the OTAs. It only changes when the content of some partition
or the version changes; a build without changes reuses the previous one
(`out/images/<target>/.stamps/rom`). `/system/etc/hyos_build_info.txt` carries the same data for
error reports, and `package.sh` copies that file to the root of the recovery ZIP.

### OTA update (HyperOS Updater)

The `product/ROM updater` module makes HyperOS's "Update system" query the manifest in
`ro.hyos.ota.manifest`, download the recovery ZIP (in parts, through a local proxy) and install
it through TWRP (`openrecoveryscript`); the Xiaomi servers are out of the app's reach. To publish
a version (change `VERSION` first: the Updater confirms success by the version):

```bash
./build.sh y2slte --from base --to package --format zip
scripts/ota_publish.sh prepare --device y2slte --changelog changelog.txt
scripts/ota_publish.sh upload --device y2slte
gh release edit <version> -R OWNER/REPOSITORY --draft=false --latest
```

Manifest format, flow and limits in `docs/ota-updater.md`. Not tested on the device.

With the matching firmwares already extracted, build from the kernel to the packages:

```bash
./build.sh y2s --from kernel
./build.sh y2slte --from kernel
```

The `--device` option is equivalent to the shortcut and applies to every build stage (kernel,
base, patches, apps, images and package):

```bash
./build.sh --device y2s --from kernel
./build.sh --device y2slte --from kernel
# Only the LTE kernel:
./build.sh y2slte kernel
# Only 5G images and packages:
./build.sh y2s --from images
```

Without a selection, the target stays `y2s`. Unknown devices or conflicting selections stop
before any stage. Kernel, port, image and package outputs are kept apart per target inside
`out/`. **Both targets use the same images** (HyperOS donor, LineageOS y2s vendor and odm, the
factory SM-G986B vbmeta of `configs/avb`). The boot uses the official LineageOS boot.img ramdisk and
the LineageOS kernel, the same `Image` for both. Only
the **DTBO** differs.

Since 20/12/2026 **one ROM serves both phones**: `SHARED_DEVICES=y2s` in `devices/y2slte/device.conf`
([docs/porting.md](docs/porting.md), "One ROM for several models"). The ZIPs are named `S20Plus`, carry the two
DTBOs and flash the one of the phone (`ro.bootloader`); other models are refused before any write.

```bash
# The S20+ ROM, LTE and 5G:
./build.sh y2slte
```

`./build.sh y2s` still builds a package for the 5G alone (tests); it is not published.


## Extraction

The `extract` stage calls `scripts/extractor.sh` for HyperOS and `scripts/lineage_vendor.sh` for
the pinned LineageOS 24.0 y2s vendor. The extractor finds the single downloaded HyperOS package in
`out/downloads/` (it requires the downloader's `.json` manifest, proof that the MD5 was checked) and writes to
`out/extract/<source>/<device>/<version>/`:

- Level 1, `package/`: unpacks the HyperOS Fastboot `.tgz`. A Recovery `.zip` (full A/B OTA) has no such step:
  `scripts/payload_extract.pl` reads the partitions straight from its `payload.bin` and checks their SHA-256.
- Level 2, `partitions/`: converts the sparse `super.img` with `simg2img` when needed, splits the
  partitions with `lpunpack` and writes `filesystems.txt` with the name, type (ext4, erofs, empty
  or unknown) and size of each partition.
- Level 3, `fs/<partition>/` and `config/`: mounts each partition read-only through FUSE, without
  root (`fuse2fs` for ext4, `erofsfuse` for EROFS), copies the contents and writes
  `fs_config-<partition>` (real owner, group, mode and capabilities) and
  `file_context-<partition>` (SELinux context), used later for repacking. The build does not use
  sudo outside the `deps` stage (first run), so it can run unattended. `--skip-filesystems` stops
  at level 2. Logic derived from UN1CA's `extract_fw.sh`, by Salvo Giangreco
  (GPL-3.0-or-later), in `scripts/unpack_partitions.sh`.
- Cleanup (after level 3): the package contents (`package/`, zip, tar or tgz data) and the
  partition images are **deleted**. Only `fs/`, `config/` (with `avb/<image>.toml`, the AVB
  metadata of each original image, template for the `images` stage),
  and `partitions/filesystems.txt` remain. The downloaded package in
  `out/downloads/` stays.

```bash
./build.sh extract
./build.sh extract --keep-intermediate
# Straight through the extractor:
scripts/extractor.sh hyperos
scripts/extractor.sh hyperos --input file.tgz --output /other/destination --force
```

Packages with regional codenames (for example `nezha_global`) are accepted and extracted into
`out/extract/hyperos/<regional codename>/<version>/`.

Each step shows a progress bar, even with tools that have no bar of their own (`simg2img`,
`lpunpack`): the script follows the read position of the input file in `/proc/<pid>/fdinfo` or
the size of the generated file. In an interactive terminal, the bar is redrawn with the
percentage, bytes and speed; with the output redirected to a log, a line is written every 10%.
`HYOS_PROGRESS=0` turns the display off.

`userdata.img` is ignored. By default, the intermediates (`.tar.md5`, `.lz4`, `super.img` and the
converted `super`) are deleted after each step, and the package contents and partition images at
the end; `--keep-intermediate` keeps everything. Finished steps are marked in `.stamps/` and
skipped on a new run; an interrupted step is redone from the start. `--force` (or `--reextract`
in the build) deletes the extraction of that version and redoes it. A lock prevents two
simultaneous extractions into the same destination. A finished extraction has an inventory in
`.stamps/extract.files` and a record in `.stamps/extract.done`. With the files present, it is
reused; missing outputs invalidate the record and cause a new extraction of the original
package. Old complete extractions receive the record without being redone. The downloaded
package may be deleted after a complete extraction (to free space): without it, `extract` reuses
the one complete extraction that matches the donor configuration (device, region, version and, for
extractions made since 02/01/2027, the method, recorded in `.stamps/source`); with more than one,
choose with `--version`. `--force` and a missing output still need the package.

## Dependencies

Linux with Bash 4.1+. The dependency list, groups, versions and download addresses are
centralized in `scripts/dependencies.sh`. The downloader loads that file to check the tools it
needs. There is no dependency on Python, pip or venv.

Every tool the project uses is declared in the catalog with its origin, and the `deps` stage of
`build.sh` (or `scripts/dependencies.sh install`) installs what is missing, in this priority:

1. **apt** (with `sudo`, which may ask for your password): system utilities, jq, lz4, simg2img
   (`android-sdk-libsparse-utils`), `erofs-utils`, zip etc.
2. **Pinned download** into `out/tools/`, with version and SHA-256 checked, when there is no
   compatible apt package: Mike Farah's yq 4.54.3 (the apt `yq` is a
   different tool, written in Python, and does not work here).
3. **Pinned build**: lpunpack, lpmake and lpdump have no Ubuntu package and are built from
   [UN1CA/external_android-tools](https://github.com/UN1CA/external_android-tools) at commit
   `f9bef94`, in `out/tools/android-tools/`. If the local UN1CA fork
   (`../ShitStockModOrSomething`, next to this repository; `HYOS_UN1CA_DIR` changes the path) has
   those commits, the code comes from it, without network; otherwise, from the network. The build
   lives in `scripts/android_tools.sh`, derived from `external/make.sh` of
   [UN1CA](https://github.com/salvogiangri/UN1CA), by Salvo Giangreco, under GPL-3.0-or-later;
   the file keeps the author and license and describes the adaptations. The build packages
   (clang, cmake, ninja, `-dev` libraries) also come from apt, only when a build is needed. The
   first build takes about 5 minutes and uses 1.2 GB of source.

| Group | Tools |
|---|---|
| 1 — System | bash, curl, coreutils, flock and unzip |
| 3 — HyperOS | jq and yq |
| 4 — Extraction | lz4, simg2img, lpunpack, tar, gzip, pgrep, fsck.erofs, dump.erofs and coreutils utilities |
| 5 — Tests | zip and lpmake |
| 6 — Kernel | system clang, lld and llvm (accepted with a version suffix), bc, flex, bison, make, gcc, perl and git |
| 7 — Images and packages | mkfs.erofs (sekaiacg's erofs-utils, built), lpmake, lz4, brotli, zip, tar, cpio, gzip and the AOSP updater (prebuilt by UN1CA) |
| 8 — APK, APEX and signing | Java 17+ (apt), apktool 3.0.3, apksigner and zipalign from build-tools 37.0.0; debugfs, dumpe2fs, resize2fs and e2fsck (e2fsprogs, apt) to edit the APEX payload |
| 9 — AVB | avbroot 3.37.1 (footers, vbmeta and checks) and openssl |

```bash
scripts/dependencies.sh list          # groups and the origin of each tool
scripts/dependencies.sh check         # present, missing and incompatible
scripts/dependencies.sh plan          # what would be installed, without changing anything
scripts/dependencies.sh install       # installs what is missing (all groups)
scripts/dependencies.sh install extract
```

If nothing is missing, the install does not call apt or sudo; it only checks the receipts of the
pinned downloads. Without apt (a non-Debian/Ubuntu distribution), the script stops before any
download and lists the packages to install manually. The pinned downloads support Linux x86_64
and aarch64. Exception: apksigner and zipalign come from the Android SDK build-tools, which
Google only publishes for x86_64. Those packages are kept in `out/tools/downloads/` and reused if
the SHA-256 matches. The install uses a lock against simultaneous runs. `HYOS_TOOLS_DIR=/path`
changes the destination of the local tools; the scripts prefer them over the ones in PATH.

Sources: [jq](https://github.com/jqlang/jq/releases/tag/jq-1.8.1),
[yq](https://github.com/mikefarah/yq/releases/tag/v4.54.3) and
[android-tools](https://github.com/UN1CA/external_android-tools).

```bash
scripts/downloader.sh --help
```

## Samsung firmware (removed)

Until 29/11/2026 the build downloaded (samloader) and extracted the Samsung SM-G986B/DBT firmware
for the old Samsung vendor base. It is no longer used: the vendor is the LineageOS 24.0 y2s one,
and the few Samsung inputs still needed are fixed files in `configs/avb/` and
`configs/samsung-stock/` (see their README).

## HyperOS

The user set the donor **nezha**, region **China (CNXM)**, **Fastboot** package. These
references are in `configs/hyperos.conf`, together with `VERSION=latest`: the user chose to always
download the newest version available in the catalog. Android was not pinned; the default
channel is still `Stable`.

```bash
scripts/downloader.sh hyperos list --config configs/hyperos.conf
# Download the newest one (VERSION=latest from the configuration):
scripts/downloader.sh hyperos download --config configs/hyperos.conf
# Or pin a version returned by the listing (overrides the configuration):
scripts/downloader.sh hyperos download --config configs/hyperos.conf --version 'OS…'
```

The file accepts `DEVICE`, `REGION`, `METHOD`, `VERSION`, `ANDROID` and `BRANCH`. `DEVICE` and
`METHOD` are mandatory in the file. To download, region and version must be in the file or given
on the command line. `VERSION=latest` selects the newest one on every run; to always reproduce
the same package, replace `latest` with an `OS…` version. Reading uses `KEY=value` data, without
running shell content; explicit options override regardless of the argument order.

It can also be queried directly:

```bash
scripts/downloader.sh hyperos list --device nezha --region CNXM --method Fastboot
```

`--device` accepts the base codename or the exact regional codename. `--region` filters the
version suffix, such as CNXM. You can filter by `--android N` and `--branch 'Stable Beta'`; the
default channel is `Stable`. Downloads refuse ambiguous selections. Choosing the donor does not
prove the port's compatibility with the S20+.

The data comes from the [MIUI Updates Tracker, by XiaomiFirmwareUpdater](https://github.com/XiaomiFirmwareUpdater/miui-updates-tracker),
which also tracks HyperOS. We use the public YAML `data/latest.yml`, without copying the project's
code. This catalog holds the current versions per variant; it does not offer a full history. A
missing version will not be found just by passing `--version`. `--catalog file.yml` allows
querying a saved catalog with the same schema (JSON is accepted too). The link's availability
depends on the origin server.

curl downloads the HTTPS link provided by the catalog, follows HTTPS redirects and resumes
`.part` files. After validating the published MD5, the script renames the file and writes a
`.json` manifest with the ROM metadata. MD5 detects transfer corruption; it is not equivalent to
validating the ROM signature. Existing final files are checked before being reused. If the MD5 is
wrong, the script keeps the file and explains how to restart. A per-file lock prevents
simultaneous HyperOS downloads into the same destination. The packages go to
`out/downloads/hyperos/<codename>/`.

For both sources, `--output /path` changes the base directory. Downloads only happen with the
`download` action; `list` queries only the metadata.

## ADB over Wi-Fi

`scripts/adb_wifi.sh` connects to the test device without any cable, through the native Android
*Wireless debugging* (Developer options; TLS, paired with a code, switched on from the phone):

```bash
scripts/adb_wifi.sh pair HOST:PORT CODE   # once per computer: address and code of "Pair device with pairing code"
scripts/adb_wifi.sh connect               # find the phone over mDNS, or reuse the last address
scripts/adb_wifi.sh connect HOST:PORT     # the address shown under Wireless debugging (it changes on every toggle)
scripts/adb_wifi.sh off                   # disconnect and switch Wireless debugging off (root)
scripts/adb_wifi.sh status
```

The phone and the computer must reach each other: on a router with client (AP) isolation, use the
phone's Tailscale address (100.x) as HOST or turn the isolation off; mDNS discovery only works on
the same LAN. The last address is kept in `out/.cache/adb-wifi/address`; dependencies are the
`adb-wifi` group.

### Device health check

`scripts/device_check.sh` checks an installed ROM over ADB, read-only (root through KernelSU `su`
when granted):
- boot state and time, SELinux mode and denials grouped by domain;
- crashes, tombstones and init services restarting;
- the expected AIDL and HIDL HALs of the detected vendor base (LineageOS or Samsung);
- audio, Bluetooth, camera, sensors, fingerprint, Wi-Fi and radio;
- display modes (including whether 120 Hz is announced and whether the Xiaomi SurfaceFlinger
  override pins the mode), refresh settings and brightness;
- the charging nodes (`wc_tx_en`).

```bash
scripts/device_check.sh                    # report in out/device-check/<UTC time>/
scripts/device_check.sh --serial SERIAL --compare out/device-check/<earlier>
```

`summary.txt` has one `PASS|WARN|FAIL|SKIP area: detail` line per check; `raw/` keeps the dumps.
`diff.txt` compares the run with the newest earlier report. The exit code is 1 when a check
failed. Dependencies are the `device-check` group; test: `tests/test_device_check.sh`.

## Verification

The local tests use small packages and simulated transports, without downloading firmware. They
need Bash, jq and yq v4, plus the Linux tools listed above.

```bash
bash tests/test_build.sh
bash tests/test_downloader.sh
bash tests/test_extractor.sh
bash tests/test_package.sh
bash tests/test_recovery_images.sh
```

`tests/test_extractor.sh` builds synthetic Samsung and HyperOS packages, with a real `super`
generated by `lpmake`, and also needs `lpmake` and `zip`.

`tests/test_build.sh` uses a simulated downloader and extractor and checks the call order, the
pre-check, the dry run, the source selection, stopping on failure and option validation.

## Dependency check

```bash
# Check all 10 external tools the downloader uses
scripts/downloader.sh --check-deps
# Check the dependencies of the HyperOS query and download
scripts/downloader.sh hyperos check-deps
```

The terminal shows each tool as `OK`, `MISSING` or `INCOMPATIBLE`, plus the totals of checked,
missing and incompatible tools. yq is validated as Mike Farah's v4. The exit code is `0` when the
check passes and `1` when a dependency is missing or yq is incompatible (`echo $?` shows the
code). No dependency is installed automatically.

The `list` and `download` actions also run this check before starting, considering only the
tools the operation needs. For example, a HyperOS query with a local catalog does not need curl. The diagnostics are written to stderr, keeping
stdout for the query output.

## Download progress

The HyperOS download uses curl's bar (`--progress-bar`), with a percentage when
the server reports the content size. If the size is unknown, curl may use an activity indicator
instead of a percentage. Resuming stays enabled. The bar represents the
transfer; the HyperOS MD5 check happens afterwards. No transfer bar starts when the file was
already verified and reused. The catalog query stays silent.

## Module notes

The `vendor/64-bit only ABI` and `odm/64-bit only ABI` modules configure arm64 apps/zygote and
dex2oat64 in the `patches` stage, keeping the native ARM32 drivers. See the
[APEX analysis and compatibility limits](docs/abi64-apex.md). The vendor properties
`dalvik.vm.isa.arm.variant` and `dalvik.vm.isa.arm.features` must keep their original values, as
the user instructed, to avoid boot problems; the ABI64 module preserves them.

The `vendor/Samsung multimedia compatibility` module publishes, through a relative link, the
Samsung `media_profiles_V1_0.xml` as `media_profiles_vendor.xml`, the name `media.settings.xml`
asks for in HyperOS. It does not replace an existing regular file. It also allows
`MREMAP_MAYMOVE` in the restricted Codec2 policy, completes the OMX seccomp extension with only
the calls present in the Samsung stock and removes from the RC the request for nonexistent task
profiles. These changes address the zygote abort in the `CamcorderProfile` preload, the current
Codec2 `SIGSYS` and late paths of the Exynos codecs; boot validation is pending. See
[the OMX and Codec2 audit](docs/samsung-codecs.md).

The `product/Samsung brightness compatibility` module generates, for physical ID 0, the panel's
real stock curve: 272 points, normalized backlight and 2..800 nits. The buildable
`system/Samsung SehLights compatibility` module adapts `services.jar` to the Binder extension of
the Samsung HAL and delivers the raw level in 0..48600 only for the display light; the other
lights keep the AOSP interface. This fixes both the old abort of the whole API 30 table and the
`UnsupportedOperationException` seen on the device. To integrate from a clean base:
`./build.sh y2slte --from base --to images --fast`. See
[the brightness diagnosis and implementation](docs/boot-loop-20261117-brightness.md).

The `product/Resolution switch` module declares `screen_resolution_supported` (1440, 1080) in
`device_features/nezha.xml`, enabling the WQHD+/FHD+ option in Settings. The Samsung panel has
1440x3200 and 1080x2400 physical modes, so the Xiaomi WindowManager also switches the physical
mode. A preferred mode set earlier with `cmd display set-user-preferred-display-mode` may
conflict with the choice; clear it with `cmd display clear-user-preferred-display-mode`. The
calibration converts to dp the status bar dimensions that the Xiaomi overlays carry in px, so the
bar and the clock scale on FHD+.

The `vendor/Samsung performance boost` module makes the Power HAL interaction and app launch
hints reach the Samsung HYPER-HAL. These hints raise CPU, memory and GPU (minimum `40#`), and the
module restores the sysfs permissions of the HyPer block of the Samsung `init.rc`. Without it,
the GPU stayed at 156 MHz during animations.

The `vendor/eSIM on slot 2` module installs the `hyos_esim` service
(`/vendor/bin/hyos_esim --esim-boot`), which runs once after boot. On the S20+, the eSIM and
physical tray 2 share the modem's second slot. If the modem restores an old configuration and the
slot goes back to the empty tray 2, the service gives it back to the eSIM with the Samsung switch
command. With a physical SIM in tray 2, it does nothing. The result shows in logcat with the
`HyOS-eSIM` tag. To switch by hand, as root: `hyos_esim slot2 15 14 00 06 01 XX`, with
`XX` = `10` (eSIM) or `11` (tray), between `21` (SIM off) and `20` (SIM on).

The `product/Xiaomi eSIM LPA` module installs `MIUIEsimLPA` (`com.miui.euicc`) from the nezha
global ROM, which the CN ROM does not ship, to download, enable and switch eSIM profiles from
Settings. Its two files are blobs of `blobs/nezha_global` (the pinned global package): the build uses
them when they are in place, otherwise it downloads the package and stores them, SHA-256 checked. By
hand:

```bash
bash scripts/blobs.sh fetch nezha_global --local --prune
```

The APK keeps its original Xiaomi signature (the same platform as the base). Details in
`docs/ims-esim.md`.

The `product/Signature permission allowlist` module lets the Xiaomi apps preinstalled in
`product/data-app` (sound and screen recorder, clock, notes, gallery...) receive their signature
permissions again, such as `CAPTURE_AUDIO_OUTPUT` for the recorder. These apps are installed to
`/data/app`, so Android 15+ only grants them signature permissions from a
`<signature-permissions>` allowlist. HyperOS takes that list from the Xiaomi cloud, which never
reaches this device. At build time the module writes
`product/etc/permissions/signature-permissions-hyos-data-app.xml` for every platform-signed APK
of `product/data-app`.

The `vendor/HyperOS SELinux access on LineageOS` module adds the SELinux grants found by the
30/11/2026 sweep (`docs/selinux-sweep-20261130.md`). Each grant covers an object that exists on
the device. The `vendor/Xiaomi rescue partition on prism` module gives HyperOS its `/mnt/rescue` (on nezha,
a partition for update_engine, recovery, misight and mqsas logs) on the Samsung `prism` partition
(about 1 GB, used only by One UI). The first boot formats `prism` once as ext4 with the label
`hyos_rescue`, which erases its Samsung CSC content (flashing the stock firmware restores it).

The `system/Surface generation after disconnect` module patches one instruction of the HyperOS
`libgui.so`, so that `Surface::disconnect` keeps the generation number. Without it, the Exynos
OMX decoders could not switch output surface, and Pinterest-like video feeds froze for about
2.5 s whenever a video scrolled away. The `system_ext/Keep a disabled SIM disabled` module makes
the Xiaomi `DefaultSimManager` wait up to 30 s for the eSIM subscription before it re-enables a
disabled physical SIM at boot.

The calibration also declares `config_biometric_sensors` (`0:2:15`) in
`AospFrameworkResOverlay`. That way the framework registers the Samsung HIDL fingerprint and the
option shows in Settings. The under-display FOD position has not been validated yet. The
`vendor/Samsung fingerprint on HyperOS` module sets `persist.vendor.sys.fp.vendor`, which HyperOS
requires to consider the fingerprint present. It also declares the under-display reader
(`ro.hardware.fp.fod` and the icon position/size in 1440x3200 pixels), instead of a rear sensor.

The calibration places the dynamic island over the S20+ camera: `cut_out_center_y` is 20 dp,
from the Samsung floating_feature `PUNCHHOLE_VI`. The `product/Samsung dynamic island` module
(26 dp compact island) is disabled, because it broke the charging island.

Double tap to wake (D2TW) and tapping on AOD depend on the `HyosTouchPower` bridge in
`services.jar`. It turns `aot_enable`/`aod_enable` on in the touch driver and opens or closes the
touchscreen in `/sys/class/sec/tsp/enabled` (`2`/`1`) as the screen turns on or off.

The `product/Panel density` module sets `ro.sf.lcd_density=588` (about 392 dp on the 1440 px
panel), instead of nezha's 480, which left the interface tiny.

The `system/Bluetooth APEX patches` module rebuilds the `com.android.bt` APEX: on the S20+ the Bluetooth
stack also cancels the stream start timer with the HIDL HAL (without it, the headset was
disconnected 15 s after playback started), and on both platforms aptX HD is offered without the
Qualcomm split A2DP (docs/bluetooth-a2dp.md).

`scripts/fingerprint_seh.sh` (fingerprint diagnostics, reads the port only) sends `sehRequest`
(`bridge` starts a test touch bridge in Java; requires `javac` and `android-d8` from the catalog)
to the Samsung HAL through `adb` as root: `request CMD PARAM` or `touch-loop`. State in
[docs/ultrasonic-fingerprint.md](docs/ultrasonic-fingerprint.md).

Global blur was checked live: properties, `BlurController`, Xiaomi glass calls and RenderEngine
were active in the control center. No redundant prop was forced. A visual absence limited to the
launcher, recents or another screen must be diagnosed in that specific consumer.

The `system_ext/Skip Find Device` module rebuilds `Provision.apk` so that
`DefaultActivity$FindDeviceState.isAvailable(Z)` returns available without querying
`content://com.xiaomi.finddevice.provider`, and so that a `0` result received in
`FindDeviceState` advances with `transitToNext()` instead of going back to the account step.
MIUIScout had identified the synchronous query as a hang of the setup wizard main thread; the new
capture showed that, once the query was removed, `FindDeviceSettingsActivity` finished and the
queue went back to `LoginActivity`, because `StateMachine.run(0)` called `transitToPrevious()`.
It does not fix the provider. The first implementation of that second edit had the conditions
inverted; the current source correctly limits the conversion to `-1` to the `FindDeviceState`
case with result `0`, and the test checks that semantics. The local image still has to be redone
from `base` and validated on the device. Details in
[the Find Device diagnosis](docs/provision-finddevice.md).

Encryption: `vendor/Disable encryption` is enabled on both targets of the Samsung vendor base and removes the encryption
options from the `fstab*` files in `vendor/etc`, including `fileencryption=ice` of `/data`,
`/keydata` and `/keyrefuge`. It keeps the other mount options and AVB. Redo `patches`, `images`
and `package` to include the change in the vendor and in the ramdisk fstab. It does not decrypt
existing data; an already encrypted `/data` may require formatting, which erases the data. The
module does no formatting. Boot not validated yet. The LineageOS base keeps its official
FBE + metadata encryption (dm-default-key), needed by the virtual A/B COW images on `/data`;
moving an installed device to it requires formatting `/data` (all data is lost), and a recovery
that cannot decrypt Android 17 FBE no longer reads `/sdcard` (use `adb sideload`).

Temporary debugging: `system/Temporary debugging` sets `ro.debuggable=1` and `ro.adb.secure=0`; an
RC forces `persist.sys.usb.config=adb` as soon as the persistent properties are loaded. The stock
`mtp,conn_gadget` composition depends on `ss_conn_daemon2`, missing from the HyperOS base, and
prevented the bind of the whole USB gadget with error `-19`; the temporary mode uses only adbd's
FunctionFS. It goes in the `patches` stage; to include it in the package, redo from `patches` to
`package`. To remove it, use `ENABLED=false` in the
[module.conf](port/system/Temporary%20debugging/module.conf) and redo the same stages. The USB
change still needs device testing. To apply only the module to the prepared port:
`./build.sh y2slte patches --module 'system/Temporary debugging'`. Since reapplying patches can
invalidate modules that have a `compile.sh`, run `apps` before generating images:
`./build.sh y2slte apps images package --fast`. Skipping `apps` in that case leaves system without
the built artifacts, including the tethering APEX fixed for kernel 4.19.

The `out` of the neighbor project `ShitStockModOrSomething` points through a symbolic link to
`HyOS990/out/shitstockmod/`. That way its builds use the `out/` partition, keeping its tools and
outputs in their own subdirectory. The kernel it prepares will be in
`out/shitstockmod/kernel_tmp-exynos990/`.

Boot diagnostics: `system/Failures to recovery` (it was "Failures to fastboot" from 19/11 to
26/11/2026; back to recovery at the user's request) redirects init's configurable fatal routes to
recovery. The kernel patches (ExtremeKRNL `0023`, LineageOS kernel `0011`) convert
`bootloader`/`fastboot` requests and the boot timer to recovery as well. Redoing `./build.sh y2slte --from patches --to package` includes the changed RC
files and the fatal target in the boot command line. The module can be disabled in
`module.conf`. It does not cover kernel panics, bootloader failures or every internal path of
binaries/APEXes.

The kernel also gets our own patch
`patches/kernel/extremekrnl/hyos990/0001-redirecionar-bootloader-para-recovery.patch`:
`bootloader`, `fastboot`, `bl` and `fb` requests, with or without a reason after a comma, go to
recovery in the Samsung/Exynos drivers. `recovery,<reason>` is normalized to the exact target the
driver accepts. Download stays available. It does not cover panic, watchdog or autonomous
bootloader decisions. To include it in the artifact, redo `./build.sh y2slte --from kernel` (or
y2s); applying it to the sources does not modify BOOT/AP already generated or installed. Our own
series has separate hashes, after the imported patches, and is recorded in the `origin.txt` of
the new builds.

Since 19/11/2026, the incremental patch `0013-falhas-para-fastboot.patch` replaces the target of
`0001`: `bootloader`, `fastboot`, `bl` and `fb`, with or without a reason, become `bootloader`
(fastboot in the Samsung/Exynos drivers); `recovery,<reason>` still becomes `recovery`, and an
explicit `recovery`, Download and the other commands stay as they are. The boot timer now reboots
into fastboot when the deadline expires. It does not touch KernelSU-Next.

Our own patch `patches/kernel/extremekrnl/hyos990/0012-epoll-pwait2.patch` adds syscall 441,
required by the HyperOS 17 `libutils.so`. Without it, kernel 4.19 answers `ENOSYS`, `Looper`
returns `POLL_ERROR` and `RenderThread` aborts `system_server` or the Setup Wizard. The
implementation keeps the kernel signal mask and converts the timeout to milliseconds with
validation. The build `./build.sh y2slte --from base --to images --fast` redid the images and
`./build.sh y2slte kernel --fast` generated the boot and the kernel ZIP with the syscall
included. Details and evidence in [boot logcat](docs/logcat-boot-20261117.md).

Investigation of the Java/native callers of RescueParty and BootMonitor, including the paths
that still escape this module: [fastboot diagnosis](docs/rescueparty-fastboot.md).

`system/SELinux VNDK compatibility` reads `ro.vndk.version` from the vendor and selects the
matching Samsung mapping (`30` → `30.0.cil`, without pinning that version). It checks
`plat_sepolicy_vers.txt`, filters expressions with no reference in the vendor/odm CIL policies
and keeps the needed auxiliary definitions. It generates the file in
`system/etc/selinux/mapping/` through the module mechanism, keeping the original extraction. On
its own it does not guarantee the compatibility of the whole SELinux policy. To reapply:
`./build.sh y2slte patches --module 'system/SELinux VNDK compatibility'`. Then redo `images` and
`package` to include it in the installer.

Standalone use of the filter:

```bash
scripts/filter_cil.sh --vendor PATH/vendor --odm PATH/odm \
  --mapping-base BASE_PATH/system/etc/selinux/mapping \
  --output-dir out/analysis/mapping
```

A missing/conflicting property, a diverging version, a missing mapping or invalid syntax stop
without replacing an earlier result. Non-numeric versions such as `current` require an explicit
decision, without automatic approximation.

The ExtremeKRNL kernel requires the **original Android Clang 14 r450784d** and the original
binary tools `mkbootimg` and `mkdtimg` (no Python), installed as `extreme-mkbootimg` and
`extreme-mkdtimg` by the catalog with pinned commit and SHA-256. The kernel stage calls the
imported `build.sh` with `-m y2s -k y -r n`; LTE uses a second call `-m y2slte -k y -r n -d y`,
only for the device trees. It keeps the ExtremeKRNL ramdisk, checks the embedded Image/DTB and
delegates fstab, recovery parameters and AVB to the package stage. `--stock-boot` is still
accepted for compatibility, but does not replace that ramdisk.

The Clang package includes the LLVM tools and their libraries. `./build.sh deps` (or
`scripts/dependencies.sh install kernel`) installs it into `out/tools/kernel/clang-r450784d/`,
with SHA-256 and an integrity receipt. It does not use the system clang as a replacement. The
original package requires Linux x86_64.

### Autonomous kernel logs on CACHE

The kernel has its own collection every 30 seconds until the boot is confirmed and, after that,
only before normal reboots, without an Android service. It saves up to four boots in
`/cache/hyos990-logs/slot-{0,1,2,3}`. The port module prepares `/cache` as a real directory. The
kernel and images must be redone to include the change. See
[logs on CACHE](docs/kernel-logs-cache.md) for the sources, collection from recovery and limits,
especially panics and flashing a new CACHE image.

The ExtremeKRNL kernel also writes the same logs to `/data/hyos990-logs`, at the DATA root, as
soon as it is mounted as ext4/F2FS and writable. It needs no Android service; it does not mount
or unlock DATA. Format Data deletes those logs. (The CIP kernel dropped this DATA copy in its
patch `0022`, after the user reported kernel panics.)

The incremental build keeps the Image objects in `out/kernel/build-extremekrnl/<target>` and the
LTE DTBO objects in `out/kernel/build-extremekrnl/<target>-dtbo-lte`, avoiding switching the
Image configuration to LTE. The native build keeps the shared configuration when the caller has
checked it; code changes are still handled by Kbuild.

When running only `./build.sh y2slte kernel`, the builder now also generates the installable ZIP
in `out/package/y2slte/`, using the port fstab and the AVB signature. If it is already built,
package without rebuilding with:

```bash
./build.sh y2slte package --format kernel
```

That format does not require the partition images. It requires a prepared port (fstab), the
stock pieces and the packaging dependencies. When only the LTE overlay exists, the ZIP is
specific to y2slte and checks for G985F before writing boot/dtbo. With both overlays, it keeps the
universal ZIP. It does not write USERDATA/CACHE.

Collector fix: kernel patch 0006 mounts CACHE through its own directory in `/dev`, without
requiring the ROM's `/cache` link to be replaced. In recovery, the logs stay in
`/cache/hyos990-logs`. The new kernel must be built and installed; no flash was done
automatically.

The collector now also follows init's mount namespace and retries every second until the first
finished copy; after that it uses the 30-second interval. This fix requires a new kernel and still
awaits device validation.

The [collector audit](docs/kernel-logs-audit.md) documents the additional fixes for
credentials, the pstore mount, per-file publishing and the bounded wait at reboot. The new test
`bash tests/test_kernel_cache_io.sh` uses the already prepared ExtremeKRNL tree and compiles the
real C functions with a simulated VFS/wait; it does not test physical writes on the device. No new
tool is needed.

### Automatic recovery after five minutes of boot

The kernel starts a timer before `/init`, counting **300 seconds from the start of the kernel**.
If Android does not confirm `sys.boot_completed=1`, it requests a reboot (now into fastboot) and
tries to keep the logs. It does not depend on the boot animation. On a first boot this deadline
also includes app optimization; in the 17/11/2026 collection it expired while `system_server` and
`dex2oat` were still working, without any fatal process. See the
[timer and data partition diagnosis](docs/boot-loop-20261117-timer-data.md). The
`system/Boot timer` module only provides the confirmation and its SELinux context. **Update system
too: installing only the new kernel on a ROM without the rule makes it reboot after the deadline
even if Android boots.** Generate the set with `./build.sh y2slte --from kernel`. Configuration,
states, excluded modes and limits in [boot-timer.md](docs/boot-timer.md). Local test:
`bash tests/test_boot_timer.sh` (simulated clock/reboot, no device).

The packager blocks concurrent runs on the same destination and uses an exclusive `.work.XXXXXX`
directory per run. A second run waits for the first, without deleting its temporaries. On
failure, the directory is kept and its path is reported for diagnosis. The kernel does not need to
be rebuilt to repeat only the packaging: `./build.sh y2slte package --format odin`.

Device validation: the first log copy to CACHE was confirmed on 15/11/2026; DATA still missing.
Patch 0010 fixed the EACCES returned by the following collections, caused by validating the mode
of the already mounted point. This fix needs a new kernel; see docs/kernel-logs-cache.md and the
test `bash tests/test_cache_mount_reuse.sh` (simulated mounts).

Current splash diagnosis: the `vendor/Restore TEEGRIS waits` module puts back and validates the
stock order of `vendor.tzdaemon/tzts_daemon=Ready` before publishing the matching readiness. It
replaces the diagnosis that removed those waits; it does not guarantee the internal VaultKeeper
failure is fixed. Include it with `./build.sh y2slte patches images`. Details in
[splash-teegris-diagnosis.md](docs/splash-teegris-diagnosis.md).

The `vendor/ueventd configuration` module copies the original Samsung `ueventd.rc` to
`/vendor/etc/ueventd.rc`, the path HyperOS imports, keeping the original and all the rules.
Applied to the LTE port; include it with `./build.sh y2slte images package`. The reading by ueventd
and TEEGRIS working still need to be validated on the next boot.

## License

HyOS990's own scripts and modules (the builder) are released under the GNU General Public License v3.0 or later
(`LICENSE`), which several scripts derived from UN1CA (GPL-3.0-or-later) already require. Third-party
code keeps its own license and attribution, stated in each file header or module README: the kernel
patches are GPL-2.0, and the Android sources and patches are Apache-2.0. `security/` only holds the
public AOSP test keys; release builds are signed with private keys that are not in this repository.
Own source files carry `SPDX-License-Identifier: GPL-3.0-or-later`; files without that line and with no
other license header are covered by the same license.

### Battery drain report

`scripts/battery_report.sh start` (resets batterystats and saves the kernel counters) and, after a
period of use or a night idle, `scripts/battery_report.sh report`: `out/battery-report/<UTC time>/`
with `summary.txt` (drain per hour, suspend count, the wakeup sources that kept the phone awake
longest, the most frequent wakeup reasons, batterystats tops) and `raw/` with the full dumps. Root
(KernelSU) is needed for the kernel counters. Group `device-check`.
