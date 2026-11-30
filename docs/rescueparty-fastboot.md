# Investigation of RescueParty, BootMonitor and fastboot

Check on 15/11/2026, on the local y2slte port of HyperOS nezha
OS4.0.5.0.XPACNXM. Static analysis and read-only USB queries.
No reboot call, flash, build or binary change.

## Result

There are reboot paths that the module `system/Failures to recovery` (`Failures to fastboot` from 19/11 to 26/11/2026) does not cover.
In the analyzed Java recovery components, no direct call with the literal
destination `fastboot` or `bootloader` was found. Reboots with reason
`RescueParty`, `rescueparty` and routes to recovery were found.
This does not exclude dynamically built destinations nor prove which path
ran on the device. The actual caller still requires a log of the failed boot.

## Framework and services

Decompiled to smali with the catalog's apktool: framework.jar,
miui-services.jar, miui-framework.jar and xiaomi-framework.jar. The
services.jar decompilation from the signature module was reused, after checking that the
four classes*.dex of the compiled JAR are identical to those of the JAR installed in the port.
The container hash differs due to later processing; that hash was not used
as a substitute for comparing the DEX files.

| Component | Confirmed method/path | Destination or effect |
|---|---|---|
| framework.jar | `android.stability.flags.Flags.enableHyperRescueparty()` | Returns `true` in this base |
| services.jar | `SystemServer`, branch `StartCrashRecoveryModuleXM` | Selects the Xiaomi module when the flag above is on |
| miui-services.jar | `SystemServerImpl.addCrashRecoveryModuleXM()` | Starts `CrashRecoveryModuleXM$Lifecycle`; its `onStart` registers `RescuePartyXM` |
| miui-services.jar | `RescuePartyXM.executeWarmReboot()` and lambda | `PowerManager.reboot("RescueParty")` |
| miui-services.jar | `RescuePartyImpl.maybeDoResetConfig()` | With a reset already in progress, sets `sys.powerctl=reboot,RescueParty`; its lambda also calls `reboot("RescueParty")` |
| miui-services.jar | `PackageWatchdogImpl.lambda$executeWarmReboot$0()` | `PowerManager.reboot("RescueParty")` |
| services.jar | `PowerManagerService.lowLevelReboot(reason)` | Builds `reboot,` + reason and writes to `sys.powerctl`; normalizes recovery/recovery-update to recovery |
| framework.jar | `RecoverySystem.rebootPromptAndWipeUserData()` | Path with BCB and `--prompt_and_wipe_data`; if there is a checkpoint, tries `vold.abortChanges` and has a reboot fallback with reason `rescueparty` |
| miui-services.jar | `SystemServerImpl.rebootIntoRecovery()` | BCB with `--show_version_mismatch` and `sys.powerctl=reboot,recovery` |

The module selection result is static: it does not show that system_server
reached that step in the observed boot. `RescueParty` is a reboot reason,
not a synonym for fastboot. `mFastBootList`/`ProcessPolicy` deals with apps;
the DeviceLock references to fastboot locking do not show a reboot call
into that mode.

## RescueParty inside the APEX

Also inspected `com.android.crashrecovery.capex`, including the JARs
`framework-crashrecovery.jar` and `service-crashrecovery.jar` of the ext4 payload.
The port's CAPEX and the extracted one have an identical SHA-256:
`c1babb552c0e161e7cbaa3b26c30e23a870f76f352a6e3c19a17f2e01a70131f`.

The `RescueParty` of that module implements warm reboot with reason `RescueParty`
and factory reset via `RecoverySystem`. The selection found in SystemServer
favors the XM implementation; do not assume that modifying only that APEX
would cover the active RescueParty. No paths were disabled nor data deleted.

## Native binaries

The `.gnu_debugdata` sections were opened only in analysis copies to
obtain function names/addresses. The conclusions below combine symbols,
AArch64 instructions, referenced literals and, where indicated, AOSP code.

| File | Path found | Limit of the conclusion |
|---|---|---|
| system/bin/init | `HandlePowerctlMessage`, VA `0x1104b0` | Implements fastboot/bootloader destinations. The presence of the dispatcher does not identify who requested the reboot |
| system/bin/init | `SecondStageBootMonitor`, VA `0xe6650` | Waits for `sys.boot_completed=1`; on timeout, writes `c` to `/proc/sysrq-trigger`, causing a panic |
| system/bin/init | Monitor initialization, VA `0xdf3f8`–`0xdf4f4` | Requires `ro.debuggable=true` and `ro.boot.boot_timeout>0` (default 0). No positive definition found in the local props/RC; the value received from the bootloader on the system has not been collected yet |
| system/bin/init | `monitor_boot_failed`, VA `0x14be40` | Xiaomi routine with an FBE check and writing of recovery messages; it is not a literal call to fastboot |
| system_ext/bin/hypsys_system | `BootMonitorThread::threadLoop`, VA `0x48f9c` | Confirmed calls to property_set with `sys.powerctl=reboot,recovery` at `0x4a724` and `sys.powerctl=reboot,BootMonitor` at `0x4a784` |

The monitor panic does not go through the RC `reboot_on_failure`/`critical` rules
nor is it prevented by `androidboot.init_fatal_panic=false`, which configures another
init path. It may cause a later kernel/bootloader decision,
but no log proving that this timeout happened was identified.

Other candidates through references to RescueParty/BootMonitor: bootstat and
libPlatformProperties.so. References to reasons/properties were not treated
as proof that these files order a reboot into fastboot.

## Ramdisk, kernel and available artifacts

- The boot.img extracted from the local AP contains
  `androidboot.init_fatal_reboot_target=recovery` and `androidboot.init_fatal_panic=false`.
- The ramdisk still uses the Samsung `/init`, older than the HyperOS init. The
  init_fatal_reboot_target key and the corresponding configuration symbol were not
  found in it. There is initialization of the bootloader literal in reboot_utils and
  an InitAborter that ends in abort. This is a gap in the patch, not proof that
  this literal was used as the destination in this failure.
- In the ExtremeKRNL source, CONFIG_SEC_REBOOT=y. `drivers/samsung/sec_reboot.c`,
  lines 332–337, distinguishes recovery and bootloader by exact comparison.
  `drivers/soc/samsung/exynos-reboot.c`, lines 186–190, also contains the
  generic fastboot/bootloader and recovery mapping; the Samsung wrapper calls
  the lower routine with `sw reset`, so do not confuse the two paths.
- The current module keeps reasons in `reboot,recovery,<reason>`. The AOSP init
  passes additional parameters on to the syscall destination; this does not match
  the kernel's exact comparison. The BCB may route to recovery anyway:
  the mismatch deserves a fix, but does not prove the fastboot cause.
- In the port's loose RC files, apexd, BoringSSL, vold, netbpfload and hyper_bpfloader
  already point to recovery. The fastboot references in atrace/perfetto are about
  boot tracing, not reboot commands.
- The local AP available during the analysis was still in the previous format,
  without userdata/cache; its ramdisk fstab kept fileencryption=ice.
  It was not assumed that this is the same artifact flashed by the user.

The device answered fastboot with `is-userspace: no`; product, version,
boot-reason, reboot-reason, reason and all gave no useful values.
There was a new USB enumeration during the query; no reboot command was sent.
ADB was not available to get the log of the failed boot.

## Evidence and next diagnosis

Copies, smali and disassembly are in `out/analysis/fastboot-20261115/`.
Nothing was changed in the extracted bases, port partitions or existing artifacts.
Look in the next system log for: `Received sys.powerctl`, `Boot command`,
`BootMonitorThread`, `RescueParty`, `reboot cmd`, `sec_reboot` and the first
mount/SELinux/APEX error or panic. Also collect `/proc/cmdline`,
`ro.boot.boot_timeout`, pstore, last_kmsg and BCB. A new boot or collection through
recovery was not triggered in this investigation.

Possible fixes, not yet implemented in this analysis: normalize the
recovery destination for the Samsung kernel; handle the RescueParty/BootMonitor reasons
in the callers; evaluate the ramdisk init and the timeout monitor. Redirecting
reboots does not solve the error that prevents boot.

## External research: Xiaomi/Qualcomm (15/11/2026)

At the user's request, the paths into fastboot on the Qualcomm base and
documented cases of HyperOS ports were researched. No primary source was found
that establishes a statistically dominant cause for all Xiaomi devices.
The evidence identifies different mechanisms:

1. **Failure before Android.** In the historical public implementation of the Qualcomm
   ABL, `LinuxLoaderEntry` calls `LoadImageAndAuth`; an error in that step
   diverts to fastboot. The routine also accepts a fastboot request through the
   reset reason or a button. This shows that fastboot can be decided
   by the bootloader, without a call in services.jar or RescueParty. It is not
   nezha's proprietary code nor proof of the behavior of all Xiaomi devices.
   [Qualcomm/Code Aurora source](https://gitlab.com/Codeaurora/abl_tianocore_edk2/-/raw/uefi.lnx.6.4.9.r1-rel/QcomModulePkg/Application/LinuxLoader/LinuxLoader.c).
2. **Fatal init failures.** AOSP uses bootloader as the default fatal destination,
   which can be overridden by the corresponding parameter. It is a real failure path,
   different from app RescueParty. The recovery destination of the local boot
   was already checked, with the caveat of the ramdisk's old init.
   [AOSP source](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/reboot_utils.cpp).
3. **RescueParty does not have fastboot as its documented default final destination.**
   The AOSP documentation describes escalation to recovery and a reset request.
   Therefore, attributing fastboot to RescueParty just by name is not supported.
   [AOSP documentation](https://source.android.com/docs/core/tests/debug/rescue-party).
4. **Panic observed in another HyperOS port.** The C30 report of the
   thyme-hyperos4-port project records PID 1 triggering a sysrq panic at about
   32.922 seconds, with netd aborting repeatedly and fastboot reappearing
   later. The author himself does not identify the first trigger nor
   prove the causal relationship with netd. That test's cmdline had
   init_fatal_panic=true, unlike the local boot analyzed. Do not equate
   that case with ours nor with the specific timeout monitor.
   [Original experiment report](https://github.com/ROCK-VK/thyme-hyperos4-port/blob/main/reports/C30_FIRST_BOOT_AND_PSTORE_REPORT.md).

**Application to HyOS990:** using the system of a Qualcomm Xiaomi does not transfer
the Qualcomm bootloader to the Exynos S20+. The packager works with boot,
dtbo, vbmeta and system partitions, without importing the donor's ABL/XBL. The
HyperOS Java/native paths remain relevant, but the physical reset and
fallback decisions must be investigated in the Samsung kernel/bootloader.
Do not apply A/B slot solutions or Qualcomm firmware flashing to the S20+.
Documentary research, without new ROM downloads, patches or flashing.

Primary sources to compare the behavior with the local binary:
[init monitor in AOSP](https://android.googlesource.com/platform/system/core/+/android16-release/init/init.cpp),
[handling of sys.powerctl](https://android.googlesource.com/platform/system/core/+/1d02727c47b64cf377b1376d8c9ee4e840b2c526/init/reboot.cpp)
and [init fatal paths](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/reboot_utils.cpp).

### New collection through manual recovery — 15/11/2026

With the device in TWRP through manual entry reported by the user, `last_kmsg`, `first_kmsg`, `sec_log`, `reset_reason`, dmesg and the records of `/cache/recovery` and `/tmp/recovery.log` were copied over ADB, without rebooting or flashing partitions. Files in `out/logs/boot-20261115-recovery-manual/`.

pstore was mounted and empty. `last_kmsg` contains Samsung bootloader records, including `Recovery Set!`, and ends at `Starting kernel...`; it does not contain the HyperOS kernel log. `first_kmsg` and `sec_log` identify the 4.19.87 kernel of 20/05/2022 of the recovery. The available reason is `RPON`, insufficient to determine the cause of the previous failure. No panic, sysrq or RescueParty call from the ported system was found in the collected records. `/data` was already mounted and contained only `media`; there were no bootstat, dropbox or tombstones directories. The manual entry into recovery is not evidence of automatic redirection by the port. The cause remains unconfirmed.

### Tracing the fatal init failure — 15/11/2026

Investigation independent of RescueParty, through disassembly of the executables and reading of the kernel source. The real BOOT partition was copied over ADB, without flashing or rebooting, to `out/analysis/fastboot-20261115/boot-lido-do-aparelho.img` (61,865,984 bytes). The header contains `androidboot.init_fatal_reboot_target=recovery androidboot.init_fatal_panic=false`. The ramdisk was extracted to `ramdisk-aparelho/`; its init has the same SHA-256 `cbc52cccb51c35e45936894192d6b8caf0802073b682331eb828c3f84db07032` as the Samsung init analyzed earlier. This confirms the analysis for the currently installed BOOT, but does not prove which code was reached in the previous attempt.

**HyperOS second stage:** `InitAborter` at VA `0x9b8a0` tests PID 1 and calls `InitFatalReboot(6)` at `0x9b8d8`. `InitKernelLogging` calls `SetFatalRebootTarget` at `0x9b904`. `InitFatalReboot` calls `RebootSystem` at `0x1196dc` (child after a delay) and `0x1197c0` (path without panic). This is the chain that can explicitly request bootloader without the framework: fatal failure → InitAborter → InitFatalReboot → RebootSystem → reboot syscall with the selected destination. The default destination is bootloader; with the recovery parameter correctly read, recovery is expected. No runtime choice of bootloader overriding the installed parameter was observed.

There is also a call to `SetFatalRebootTarget` at `0xc5020`, inside `Service::Reap` (`0xc465c`, size 3320): the critical services path can choose another destination before causing a fatal failure. The loose RC files of the analyzed port already have `critical target=recovery`; no concrete service requesting bootloader in the real failure was identified. Presence of code does not prove its execution.

**Samsung first stage:** `InitAborter` at `0x26ada8` tests PID 1 and directly calls `abort()` at `0x26add4`, instead of `InitFatalReboot`. The `InitFatalReboot`/`SetFatalRebootTarget` symbols and the selection parameter literal were not found in this executable. Therefore, the bootloader literal present in its reboot_utils constructor is not enough to state that it performs an explicit reboot to that destination. If the abort ends PID 1, the kernel has the path `kernel/exit.c:888` that causes `Attempted to kill init!`; `kernel/panic.c` may proceed to `emergency_restart`, with `CONFIG_PANIC_TIMEOUT=5` in the compiled kernel. That path is panic/reset, with no proof of fastboot selection. The Samsung debug code records the upload magic and kernel panic cause; no bootloader selection was found in it in that routine.

The installed BOOT still contains `fileencryption=ice` on userdata/keydata/keyrefuge. This shows that the removal planned in the module did not reach this ramdisk; it does not show that encryption started the failure. Potential error messages present in init, such as an early mount failure, are not equivalent to observed logs.

Primary reference for the modern mechanism: [AOSP reboot_utils.cpp](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/reboot_utils.cpp). The public source serves as comparison; the addresses and calls above were checked in the local binaries. It still remains to record the first fatal message or panic of the port to identify who triggers this chain on the device. No functional patch applied in this investigation.

### Actual collection path reported by the user — 15/11/2026

The Power button is worn out. The user reaches recovery by entering
Download mode and flashing the CSC cache, which routes the boot to TWRP.
They report that the same method preserved logs on ShitStockMod. Do not require the
Power button as a diagnostic procedure. No flash was repeated in this analysis.

Rereading the already collected last_kmsg found a pass through Download with
`sec_debug_work: download mode, skip all` and `clear_debug_flags: Clear DINFOM
and RAMBASE`. On the following pass, the bootloader records `sdn_init: magic
mis-matched`, `debug work should be skipped` and `skip sec debug work (no sdn
or keep data)`. Recovery manages to copy the previous buffer (`secdbg_lkmg_store:
succeeded`), but the recovered content is from the bootloader. This narrows the
problem to the validity/preservation/production of the previous record; it does not show
that the CSC cache deletes the logs nor that the HyperOS base is the cause.

The current comparison of the 33 kernel patches in
`patches/kernel/extremekrnl/kernel/` with those of
`../ShitStockModOrSomething/platform/exynos990/patches/extremekrnl/patches/`
resulted in 33 byte-for-byte identical. The Samsung log options are enabled
in the local compiled configuration. The directory
`out/shitstockmod/kernel_tmp-exynos990/` is empty, so there was no compiled
ShitStockMod BOOT/configuration available there for a real comparison
of the two artifacts. The same set of patches does not prove equality of
kernel, DTB, cmdline or execution.

Hypotheses still open: the port did not get to write the Samsung buffer; the
metadata or memory were invalidated during the transitions; or the two
artifacts differ in packaging/DTB/configuration. Pending: check the
effective artifacts and capture the boot attempt with sufficient preservation.
Do not treat the absence of logs as proof of an error in the Xiaomi system. No
functional change or boot/build test was done in this delivery.

### Redirection implemented in the kernel — 15/11/2026

At the user's request, our own patch
`patches/kernel/extremekrnl/hyos990/0001-redirecionar-bootloader-para-recovery.patch` was created,
applied after the imported series. In `sec_reboot()` and `exynos_reboot()`,
bootloader/fastboot/bl/fb, exact or followed by a comma and reason, become
`recovery` before the destination is interpreted. `recovery,<reason>` also becomes
`recovery`, solving the driver's exact comparison for those requests.
The change is logged in the kernel log. It does not change log buffers or BCB.

Download, upload, recovery-update, reasons such as RescueParty/BootMonitor and
null commands keep the previous behavior. It does not cover resets by
panic/watchdog or autonomous bootloader decisions; it does not fix the
system failure trigger. The active Samsung path writes the RECOVERY reason; the low-level
Exynos routine receives `sw reset` through the Samsung wrapper, as before.
The normalization in the Exynos driver covers its direct entry, without replacing
that wrapper protocol.

The preparer checks a separate manifest for our own series. It migrates the old
receipt only when commits and differences match, applies the patch and writes a
new receipt. Rerunning reuses the intact tree. `origin.txt` of the next
builds includes the hash of the new manifest. The 33 imported patches
remain intact.

Checks: application and reverse check of the patch on the real tree,
rerun of the preparer without reapplying, `git diff --check`, Bash syntax,
C test of the snippets added to both drivers (aliases, reasons, prefix
boundaries, preserved commands and NULL), kernel orchestration tests
with simulated make and dependency tests. No full kernel compiled,
no flash or reboot. Existing BOOT/AP and the device remain without this
change until the new artifact is built and installed.

### Real failure preserved after the redirection — 15/11/2026

The user confirmed that the patch worked. New real collection through TWRP, read-only
over ADB, preserved in `out/logs/boot-20261115-recovery-patch.qTUkeL/`
and pointed to by `out/logs/ultima-coleta.txt`. Last_kmsg is 2 MiB and now includes the
port's boot. Pstore is still empty; first_kmsg/sec_log are separate records
and were not used to attribute the failure to the system.

Sequence observed in last_kmsg:

- Lines 16678–16689: system/product/vendor/odm mounted as EROFS successfully.
- Line 17375: system_ext also mounts as EROFS; earlier ext4/f2fs attempts
  fail, but the EROFS alternative works, so they are not the fatal block.
- Lines 17376–17379: SetupSelinux opens the policy; the precompiled policy hash
  differs from system and init tries to recompile it.
- Line 17394: secilc cannot open `/system/etc/selinux/mapping/30.0.cil`.
- Lines 17395–17404: secilc exits with status 255, init reports `Unable to open
  SELinux policy`, calls InitFatalReboot(signal 6); the backtrace points to
  `SetupSelinux` → `InitAborter` → `InitFatalReboot`, before the framework.
- Line 18140: the kernel receives a reboot with the bootloader command. Lines 18156–18157:
  the patch prints `HyOS990: destino de reboot bootloader -> recovery` and
  `sec_reboot (0, recovery)`. This confirms the real redirection path.

The immediate cause of this attempt is the failure to compile/load the
SELinux policy because of a missing compatibility file. It is not evidence of
RescueParty, timeout or panic. Fixing that file may reveal other
policy incompatibilities; it must not be assumed that adding an empty file
or disabling enforcing will solve it. No SELinux patch was applied
in this collection. Main excerpts also preserved in `falha-selinux.txt`
and `redirecionamento-recovery.txt`, with SHA-256 of the raw records.

### Mapping selected by the VNDK property — 15/11/2026

Created `scripts/filter_cil.sh` and the module
`system/SELinux VNDK compatibility`, enabled on both targets. The filter reads
ro.vndk.version from the vendor build.prop/default.prop files, requires a single
numeric value and selects the corresponding CIL name in the Samsung base. `30` results
in `30.0.cil`; there is no version 30 hardcoded. If
vendor/etc/selinux/plat_sepolicy_vers.txt exists, it requires agreement with the version.
Absence, conflict, divergence or file not found cause an explicit error.

CIL expressions are tokenized with support for comments, strings, parentheses
and multiple lines. Supported: type, typeattribute, typeattributeset and
expandtypeattribute; unknown expressions stop processing instead of being
silently excluded. Selection uses symbols from the vendor CIL policies and,
when given, ODM; it also keeps auxiliary definitions used by the
selected expressions. It does not filter isolated lines nor cut expressions.
It includes plat_pub_versioned.cil in the vendor analysis so as not to discard references
that the compiler still receives. It does not remove needed references just
because the modern name does not literally appear in the vendor.

Real application to the y2slte port, through the patches stage: VNDK 30, SELinux version 30.0,
2 CIL policies analyzed, 2,197 input expressions and 2,194 kept.
Removed the unreferenced declarations apex_appsearch_data_file,
apex_scheduling_data_file and sysfs_block. Created
out/port/y2slte/fs/system/system/etc/selinux/mapping/30.0.cil, with fs_config and
contexts generated by the port; Samsung source untouched. Log in
out/analysis/selinux-vndk/aplicar-port.log. The module is available for y2s,
but the real port of that target was not modified in this application.

The full semantic compilation with secilc and the new boot were not run.
Restoring the mapping deals with the missing file seen in the log; other types, attributes
or incompatible rules may still block compilation. No empty mapping was created
nor was SELinux disabled. Redo images/package to bring the
file to the installer. Local test in tests/test_filter_cil.sh uses VNDK 31,
proving the dynamic selection, ODM and auxiliary references, multi-line
expressions, comments/strings, reapplication and refusal of errors without replacing
the previous result. No kernel compiled or flash performed in this delivery.

### New attempt stuck at the splash — 15/11/2026

Collection requested by the user in `out/logs/boot-20261115-splash.wlDpUx/`,
with the device already enumerated as recovery. Read-only ADB, without rebooting
or flashing partitions. Preserved last_kmsg (84,506 bytes), first_kmsg (2 MiB),
sec_log, reset_reason, dmesg, state/mounts and recovery logs; hashes of the
main records and the ultima-coleta.txt pointer updated.

Unlike the previous collection that showed SetupSelinux, this time
last_kmsg contains only the bootloader: pass through Download, cleanup of
DINFOM/RAMBASE and `sdn_init: magic mis-matched`, ending at Starting kernel.
First_kmsg and sec_log identify the TWRP 4.19.87 kernel; pstore empty.
Reset_reason RPON. Data is mounted, but there are no dropbox/tombstones/bootstat.
The port's record of this attempt was not recovered. It is not possible to attribute
the splash to the same earlier SELinux failure nor to state that the filter solved it.
No other boot was triggered, no patch applied and no new artifact built.

### Check of the error noted after the fix — 15/11/2026

The excerpt noted by the user (`Could not open .../mapping/30.0.cil`, secilc
255) belongs to the collection before the filter. An additional check read the
logical system partition of the device over ADB, without mounting, rebooting or flashing:
`out/analysis/selinux-vndk/verificacao/system-do-aparelho.img`. dump.erofs
extracted only the mapping and the platform policy from that image.

Confirmed the same SHA-256 of the mapping in three places: port tree,
generated system.img and installed partition:
`e95dc059d03f6618097a2aefdec3d9514b960d744e4b8b816fd5440529506d7c`.
The installed plat_sepolicy.cil policy also matches the port:
`8be91bf28cbefad3fc4bf556f5baa6de3d027a8cd86247b9317411b056b1e6df`.
Therefore, the previously missing file is present in the installed image; the old
error does not show the reason for the current splash. The last collection still did not
preserve logs of the port's boot.

To check references, secilc 3.9-1 was obtained through apt and extracted without
sudo into `out/tools/testes/secilc-apt/`; tool registered in the central
catalog, tests group, apt origin secilc. Not installed globally nor
used to produce policy for the firmware. Ubuntu's compiler rejects
the `functionfs_seclabel` capability of the Android policy, so its failure
is not evidence of a failure of the device's compiler.

An explicitly exploratory trial removed **only in an analysis copy**
the policycap functionfs_seclabel expression. With the filtered mapping and the CIL files of
system, system_ext, product, plat_pub_versioned and vendor, host secilc finished
with code 0, using -m -M true -G -N -c 31. This checks the combination of
references in that trial, but does not replace the original Android compilation
or a valid boot. The real policy, the image and the device were not changed;
the copy and the exploratory result were not packaged. Logs in
out/analysis/selinux-vndk/verificacao/secilc-host.log and secilc-exploratorio.log.
The new splash was not attributed to the capability, the mapping or SELinux without a log.

### Failures rebooting into fastboot — 19/11/2026

User request: check where the system reboots on failure and make those
reboots go to fastboot. In both kernel reboot drivers, the name
recognized for fastboot is `bootloader`: `sec_reboot()` writes
`SEC_RESET_REASON_BOOTLOADER` and `exynos_reboot()` writes `REBOOT_MODE_FASTBOOT`.
In the collection of 15/11 the device had already responded to `fastboot` in that mode.

| Path | Before | Now |
|---|---|---|
| Kernel, `sec_reboot`/`exynos_reboot` (patch `0013`) | `bootloader`/`fastboot`/`bl`/`fb` → recovery | → `bootloader` (fastboot), with or without reason |
| Kernel, `recovery,<reason>` | → recovery | → recovery (unchanged) |
| Kernel boot timer (300 s) | `kernel_restart("recovery")` | `kernel_restart("bootloader")` |
| RC `reboot_on_failure` (module, now `system/Failures to recovery`) | `reboot,recovery,<reason>` | `reboot,bootloader,<reason>` |
| RC `critical` | `target=recovery` | `target=bootloader` |
| HyperOS init fatal failure (`InitFatalReboot`) | `init_fatal_reboot_target=recovery` | `init_fatal_reboot_target=bootloader`, `init_fatal_panic=false` |

Unchanged: explicit `recovery` (TWRP, `adb reboot recovery`, BCB),
Download, upload, recovery-update and normal reboots.

**Reverted on 26/11/2026** (user decision): ExtremeKRNL patch `0023`, LineageOS kernel patch
`0011` and the module, renamed `system/Failures to recovery`, restore the "Before" column: every
failure, critical service, boot timer expiry and `bootloader`/`fastboot` request lands in recovery.
The test is now `tests/test_recovery_failures.sh`.

Paths that **remain outside** fastboot, not changed:

- `hypsys_system` (Xiaomi BootMonitor) requests `sys.powerctl=reboot,recovery` and
  `reboot,BootMonitor`. The first reaches the kernel as an explicit recovery, which cannot
  be distinguished from an intentional request; the second is a normal reboot with a reason.
- RescueParty (`RescuePartyXM`/`PackageWatchdogImpl`): `reboot("RescueParty")` is a
  normal reboot; escalation to reset goes through recovery via `RecoverySystem`.
- The init's `SecondStageBootMonitor` (only with `ro.debuggable=true` and
  `ro.boot.boot_timeout>0`) causes a sysrq panic, not a reboot with a destination.
- The Samsung ramdisk `/init` aborts (PID 1) and leads to a panic; panic, watchdog and
  autonomous bootloader decisions follow Samsung's behavior.
- RC files inside a compressed APEX are not reached by the module.

Checks: patch `0013` applied to the tree in use
(`out/kernel/extremekrnl-ksun-original`) by the preparer, without touching KernelSU-Next
(`a54e4fa`, unchanged); tests `test_kernel_reboot.sh` (final block of both
drivers compiled), `test_boot_timer.sh`, `test_fastboot_failures.sh` (now `test_recovery_failures.sh`),
`test_package.sh`, `test_kernel.sh`, `test_build.sh` and `test_dependencies.sh`
passed. **Not tested on the device.**
