# Boot blocked waiting for TEEGRIS

Query from 15/11/2026, device in recovery; capture preserved in
`out/logs/diagnostico-splash-20261115.0SUGit/`. CACHE and last_kmsg were read, without
running vendor services, rebooting or flashing. The last_kmsg matches the one already
preserved in `out/logs/cache-confirmada-20261115.Ssh6Ap/last_kmsg-recovery`; the evidence
describes the same boot and does not validate a later test of 0010.

## Blocker identified

The last normal init action is `post-fs`, started at 10.946 s at
`/vendor/etc/init/init.exynos990.rc:374`. The corresponding block contains:

```text
start tz_service
start tz_msg_recv
wait_for_prop vendor.tzdaemon Ready
setprop vendor.TEEGRIS.loaded true
write /proc/iccc_ready 1
start tzts_service
wait_for_prop vendor.tzts_daemon Ready
```

The service `tz_service`, `/vendor/bin/tzdaemon`, starts at 10.947 s and exits with status 1
at 10.960 s. Init retries at about 15, 20, 25, 30, 35, 40, 45, 51 and 56 s, always with
status 1. The action queue does not progress to late-fs/post-fs-data in that interval, and
there is no readiness confirmation. The whole points to the blocker at
`wait_for_prop vendor.tzdaemon Ready`. There is no evidence that the second wait, for
tzts_daemon, was reached.

Confirming the reason tzdaemon exits requires its userspace error message; status 1 does not
distinguish a library dependency, TEE access, permission or missing configuration. Local
inspection shows that tzdaemon and tzts_daemon are 64-bit AArch64 ELFs, so do not attribute
this failure to support for running 32-bit drivers/binaries without other evidence.

## Consequences on the boot

The vendor fstab marks `/data` as `latemount`. The init sequence imports `post-fs` before
triggering `late-fs`, and the wait for the property blocks queue progression. This explains
the collector's ENODEV on `/data` at 33/60 s: the late mount was not reached in that boot
context. DATA mounted later in TWRP does not contradict this observation.

The screen stays on the splash while the sequence does not reach the following phases; in
these records no start of the graphics services was found that would justify attributing
the hang primarily to the GPU. The kernel timer expires at 60.425 s, calls recovery and
interrupts the test. That reboot is the consequence of the configured deadline, not the
initial event that blocked the queue.

There are other errors (missing opconfig with a 5 s wait, missing mafpc_write,
keydata/keyrefuge/prism/optics paths and SELinux denials). Some commands return and the queue
proceeds, so they do not replace the specific post-fs blocker identified.
system_aconfigd_platform_init also exits with status 6, but the queue records later actions;
it may need a separate fix, without being the wait that holds the boot at this point.

## Next investigation needed

Capture tzdaemon's stderr/logcat during boot or redirect its diagnosis to a preserved output,
and check TEEGRIS, the corresponding libraries/configurations and permissions. The wait was
not removed nor the Ready property forged: doing so would hide the real unavailability of the
TEE service. There is no functional fix in this delivery; analysis of local logs, RC and
fstab, without building, generating images, changing partitions or running the daemon in
recovery.

## Authorized test: move on without waiting for readiness

After the diagnosis, the user explicitly asked to remove the wait to test whether the boot
moves forward. Created the module `vendor/Ignorar esperas TEEGRIS` ("skip TEEGRIS waits",
priority 30, y2s/y2slte; since removed, see the end of this document), enabled by default for
this diagnosis. It replaces with comments only the commands
`wait_for_prop vendor.tzdaemon Ready` and `wait_for_prop vendor.tzts_daemon Ready` in the
vendor RCs, including both files init.exynos990.rc and teegris_v4.rc. It keeps services,
other waits and the pre-existing property lines, including vendor.TEEGRIS.loaded. That
pre-existing property is no longer conditioned on readiness; do not read it as proof of
working TEEGRIS in this test.

Applied to the LTE port. The synthetic test covers both targets, multiple RCs, comments,
unrelated rules, services and idempotent reapplication. No kernel build or new
images/package/flash. To include the already adapted vendor:

```bash
./build.sh y2slte images package
```

The test does not fix tzdaemon's status 1 exit, nor guarantee services that need the TEE.
The expected result is to check whether init reaches late-fs, mounts DATA and proceeds.
Validation depends on the next boot and its logs.

## New boot after removing the waits

Capture `out/logs/apos-teegris-20261115.0bDy9E`, ADB transport 37: it is a new record, with
progress beyond the previous post-fs. DATA was mounted successfully as F2FS at 11.282 s and
mount_all --late finished at 11.290 s. This confirms the effect of removing the waits; it does
not confirm working TEEGRIS.

The next blocker appears in post-fs-data: init synchronously runs
`/system/bin/vdc keymaster earlyBootEnded` at 11.315 s and logs that it is waiting for pid
6545. That exec does not finish before the 60 s timer. Right after, servicemanager reports
that `android.security.maintenance` was not found; attempts to start/trace the AIDL
interface fail because the service is not defined as lazy. keystore2 had been started at
10.911 s, so do not claim that its binary/RC is simply missing: it did not make the expected
interface available at that moment.

TZ_service keeps exiting with status 1 every five seconds; the dependency of
Keystore/Keymaster on the TEE is a consistent hypothesis, but the internal cause requires
logcat/diagnosis of the daemon and keystore2. No extra commands were removed nor service
availability forged in this analysis. SurfaceFlinger/bootanim have no recorded start in the
section examined.

The collector now finds DATA, but returns EACCES -13, as do CACHE/pstore in the late attempts.
This error is different from the previous ENODEV and will be handled separately from the
point where the boot stops. No new functional patch, build, images, reboot or flash in this
capture.

## Demonstrated cause of tzdaemon exiting

A Xiaomi report was found in
`/cache/mqsas/UnhealthyBootLog/bm_inc_1_20_y2s_OS4.0.5.0.XPACNXM_1577884788.zip`. Local copy
and extraction in `out/analysis/tzdaemon-20261115.AsKiWN/`. The logcat in the bugreport
repeats, for each daemon PID:

```text
tzdaemon: [Main] Can't open /dev/tzdev: Permission denied
tzdaemon: [Main] Exiting
```

It is not just a library or readiness hypothesis: the process gets to initialize its logger
and fails to open the TEE node. The service uses UID 1000. The Samsung rule is in
`/vendor/ueventd.rc:291`:

```text
/dev/tzdev              0666   system     system
```

However, the system ueventd imports `/vendor/etc/ueventd.rc`, which does not exist in the
port, and explicitly logs that error in last_kmsg at 4.314 s. It also does not find
`/odm/etc/ueventd.rc`. The Samsung configuration is at the legacy path, not imported by the
main file examined. So the expected permissions are not applied. In recovery the node is
root:root 0600 and device:s0; that observation is from TWRP and does not replace a stat of the
Android boot, but the access-denied message is from Android.

The incompatibility of the ueventd paths is demonstrated by RC and log. The lack of Unix
permission is enough to prevent UID system from opening a root:0600 node; SELinux may also
need checking after fixing the loading of the rules. The expected vendor context is
tz_user_device. Do not claim that all AVCs will be solved by the import alone, nor that the
whole boot will work afterwards.

Indicated fix: make `/vendor/etc/ueventd.rc` import the legacy file `/vendor/ueventd.rc`,
keeping the Samsung rules, and check the ODM equivalent. This is preferable to an isolated
chmod or running the daemon as root. In this investigation no functional patch was applied,
no device mode was changed, tzdaemon was not run, and there was no reboot or flash. The
experimental removal of the waits stays until a decision to restore them after fixing
readiness.

## Authorized copy of the original configuration

As explicitly requested, created the module `vendor/ueventd configuration` (priority 25,
y2s/y2slte) which copies `/vendor/ueventd.rc` in full to `/vendor/etc/ueventd.rc`, mode 0644,
keeping the original. It does not add stray rules nor change the modes defined by Samsung.
Applied to the LTE port; original extractions preserved. The TEEGRIS waits remain removed by
the previous experimental module, with no additional change in this delivery.

A local test checks both targets, identical copy, intact original, mode and reapplication; a
missing source fails. Loading by ueventd on the device and TEEGRIS readiness have not been
tested yet. To include the new vendor:

```bash
./build.sh y2slte images package
```

No kernel recompilation, new images/package or flash in this delivery.

## Restoration of the stock order on 17/11/2026

After `tzdaemon` started staying alive, the full log showed `tzts_daemon` publishing `Ready`,
but VaultKeeper still failing in the PA driver. By the user's decision, the module that
removed the waits was dropped and replaced by `vendor/Restore TEEGRIS waits`. The new module
restores and validates, in the RCs `init.exynos990.rc` and `teegris_v4.rc`, the stock
sequence: TZ service, TZ wait, `TEEGRIS.loaded`, `iccc_ready`, TZTS service and TZTS wait. The
idempotent synthetic test passed on both targets. This restores the order, but does not prove
that VaultKeeper will work on the device.
