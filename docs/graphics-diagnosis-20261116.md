# Diagnosis after fixing the ueventd path — 16/11/2026

Real capture in `out/logs/apos-ueventd-20261116.vCOaXz`, ADB transport 38: last_kmsg, CACHE,
tombstones, `/data/local/bootlog/bootlog.txt` and the HWC log. The Xiaomi bugreport also
copied is old; its access-denied message on the TEE must not be attributed to this new boot.

The new last_kmsg confirms that `/vendor/etc/ueventd.rc` is read. There is an error on one
sysfs line (277), but the file is found. The command vdc keymaster earlyBootEnded exits with
status 0 at 16.231 s: the previous blocker was overcome. The current tzdaemon logcat shows
communication with the root TA and ACSD Ready, plus errors about a missing DATA/TA directory;
it is not free of problems, but it does not just reproduce the earlier open error.

Boot reaches Zygote and the graphics services, at about 48 seconds, after ART/odrefresh
compilation work. Tombstone_01 identifies SurfaceFlinger with SIGABRT in
RefreshRateSelector::updateDisplayModes, during configureLocked/init:

```text
No matching frame rate modes for primary range even after ignoring the render range.
```

This shows a fatal failure when selecting the refresh mode of the main display, enough to
prevent normal composition. It does not yet show whether the cause is information from the
Samsung HWC, a Xiaomi library or the mode configuration; no arbitrary refresh rate change
was applied.

Tombstone_00 and _02 record audioserver SIGSEGV on a null pointer in AudioFlinger::onFirstRef.
Zygote also restarts in the interval; the audio errors and the service restart dependency
need to be correlated, without automatically attributing the whole failure to ART. The kernel
timer ends the test at 60.427 s. Since the advanced phases start near 48 s, the test allows
only about 12 s in that phase; this does not invalidate the explicit crashes, but does not
allow concluding that every first boot would have to finish within one minute.

Next focus: modes exposed by the HWC and compatibility with the Xiaomi SurfaceFlinger;
AudioFlinger initialization failure separately. No functional fix, running services in
recovery, build, reboot or flash in this capture.
