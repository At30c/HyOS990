# Xiaomi IMiCharge on the Samsung battery driver

Date: 27/11/2026. State: built (ARM64, checked against the LLNDK), **not tested on the device**.

## Why

HyperOS asks `vendor.xiaomi.hardware.micharge.IMiCharge/default` (AIDL V2; HIDL `@1.0` as a
fallback) for battery data and for the battery protection of SecurityCenter. On 27/11/2026 every
call failed (`IMiCharge: MiCharge transact failed. java.util.NoSuchElementException`, `denied
{ find } ... default_android_service` from system_server, system_app and platform_app): no such
HAL on the S20+.

## Interface

`miui.util.IMiCharge` (miui-framework.jar) builds the parcels by hand. Codes from the donor
`vendor.xiaomi.hardware.micharge-V2-ndk.so` proxy (`mov w1, #code` before `AIBinder_transact`),
hash `f8886a701012d522ea9977256f52b3c47596963d`:

| Codes | Methods |
|---|---|
| 1–32 | String getters, in order: `getBatteryAuthentic`, `getBatteryCapacity`, `getBatteryChargeFull`, `getBatteryChargeType`, `getBatteryCycleCount`, `getBatteryIbat`, `getBatteryResistance`, `getBatterySoh`, `getBatteryTbat`, `getBatteryThermaLevel`, `getBatteryVbat`, `getBtTransferStartState`, `getCarChargingType`, `getChargingPowerMax`, `getCoolModeState`, `getFastChargeModeStatus`, `getInputSuspendState`, `getMiChargePath(String)` (18), `getNightChargingState`, `getPSValue`, `getPdApdoMax`, `getPdAuthentication`, `getQuickChargeType`, `getSBState`, `getSocDecimal`, `getSocDecimalRate`, `getTxAdapt`, `getUsbCurrent`, `getUsbVoltage`, `getWirelessChargingStatus`, `getWirelessFwStatus`, `getWirelessReverseStatus` |
| 33–38 | boolean: `isBatteryLifeFunctionSupported`, `isDPConnected`, `isFunctionSupported(String)`, `isUSB32`, `isWirelessChargingSupported`, `isWiressFwUpdateSupported` |
| 39–50 | int setters (0 = success for the client): `setBtState`, `setBtTransferStartState`, `setCoolModeState`, `setInputSuspendState`, `setMiChargePath(String, String)` (43), `setNightChargingState`, `setRxCr`, `setSBState`, `setSmCountReset`, `setUpdateWirelessFw`, `setWirelessChargingEnabled(boolean)` (49), `setWlsTxSpeed` |
| 51–56 | `get/setTypeCCommonInfo`, `get/setChargeCommonInfo`, `get/setBatteryCommonInfo` (String key) |

## Battery protection

SecurityCenter (`com.miui.powercenter.charge.protect.e`) writes the `smart_chg` key through
`setMiChargePath`: `(level << 16) | 0x11` turns the protection on (modes always, handle,
high_temp), `0x10` turns it off; `(level << 16) | 0x3` / `0x2` is the navigation variant. It only
offers the option when `persist.vendor.smartchg` has bit `0x10` (navigation: `0x2`). The HAL maps
it to the Samsung `batt_full_capacity` (the "Protect battery" limit of One UI, 0–100, handled by
`sec_bat_check_full_capacity`), clamped to 50–100; off writes 100. Other `smart_chg` functions
(outdoor `0x5`/`0x4`, low-battery fast `0x9`, low temperature `0x101`) are stored only.

## Other mappings

Battery readings from `/sys/class/power_supply/battery`: `capacity`, `temp`, `voltage_now`,
`current_now` (Samsung mA → µA), `battery_cycle`, `fg_asoc` (state of health), `charge_full`,
`charge_type` (quick charge type: Fast 1, Super Fast 2). Wireless reverse charging
(PowerShare): `wc_tx_en`. `getMiChargePath(key)` falls back to the battery attribute of the same
name; unknown keys return "" and setters for them are kept in memory. `charge_full_design` is
4500000 µAh (SM-G985F/G986B).

## Module

`port/vendor/Xiaomi charge HAL` (LineageOS base; Exynos 990 and, since 27/12/2026, Exynos 9611): `vendor.xiaomi.hardware.micharge-service.hyos990`,
rc, VINTF fragment (V2, the framework matrix accepts 1–2), the
`hyos_micharge` domain (servicemanager, the system_server/system_app/platform_app/priv_app
clients, read battery/thermal sysfs, write `batt_full_capacity` relabeled `sysfs_battery_writable`
and `wc_tx_en`).

## To check on the device

`logcat -s HyOS-MiCharge IMiCharge ChargeProtectionUtils`, SecurityCenter > Battery > battery
protection on/off and `cat /sys/class/power_supply/battery/batt_full_capacity`.

Not mapped: night/smart charging (`setNightChargingState`, no Samsung schedule; the state is
kept), wireless RX on/off, the Xiaomi battery data that the Samsung fuel gauge does not expose.

## Device test (27/11/2026)

The HAL registered and answered the HyperOS queries (no more `MiCharge transact failed`), but
the battery protection option did not show: `persist.vendor.smartchg=16` was in the vendor
build.prop, and `vendor_init` was denied `{ set }` because the HyperOS `system_ext` labels it
`exported_system_prop`. It now comes from `product/Xiaomi battery protection`. `batt_full_capacity`
reads 0 when no limit is set; the driver treats 0 and 100 alike (no limit).

With the option showing, switching it on only stored `smart_chg` (`setMiChargePath(smart_chg,
0x500011) kept`): the `AParcel_readString` allocator length includes the null terminator, so every
String key read by the HAL ended in `\0` and compared unequal. Fixed by dropping it after the read
(the DisplayFeature HAL had the same helper). Live after the fix: on → `batt_full_capacity` 80
(driver log `BATT_FULL_CAPACITY = 80`), off → 100. SecurityCenter CN offers only "always" at 80 %
(`0x50`); the HAL takes whatever level comes in the upper 16 bits (clamped 50–100). The stop at
80 % itself was not observed yet (battery at 24 %).

## Reverse wireless charging fix (28/11/2026)

The user reported that reverse wireless charging did not work. In HyperOS, "wireless charging"
in the Control Center tile (`MIUISystemUIPlugin` `MiuiWirelessPowerTile` and
`WirelessChargingUtil`) and in SecurityCenter (`com.miui.powercenter.wirelesscharge`) means the
**reverse (TX)** mode:
- the tile switches it with `setWirelessChargingEnabled(boolean)` (code 49);
- it reads it with `getWirelessChargingStatus()` (code 30), where `miui.util.IMiCharge` maps
  `"1"` to on and `"0"` to off;
- system_server (`MiuiBatteryServiceImpl`) uses the same calls to stop TX when a phone case is
  attached.

The HAL had code 49 as a no-op (it treated it as Qi RX) and returned `wireless/online` for
code 30, so the tile never switched anything. Both now use the Samsung `battery/wc_tx_en`, the
same node the LineageOS `powershare` HAL writes. The driver refuses TX while the phone itself
charges wirelessly. Built with the NDK without warnings. **Not tested on the device.**

To check: switch on the tile, then run `cat /sys/class/power_supply/battery/wc_tx_en` (expect
`1`) and `logcat -s HyOS-MiCharge` (expect `reverse wireless charging on`). The auto stop level
(`Settings.Global wireless_reverse_charging`, 30 % by default) is not mapped to the Samsung
`wc_tx_stop_capacity` yet.

## Wireless charging only where the phone has it (01/01/2027)

The M21s/F41 showed SecurityCenter's "Charging options" entry with the reverse wireless charging group,
and it has no coil. SecurityCenter asks `isWirelessChargingSupported` (code 37, through
`xh/c0.n0()`) and the battery page shows the entry when any of six checks is true
(`xh/u.E()`: that one, the wireless silence bit `0x80` of `persist.vendor.smartchg` and four
others); the HAL answered 1 on every device. `sec_battery` registers the `wireless` power supply
and `wc_tx_en` on Samsung phones without a coil too, so the HAL cannot tell from sysfs.

- `device.conf` key `WIRELESS_CHARGING=yes` (the S20+; `scripts/device.sh` accepts yes or empty,
  `docs/porting.md`). The module's `apply.sh` then adds `--wireless` to the init service.
- Without `--wireless`: code 37 returns 0, `isFunctionSupported("wireless_reverse")` 0, codes 30/32
  and the `reverse_chg_mode`/`wireless_reverse` keys "" and setting them (or code 49) fails. The
  HAL logs `registered (wireless charging: yes|no)`.
- `charge_full_design` now comes from the driver (`battery/charge_full_design`: 6000000 on the
  M21s) instead of the fixed 4500000 of the S20+; still to be read on the S20+.
- The M21s vendor leaves `battery/batt_full_capacity` `root:root 0664`, so the battery protection
  limit never reached the driver there (`open ... batt_full_capacity: Permission denied` in the HAL
  log; SELinux allowed it). The init file now `chown system system` the node `on boot`.

Tested live on the M21s (binary served from a tmpfs bound over the vendor path, service restarted;
the old binary compared the same way): with the old HAL the battery page lists "Opções de
carregamento" and that page shows only "Carregamento sem fios reverso"; with the new one the entry is
gone. After a live `chown`, opening SecurityCenter wrote `batt_full_capacity <- 100`. The smart
charging mode ("Carregamento inteligente") is SecurityCenter's own protection manager (high
temperature, night, long charge), which calls `smart_chg` only when one of them triggers. Not built;
the S20+ flag still to check after a build.
