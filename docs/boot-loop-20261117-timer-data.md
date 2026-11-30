# Boot of 17/11/2026: timer and state of the data partition

## Origin of the evidence

The user manually generates a `logcat` on every boot with the command agreed during
debugging. For this attempt, the file has 27,799 lines and was correlated with the `dmesg`
preserved directly by the kernel in `cache`. The raw capture, without changing the device,
is in `out/diagnostics/boot-loop-data-timer-20261117.WQsZ1w/`.

## Reason for the reboot

The reboot in this attempt was explicitly requested by the kernel timer:

```text
[   60.427159] HyOS990 boot timer: prazo de 60 segundos vencido; recovery
```

There is no `FATAL EXCEPTION`, `system_server` crash, watchdog action, fatal signal or
`Abort message` in the logcat. There is also no `sys.boot_completed=1`. Right before the
deadline, `system_server` was still alive and ART was running optimizations with
`compilation-reason=first-boot`; several `dex2oat` calls exited with code zero and wrote to
`/data/dalvik-cache`.

So the timer was the mechanism of the observed reboot and interrupted a first boot still in
progress. This does not prove that the system would finish booting if given more time, since
independent failures described below remain. The kernel was not changed in this analysis.

## State of data

`fsck.f2fs` reported that no errors were found. The partition was mounted as F2FS read-write,
with free space, and received valid ART outputs. There is no evidence of corruption, lack of
space, block errors or a read-only mount of `/data` in this attempt.

The absence of `package_usage_policy.xml`, `access.abx` files, `.sdm` metadata and
`/data/adb/ksud` is compatible with a first boot, an optional feature or KernelSU not yet
installed; it does not show a filesystem failure.

Two SELinux incompatibilities related to data were confirmed:

- `vendor_init` cannot create `/data/misc/mcRegistry`;
- the collector started by `init` writes `dmesg-current.txt.tmp`, but cannot rename it under
  the generic type `system_data_file`.

There are also denials on user files and on `/data/mcd`, plus hundreds of denied reads of
vendor properties. They need to be handled per domain and type, without generic
permissions, but they did not unmount or block general writes to `/data` in this boot.

## Independent failures still present

The whole logcat was audited, not only the first error. Service restart loops caused by ABI
incompatibility remain:

| Service | Repetitions | Missing symbol |
|---|---:|---|
| `vendor.audio-hal` | 10 | `BBinder::setTransactionCodeMap` |
| `vendor.media.omx` | 7 | `SetTaskProfiles` |
| `slsi-geo-trans` | 7 | `SetTaskProfiles` |
| DRM 1.0 | 7 | `std::__1::__libcpp_verbose_abort` |
| Widevine DRM 1.3 | 7 | `std::__1::__libcpp_verbose_abort` |

The most requested missing interfaces were QTI GNSS AIDL (32 times), OMX HIDL (30) and Codec2
HIDL (30). `vaultkeeper` also entered a continuous failure communicating with the trusted
application. These problems are still real, but none of them brought down `system_server` in
this 60-second window.

### VaultKeeper and TEEGRIS

`VaultKeeper` did not show just an isolated message. The dmesg records 43 attempts by the TA
with `PlatformCallDriver: ERROR in driver open`, failure in `PaTzAuthenticateWithRules` and
return `0xffff8ab0`. The daemon reports `There is no VK ID`, exits four times with status 255
and is restarted by `init`. As a downstream effect, `cass` reports that VaultKeeper is not
running, exits and is restarted.

The observed order was:

1. `tzdaemon` starts and establishes a session with the Root TA;
2. the first run of `tzts_daemon` aborts when it cannot open the control TA
   `00000007-0007-0007-0707-070707070707`;
3. the second run loads four drivers and publishes `vendor.tzts_daemon=Ready`;
4. even after that readiness, the VaultKeeper TA cannot open the platform authentication
   driver.

The binaries `tzdaemon`, `tzts_daemon`, `vaultkeeperd` and `cass`, the TA used by VaultKeeper
and the whole `vendor/tee` tree of the port are identical by SHA-256 and inventory to the
stock SM-G986B extraction. So there is no evidence of a mixed or missing TEE blob in the
port. The denial when creating `/data/misc/mcRegistry` happens after the first VaultKeeper
failures and cannot be their initial cause.

The confirmed deviation from stock in that boot was the experimental module
`vendor/Ignorar esperas TEEGRIS` (since removed): it removed the waits for
`vendor.tzdaemon=Ready` and `vendor.tzts_daemon=Ready`, making `vendor.TEEGRIS.loaded` and
`/proc/iccc_ready` advance before actual readiness. That module was needed when `tzdaemon`
did not advance. After this analysis, it was replaced by `vendor/Restore TEEGRIS waits`,
which puts back and validates the stock order. This still does not guarantee a fix, since
the TA error already appeared after the `Ready` property.

The earlier fix of the brightness table was validated: the display was published,
`system_server` moved on and the `DisplayDeviceConfig` `IllegalStateException` did not
happen again. Values sent to the driver above the panel limit persist, logged as errors by
`panel-brt`, without a fatal Java exception in this attempt.

## Next isolated test

To distinguish first-boot slowness from a later blocker, the kernel's default deadline was
extended to 300 seconds, keeping confirmation exclusively on `sys.boot_completed=1`. Only
after this longer boot will it be possible to state which of the remaining failures prevents
`sys.boot_completed=1`. This analysis did not generate a kernel, images, package or flash.
