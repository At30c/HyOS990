# Samsung OMX and Codec2 compatibility

## Diagnosis

The full log `out/logs/logcat-boot.txt` has 281,403 lines and SHA-256
`5ee31b519165a5eeb54cf65f39f7fa8314500b76a3e7022c8ee583b13c038f85`. In it,
`samsung.software.media.c2@1.0-service` initializes the component store and is repeatedly
killed by `SIGSYS` after:

```text
libminijail: blocked syscall: mremap
init: Service 'samsung-software-media-c2-hal-1-0' ... received SIGSYS
```

The Samsung policy only allowed `mremap` with `arg3 == 3`. The service uses
`MREMAP_MAYMOVE`; that is why it never registers
`android.hardware.media.c2@1.0::IComponentStore/default`. The missing Codec2 interface
messages are a consequence of this termination, not another cause.

OMX is not crashing in this capture. Process PID 7181 registers `IOmx/default`,
`IOmxStore/default` and reports `IOmx HAL service created`. However, its RC asks for
`SystemServicePerformance` and `SystemServiceCapacityHigh`, names that do not exist in the
current catalogs, and init logs `Failed to find SystemServicePerformance task profile`. The
failure is not fatal, but the line never takes effect.

## Fix applied to the builder

The module `vendor/Samsung multimedia compatibility` now performs three changes besides
publishing `media_profiles_vendor.xml`:

1. replaces only `mremap: arg3 == 3` with `mremap: arg3 == 3 || arg3 == MREMAP_MAYMOVE` in
   the Samsung service policy. This is the condition used by the
   [current AOSP Codec2 ARM64 policy](https://android.googlesource.com/platform/frameworks/av/+/refs/heads/main/media/codec2/hal/services/seccomp_policy/android.hardware.media.c2-default-arm64.policy),
   whose origin is Apache-2.0;
2. compares the active HyperOS policy with the Samsung stock one and adds to the vendor
   extension only the Samsung calls still missing: `bind`, `getcpu`, `getcwd`, `getsockopt`,
   `inotify_add_watch`, `inotify_init1`, `inotify_rm_watch`, `sendmsg`, `shutdown`, `sysinfo`
   and `unlinkat`;
3. comments out the OMX `task_profiles` when the two requested profiles do not exist,
   keeping `ioprio rt 4`. No different profile is chosen by assumption.

The installer requires either the old form or the known fixed form for `mremap`, checks that
each OMX call exists exactly once in the union of the policies and rejects Samsung entries in
an unexpected format. This avoids generically allowing `mremap` and avoids copying the whole
Qualcomm policy of the HyperOS donor.

## Limits and validation

Static inspection does not prove that all Exynos codec paths will call these syscalls; they
were included because they are part of the stock policy of the same service and were missing
from the union used in the port. The test `tests/test_media_compat.sh` covers the fix,
reapplication, uniqueness and rejections. Final validation depends on the next boot and on
actually opening codecs.

No image or package was rebuilt during this change. The command for the user to integrate
the fix from a clean base is:

```bash
./build.sh y2slte --from base --to images --fast
```
