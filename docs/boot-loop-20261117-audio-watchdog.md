# Stuck bootanimation: `system_server` waiting for audio

## Result

The boot captured on 17/11/2026 went through partition mounting, SELinux, zygote, Package
Manager and creation of `system_server`. The bootanimation was also loaded and played. The
return to recovery logged at 96 seconds was requested manually by the user via ADB:

```text
adbd: adbd service requested 'reboot:recovery'
init: Received sys.powerctl='reboot,recovery' from /system/bin/reboot
```

So this record contains no automatic reboot. It contains a startup that stayed stuck until
the manual command.

## Main blocker

The ANR `/data/anr/anr_2026-11-17_20-23-00-598` reports:

```text
Subject: Blocked in handler on main thread (main) for 30s
Watchdog-Type: pre_watchdog
```

The main thread of `system_server` was inside `SystemServer.startOtherServices`, building
`AudioService`. The stack ends in:

```text
AudioService.<init>
AudioDeviceBroker.<init>
AudioManager.getDevicesStatic
AudioSystem.listAudioPorts
ServiceHandler::get<IAudioPolicyService>
```

The policy service does not become available because the built audio HAL keeps crashing
before `main`:

```text
CANNOT LINK EXECUTABLE "/vendor/bin/hw/android.hardware.audio.service"
cannot locate symbol android::BBinder::setTransactionCodeMap(...)
referenced by "/vendor/lib/libbinder_ndk.so"
```

The effective vendor mixes the ARM32 VNDK30 `libbinder.so`, SHA-256 `2efe176c...680adf`,
with the ARM32 HyperOS/Android 17 `libbinder_ndk.so`, SHA-256 `cf6af17c...c91cc1`. The second
requires `BBinder::setTransactionCodeMap`; the first does not export the symbol. The builder's
selector prioritizes the vendor, then the VNDK APEX and finally the system, allowing the two
different generations to be selected.

This is the immediate cause that blocks the next `SystemServer` phases, the exit of the
bootanimation and `sys.boot_completed=1`. The fix has not been applied yet. The
smallest-scope route to evaluate is making the imported service strictly HIDL 6.0, removing
the NDK Binder/AIDL initialization that is not needed for the HIDL core and effects. The
alternative of installing a modern `libbinder.so` globally in the vendor risks changing the
ABI of all Samsung blobs and must not be done without isolation and an audit of the dynamic
closure.

## `dex2oat64`

There was no `dex2oat64` process in this boot, but that did not cause the hang. The Package
Manager reached `boot_progress_pms_ready`; `UpdatePackagesIfNeeded` paused the watchdog for
dexopt and resumed 26 ms later. The already prepared ART cache could be reused. The later
hang is proven by the audio ANR stack.

## Parallel failures observed

These failures do not explain the main stack, but remain pending and must be handled once
`system_server` can move forward:

- `vendor.media.omx`: `SetTaskProfiles` missing in the `libutils` combination;
- DRM 1.0 and Widevine 1.3: `__libcpp_verbose_abort` missing in the `liblog`/`libc++`
  combination;
- Samsung Codec2: terminations by `SIGSYS`, seccomp compatibility pending;
- `slsi-geo-trans` and `iorapd`: repeated crashes before boot completed;
- QTI GNSS, OMX and Codec2: lazy interfaces requested, but not registered;
- TEE: failure to create `/data/vendor/tee/srt`, one missing TA and an isolated AVC on
  `mcRegistry`; they do not appear in the blocked `system_server` stack;
- watchdog AVCs when reading binderfs/debugfs and signaling keymaster hurt the auxiliary
  diagnosis, but the main ANR was saved in full.

There was no `FATAL EXCEPTION IN SYSTEM PROCESS`, `system_server` crash, kernel panic or
`sys.boot_completed=1` before the manual command.

## Evidence and limits

Files preserved in `out/diagnostics/boot-loop-pos-fstab-20261117.EnBPiR/`, including
`proc_last_kmsg`, pstore, a copy of the cache, bootlog, installed boot and both ANRs. The
SHA-256 of the installed boot matches the fixed kernel ZIP, confirming that the test did not
use the old `fstab` again.

This delivery is diagnosis and documentation only. No source, library, image, package,
partition or device state was changed.
