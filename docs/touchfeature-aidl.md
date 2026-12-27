# Xiaomi `vendor.xiaomi.hw.touchfeature` on the S20+ (reverse engineering, 25/11/2026)

Goal: a vendor HAL that serves the HyperOS touch interface natively and drives the Samsung
`sec_ts` touch controller, in place of the `HyosTouchPower` bridge in `services.jar`. It works on
both vendor bases (Samsung now, LineageOS after the migration of `docs/lineage-base.md`).

## How HyperOS reaches touch

- Donor HAL: `odm/bin/hw/vendor.xiaomi.hw.touchfeature-service` (`odm/etc/vintf/manifest/
  vendor.xiaomi.hw.touchfeature-service.xml`: AIDL `ITouchFeature/default`, no version = V1),
  NDK library `vendor/lib64/vendor.xiaomi.hw.touchfeature-V1-ndk.so`; it drives Xiaomi driver nodes
  (`/dev/xiaomi-touch`, `/sys/class/touch/...`) that the S20+ does not have.
- Only client in the system: `system_ext/framework/miui-framework.jar`, class `miui.util.ITouchFeature`
  (decompiled with the project apktool into `out/analysis/touchfeature/miui-framework/`). It looks
  up `vendor.xiaomi.hw.touchfeature.ITouchFeature/default` (AIDL) or the old HIDL
  `vendor.xiaomi.hw.touchfeature@1.0` / `vendor.xiaomi.hardware.touchfeature@1.0` and builds every
  transaction by hand (`Parcel` + `IBinder.transact`), so the AIDL hash/version is not checked.
- The framework compatibility matrix of the port (`system/etc/vintf/compatibility_matrix.device.xml`,
  from HyperOS) already lists the AIDL `vendor.xiaomi.hw.touchfeature` `ITouchFeature/default`.

## Reconstructed interface (AIDL V1)

Descriptor `vendor.xiaomi.hw.touchfeature.ITouchFeature`; codes from the `AIDL_V1_*` constants and
the parcel order of each call in `miui.util.ITouchFeature` (booleans travel as `int`):

```aidl
package vendor.xiaomi.hw.touchfeature;

interface ITouchFeature {
    int getModeCurValue(int touchId, int mode);                     // 1
    int getModeDefaultValue(int touchId, int mode);                 // 2
    int getModeMaxValue(int touchId, int mode);                     // 3
    int getModeMinValue(int touchId, int mode);                     // 4
    int[] getModeValues(int touchId, int mode);                     // 5 (client reads 4 ints)
    String getTouchEvent();                                         // 6
    boolean modeReset(int touchId, int mode);                       // 7
    boolean setModeLongValue(int touchId, int mode, int length, in int[] value); // 8 (setEdgeMode)
    boolean setModeValue(int touchId, int mode, int value);         // 9
    String getModeCurValueString(int touchId, int mode);            // 10
    String getModeWhiteList(int touchId, in int[] modes);           // 11
    void registerCallback(int touchId, ITouchFeatureCallback cb, String name);   // 12
    void unregisterCallback(int touchId, ITouchFeatureCallback cb, String name); // 13
    void setModePackageName(int touchId, int mode, String packageName);         // 14
}

interface ITouchFeatureCallback {   // vendor.xiaomi.hw.touchfeature.ITouchFeatureCallback
    int callback(int a, int b, int c, in int[] values, in String[] strings);    // 1
}
```

The NDK library of the donor exports the same 14 names (`getModeCurValue`, `getModeCurValueString`,
`getModeDefaultValue`, `getModeMaxValue`, `getModeMinValue`, `getModeValue`, `getModeWhiteList`,
`getTouchEvent`, `modeReset`, `registerCallback`, `setModeLongValue`, `setModePackageName`,
`setModeValue`, `unregisterCallback`). The exact parameter names of the callback are not known.

## Modes (constants of `miui.util.ITouchFeature`)

`touchId` 0 = primary, 1 = secondary. Main modes: `TOUCH_GAME_MODE` 0, `TOUCH_ACTIVE_MODE` 1,
`TOUCH_UP_THRESHOLD` 2, `TOUCH_TOLERANCE` 3, `TOUCH_WGH_MIN/MAX/STEP` 4/5/6, `TOUCH_EDGE_FILTER` 7,
`TOUCH_MODE_DIRECTION` 8, `TOUCH_DOUBLETAP_MODE` 0xe, `TOUCH_EDGE_MODE` 0xf, `TOUCH_DEBUG_LEVEL`
0x12, `TOUCH_STYLUS_MODE` 0x14, `TOUCH_PERFORMANCE_MODE` 0x15, `TOUCH_STYLUS_HOPPING_MODE` 0x16,
`TOUCH_PASSIVE_PEN_MODE` 0x17, `TOUCH_STYLUS_QUICK_NOTE_MODE` 0x18, `TOUCH_TP_EDGE_MODE` 0x19,
`TOUCH_STYLUS_SLEEP_STATE` 0x1d, `TOUCH_DISPLAY_ID_STATE` 0x1e, `TOUCH_STYLUS_GAMEMODE_ENABLE`
0x21, `TOUCH_SINGLETAP_MODE` 0x22, `TOUCH_STYLUS_PAINTAPP_ENABLE` 0x24, `TOUCH_STYLUS_HOVER_ENABLE`
0x27, `TOUCH_GLOVE_MODE` 0x28, `TOUCH_WATERCAM_MODE` 0x2f, `THP_ACTIVE_FLG` 0x404,
`TOUCH_APP_AREA_INFO` 0x449, `TOUCH_GAME_FREEFORM_INFO` 0x455, `THP_FORCE_H_Report_Rate` 0x45c,
`TOUCH_GAME_LIST_INFO` 0x45e, Game Turbo tool modes 0x2710–0x2716 and 0x2774–0x277e.

## Mapping to the Samsung controller

Commands accepted by `sec_ts_univ` (LineageOS kernel `drivers/input/touchscreen/sec_ts_univ/
sec_ts_fn.c`), written to `/sys/class/sec/tsp/cmd` and checked in `cmd_result`, as the LineageOS
`vendor.lineage.touch-service.samsung` does (`hardware/samsung` `aidl/touch`):

| Xiaomi mode | Samsung command |
|---|---|
| `TOUCH_DOUBLETAP_MODE` 0xe | `aot_enable,0/1` (plus the `/sys/class/sec/tsp/enabled` low-power handling of `HyosTouchPower`) |
| `TOUCH_SINGLETAP_MODE` 0x22 | `singletap_enable,0/1` |
| `TOUCH_GLOVE_MODE` 0x28 | `glove_mode,0/1` |
| `TOUCH_GAME_MODE` 0 | `set_game_mode,0/1` |
| `TOUCH_PERFORMANCE_MODE` 0x15, `THP_FORCE_H_Report_Rate` 0x45c | `set_scan_rate` (high polling rate) |
| `TOUCH_EDGE_MODE` 0xf, `TOUCH_TP_EDGE_MODE` 0x19, `TOUCH_MODE_DIRECTION` 8, `setModeLongValue` | `set_grip_data` / `dead_zone_enable` (format still to be decoded) |
| stylus, water camera, Game Turbo tool modes, THP | no S20+ equivalent: accept and keep the value |

## Requirements for the HAL

- AIDL NDK service registered as `vendor.xiaomi.hw.touchfeature.ITouchFeature/default` with VINTF
  stability (`AIBinder_markVintfStability`), otherwise the system client gets a vendor-stability
  binder and every transaction fails; vendor VINTF manifest fragment as in the donor.
- SELinux: its own domain with write access to the `sec_ts` sysfs nodes, a vendor service type
  for the instance and `find`/`call` for the clients (system_server, system apps); the donor vendor
  policy defines the Xiaomi types, the Samsung and LineageOS vendors do not.
- Built from our own source (the Xiaomi service is proprietary and drives other hardware).

## Implementation (27/11/2026, not tested on the device yet)

- Source: `modules/exynos990/touchfeature/touchfeature_service.cpp` (own code, GPL-3.0-or-later),
  raw `libbinder_ndk` service (no generated AIDL code: the client builds the parcels by hand),
  registered as `vendor.xiaomi.hw.touchfeature.ITouchFeature/default` with VINTF stability.
- Module `port/vendor/Xiaomi touch feature` (890, LineageOS vendor base only; Exynos 990 and, since 27/12/2026, Exynos 9611): builds the service
  with the catalog NDK against the LLNDK `libbinder_ndk`/`liblog` of the port system (symbols
  checked), init service `vendor.hyos-touchfeature` (user `system`, groups `system input`), VINTF
  fragment as in the donor, SELinux domain `hyos_touchfeature` (servicemanager add, find/binder for
  system_server and system/platform/priv apps, the sec_ts nodes with the LineageOS touch HAL
  access) and the service context. The policy compiled on the host as init does it.
- Driver mapping actually implemented: 0xe → `aot_enable`, 0x22 → `singletap_enable`, 0x28 →
  `glove_mode`, 0 (game) → `fix_active_mode` (this driver has no `set_game_mode` or
  `set_scan_rate`); the result is checked in `cmd_status`. Other modes, `setModeLongValue` (edge
  data), package names and callbacks are accepted and kept without driver effect.
  `getModeValues` returns {cur, default, max, min} (assumed order).
