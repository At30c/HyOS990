# Property, bootanimation and ADB failure — 16/11/2026

## Initial failure

In the capture `out/diagnostics/boot-rapido-20261116.JKPr9l`, the SELinux policy was loaded,
but init failed at about 4.23 seconds with `Failed to initialize property area` and
`InitFatalReboot: signal 6`. The cause was a resulting policy that compiled, but with
incomplete bindings between property types, attributes and the Samsung mapping of the VNDK
version. The structural validation was extended as described in `docs/selinux-hyperos.md`.

## Next boot

The fixed package reached the bootanimation. The capture
`out/diagnostics/bootanimation-20261116.lOjcqE` shows:

- bootanimation started at about 18.93 seconds;
- adbd started at about 18.59 seconds;
- nine SIGABRT terminations of zygote between 20.25 and 59.23 seconds, with no useful
  tombstone because `crash_dump64` also failed;
- seven current tombstones of the audio service, aborting at
  `Could not register Audio Core API`;
- HyOS990 timer expiring at 60.46 seconds and calling `kernel_restart("recovery")`.

So the reboot in this test was caused by the timer, since `sys.boot_completed` never reached
1. The zygote and audio aborts remain independent blockers to investigate.

## Why ADB did not open

adbd started and published the FunctionFS descriptors. The effective USB configuration,
however, became `mtp,conn_gadget,adb`; the kernel logged `ffs_do_functionfs_bind -19` and the
UDC bind failed with `No such device`. The Samsung vendor `conn_gadget` depends on
`/system/bin/ss_conn_daemon2`, provided by the stock system and missing from the HyperOS
system. Without the descriptors of that function, the whole composite gadget was not
activated, ADB included.

The temporary debugging module initially tried to force only `adb` in `vendor/default.prop`,
keeping `ro.debuggable=1` and `ro.adb.secure=0`. The attempt was wrongly applied to
`system/vendor/default.prop`, since `props.txt` is relative to the module's partition. The
real vendor kept the Samsung value.

## Regression when generating only images/package

After reapplying `system/Temporary debugging`, the `images` and `package` stages were run
directly, skipping `apps`. Since the changed module comes before `system/BPF on kernel 4.19`,
the patches stage had to reapply the 17 modules and invalidated the built outputs. The
resulting port ended up without `com.android.tethering.apex` and without valid apps markers.

In the capture `out/diagnostics/boot-sem-animation-20261116.5EyjLD`, init started `bpfloader`
at 17.15 seconds. Without the APEX, the fallback definition in `netbpfload.rc` ran
`/system/bin/false`, exited with status 1 and triggered
`reboot_on_failure reboot,recovery,netbpfload-missing` at 17.17 seconds. This explains why
that package did not reach the bootanimation; it is not evidence against the USB change. The
capture also proves that redirecting failures to recovery worked.

Before new images, running `apps` is mandatory to reinstall the BPF APEX and the platform
signature. The repair sequence is:

```bash
./build.sh y2slte apps images package --fast
```

The command was not run in this analysis. Still pending: adding a lock to the builder that
rejects `images` when there are `compile.sh` modules without a valid apps state, instead of
allowing an incomplete image to be created silently.

## Second ADB attempt

The capture `out/diagnostics/adb-sem-conexao-20261116.iPRtLi` confirmed that adbd started,
opened `/dev/usb-ffs/adb/ep0` and published descriptors. However, the effective configuration
remained `mtp,conn_gadget,adb`; `ss_conn_daemon2_service` did not exist and the UDC repeated
`ffs_do_functionfs_bind -19`. Inspecting the port showed the new value in
`fs/system/vendor/default.prop`, while `fs/vendor/default.prop` was still `mtp,conn_gadget`.

The module was fixed in the sources: the invalid cross target was removed from `props.txt`
and it now installs `hyos-adb-debug.rc`. When `ro.persistent_properties.ready=true`, init sets
`persist.sys.usb.config=adb`, also overriding an old value already persisted in DATA before
the boot USB action. The fix has not been packaged nor tested on the device yet. The syntax
and the full synthetic port suite passed, including reapplication on both targets and the
absence of the accidental path in system/vendor.
