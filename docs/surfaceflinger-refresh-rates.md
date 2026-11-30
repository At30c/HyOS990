# Refresh rate table and SurfaceFlinger failure

Investigation from 16/11/2026. Evidence in `out/analysis/surfaceflinger-frequencias/`; real boot
in `out/logs/apos-ueventd-20261116.vCOaXz/bootlog.txt`.

## Expected contract

SurfaceFlinger gets the mode identifiers from the Composer and queries the resolution, the VSYNC
period in nanoseconds, the DPI and the group. The refresh rate is derived as
`1,000,000,000 / period`; legacy DPI is reported in thousandths and converted by dividing by
1000. The active mode must belong to the list. The internal DisplayModeId is not necessarily
the HAL identifier.

Each physical mode can give rise to render rates, depending on divisors and frame rate override
support. Render rate and the panel's physical refresh rate are not the same quantity. It is not
an arbitrary list of Hz in build.prop.

RefreshRateSelector filters by the resolution and DPI of the default mode, by group when
allowGroupSwitching=false, by physical limits and by render limits. If it gets no candidates, it
retries relaxing the render range; a list that is still empty triggers the observed abort. The
numeric order of the modes is not the demonstrated cause, nor is there a requirement for exact
integer refresh rates.

Primary sources consulted (main, contract reference, not the exact Xiaomi source):

- [HWComposer.cpp](https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/services/surfaceflinger/DisplayHardware/HWComposer.cpp)
- [SurfaceFlinger.cpp](https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/services/surfaceflinger/SurfaceFlinger.cpp)
- [DisplayMode.h](https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/services/surfaceflinger/DisplayHardware/DisplayMode.h)
- [RefreshRateSelector.cpp](https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/services/surfaceflinger/Scheduler/RefreshRateSelector.cpp)

## Table announced by the Samsung HWC

Bootlog lines 3700–3709, before the failure:

| HAL IDs | Resolution | VSYNC periods (ns) | Approximate rates | Group |
|---|---|---|---|---|
| 0, 1 | 1440×3200 | 16666666, 20833333 | 60, 48 Hz | 1440 |
| 2–5 | 1080×2400 | 8333333, 10416666, 16666666, 20833333 | 120, 96, 60, 48 Hz | 1080 |
| 6–9 | 720×1600 | same four periods | 120, 96, 60, 48 Hz | 720 |

Raw DPI in group 1440: 530086/527792, equivalent to 530.086/527.792. The printed values are
consistent; they do not prove that the transport to the internal structure preserved every
field. Do not announce 120 Hz at 1440 based on this table, which only offers 48/60 at that
resolution.

## Difference found in the real Xiaomi binary

Analyzed `out/port/y2slte/fs/system_ext/lib64/libsurfaceflinger.so`, BuildId
`c770ee05540055aa5c0351b7f8818cd6`, the same as in the tombstone. Hashes saved in
SHA256SUMS-binarios. Do not rely only on the AOSP code to conclude about the filter.

The caller that builds the list uses a std::function whose vtable points, at address 0xcdbc98,
to the predicate at 0x4b7e34. In the predicate:

```asm
0x4b7ecc: ldr  w10, [x19, #48]  // candidate group: 32 bits
0x4b7ed0: ldrb w8,  [x8,  #48] // default group: only 8 bits
0x4b7ed4: cmp  w10, w8
0x4b7ed8: b.ne 0x4b7f3c
```

The explanatory comments above come from this investigation. This test runs when
allowGroupSwitching=false. On the mismatch branch, the path for a mode without a VRR
configuration returns false (0x4b7f3c–0x4b7f4c). The loadDisplayModes routine writes the group
as 32 bits at offset 48 (0x5165ac–0x5165b8).

Verifiable consequence: 1440 is not equal to (1440 & 255)=160. The other groups do not fit in a
byte either: 1080→56, 720→208. If the announced group reaches the default mode intact, even the
default mode itself is rejected on this non-VRR path. Resolution and DPI do not need to be wrong
for the list to end up empty. The log records default mode 0, group switching disabled and
physical/render ranges open from zero to FLT_MAX.

This is a concrete static incompatibility and a strong explanation for the abort; the
DisplayMode structure in memory at the moment of the failure was not captured and no test with a
fix was run, so do not declare the cause validated on the device.

Separately, libmisurfaceflinger interprets bits 24–25 of the groups as DDIC idle/auto/qsync
modes. The Samsung groups do not set those bits; the mere existence of these methods does not
prove they are responsible for the abort.

## Fix direction

Investigate preserving the 32-bit width in the framework group comparison, or adapting the
groups at the Composer boundary with a consistent per-resolution mapping. Do not collapse all
the groups or allow resolution switches indiscriminately. The first option targets the
divergence found without redefining the panel table. No patch applied in this investigation.

The 1440×3200 buffer allocation errors (-12) logged by the HWC remain separate: fixing the list
does not prove that gralloc/composition work. Audio also has an independent crash. No build,
reboot or flash in this delivery.

## Later adaptation in the AIDL Composer — 16/11/2026

At the user's request, a mapping was implemented in the existing module
modules/exynos990/graphics_aidl/src/composer3_contract.cpp. The display_config_groups.h helper
assigns groups 0..255 to keys (width, height, HWC group), sorted so they do not depend on the
enumeration order. A missing group uses its own per-resolution key. It does not just drop the
high bits, which would confuse different groups such as 0 and 256. The HAL IDs stay the
original ones.

A single cache serves both the AIDL DisplayConfiguration and the legacy attributes, and checks
group compatibility on seamless transitions. Resolution, period and DPI stay native. The second
query of the mode count is also validated before walking the IDs. Every published mode is
logged.

Real tests of the helper: ten Samsung modes, non-empty candidates for every default mode in the
8-bit group predicate, preservation of resolutions/IDs/periods, reversed order, 0/256 collision,
missing group, invalid period and too many groups. Bash syntax and the dependency catalog test
also passed; g++, already declared via apt, was added to the selection of the tests group.

The complete composer3_contract.cpp was compiled into an ARM64 object with NDK 29 and AIDL V5
interfaces generated locally. File and log in out/analysis/surfaceflinger-frequencias/compilacao.
No complete service was generated, the AIDL chain was not installed in the port and nothing was
tested on the device. The original crash still uses the HIDL Composer; this change only acts once
the adapted AIDL service is actually installed and selected by the framework.
