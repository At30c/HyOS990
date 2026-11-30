# Debloat and audio analysis

The module `product/Debloat` removes `priv-app/MIUIFindDeviceCN` on the `y2s` and `y2slte`
targets. The port keeps the module that skips the Find Device step in Provision. The plans
of both targets passed. Boot with the app missing still needs to be tested.

In the capture `out/diagnostics/bateria-20261118/0.txt`, at 21:00:21.816,
`A2dpSuspended=false` enters the Samsung primary HAL. In the next millisecond, the
HwServiceManager looks up `IExynosA2DPOffload/default` and init fails to start the
interface. At 21:00:27.842, the watchdog aborts audioserver. The tombstone links the timeout
to thread 15348 and to the same time as the call. Three tombstones could be correlated by
the exact time and the thread. The stock audio binary references the Samsung interface and
the ARM32 implementation exports its factory. The interface list of the built service does
not include this offload. The Samsung VINTF still declares the interface. The point to
validate is to publish this instance or to avoid the offload path when using PCM output.

The 120 control failures recorded by libc are:

| Interface | `interface_start` | `interface_trace` |
|---|---:|---:|
| Qualcomm GNSS AIDL | 32 | 6 |
| Virtual AIDL Fingerprint HAL | 32 | 7 |
| Exynos A2DP Offload HIDL 3.0 | 27 | 0 |
| SoundTrigger HIDL 2.0 | 8 | 0 |
| Bluetooth Audio HIDL 2.1 | 8 | 0 |

For Bluetooth HIDL 2.1, the log confirms a new registration after the HAL restart. The other
libc messages include denied reads of debug and diagnostic properties, heapprofd warnings,
process dumps and a FORTIFY on a destroyed mutex in the audio HAL right after an audioserver
restart. The cause of this FORTIFY has not been confirmed yet.

The device confirms the Exynos 3.0 interface in the vendor manifest. `lshal` finds the ARM32
and ARM64 passthrough binaries, with no published instance. The stock service references the
Samsung-specific interface. The built service registers only the AOSP offload variant. The
vendor CIL already allows `add` and `find` for `hal_audio_default` on the type
`hal_vendor_a2dpoffload_hwservice`.

The patch `0004-register-exynos-offload.patch` adds the Samsung offload as an optional HIDL
family of the service. The service also tries to register the default Bluetooth provider in
a separate family. The ARM32 build, the Binder test and the isolated installation passed.
All direct ELF dependencies and strong symbols of the ARM32 Samsung implementation were
found in the vendor, VNDK 30 and Bionic. Boot still needs to confirm the registration and
the completion of `A2dpSuspended=false`.

`system/Remove Qualcomm HALs from VINTF` removes 204 `<hal>` blocks named `vendor.qti.*` or
`vendor.qualcomm.*` from the System of the current base. The final XML passed `xmllint`, and
reapplying left the content unchanged. `ILocAidlGnss` was in the matrix, and explicit client
calls may still happen. The virtual fingerprint instance belongs to the AOSP namespace and
was not identified in the port VINTF.

The AVC audit found 837 UniPerf lookups by audioserver, 314 Perf2 lookups by system_server
and 8970 MTService AIDL lookups by `platform_app_36`. The same app class also looks up
MTService HIDL. The audio HAL has read denials on `persist_debug_prop` and `default_prop`.
There are also denials on log reads by `hyos-cachelog`, and on battery information by
`system_suspend`. No AVC in the capture identifies the Exynos A2DP instance as the target.
