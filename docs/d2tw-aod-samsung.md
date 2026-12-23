# Double tap and touch during AOD

The module that recompiles `services.jar` for SehLights also integrates `HyosTouchPower` into
`PowerManagerService`. The call uses the user of the current settings, the framework's AOD
state and `Settings.Secure.double_tap_to_wake`.

- Touch AOD uses `aod_enable,0/1` in `/sys/class/sec/tsp/cmd`, following
  `AODManagerService.updateAODTspState` from stock.
- D2TW sends `aot_enable,0/1` directly to `/sys/class/sec/tsp/cmd`. The `sec_ts/y79a` driver
  logs the command, sets the Sponge mode and emits `KEY_WAKEUP` when it receives the gesture.
  The `/sys/class/lcd/panel/aot` path from the first version was removed from the bridge.
  The log reports the command written, to distinguish the write from physical detection of
  the gesture.
- The visual DOZE mode still goes through the Composer and HWC2. The normal Power HAL call
  also remains available in the framework.

The bridge writes when the setting changes and retries failed operations on the next update.
Write errors are logged with the tag `HyosTouchPower`. The test on the device must confirm
the nodes, permissions, the physical effect of the commands and the DOZE → ON transitions. A
successful sysfs write alone does not confirm that the touch firmware accepted the command.

The isolated recompilation of the JAR and the integrity test with `unzip -tq` passed. The
image and the fixed boot still need to be validated.

## Low-power mode when the screen turns off (20/11/2026)

The test on the device showed `aot_enable,1` accepted by the driver (`aot_enable: on, 30`),
but, with the LCD off, `sec_ts` stayed in normal mode and reported regular touches. It only
enters low power when the input device is closed, through the node
`/sys/class/sec/tsp/enabled`. On stock, the `sysinput` HAL writes `1` (off or LPM) and `2`
(on) on every screen change. `0` is rejected with `EINVAL`.

With `echo 1` and the screen in doze, the driver logged `sec_ts_set_lowpowermode: ENTER(30)`.
The double tap generated `sec_ts_read_event: AOT` and `KEY_WAKEUP` DOWN/UP, and the screen
woke up. The bridge gained `HyosTouchPower.tela(I)`, called in
`PowerManagerService.updateGlobalWakefulnessLocked` with the new global state: awake and
dreaming write `2`; asleep and doze write `1`. The write happens with the
PowerManagerService lock held (about 65 ms when entering LPM) and only when the value
changes. The vendor policy allows `sysfs_ss_writable` for `system_server_30_0`. Without D2TW
and without AOD, `1` turns touch off completely, as on stock. Pending: validate repeatedly on
the device after the new system.

## Low-power sensitivity (20/11/2026)

D2TW only worked sometimes. In the live monitor (`out/logs/d2tw-mon-2012/`), in the failed
attempts `sec_ts` entered low power normally (`ENTER(20)`, `lp:(20)`, `aot:1`), but the chip
generated no interrupt at all until woken by the power key. In the ones that worked,
`sec_ts_read_event: AOT` appeared followed by `KEY_WAKEUP`. There was no chip reset, I²C
error or AP suspend. The order between the touch and the panel turning off was the same in
both cases.

With `set_low_power_sensitivity,1` sent live to `sec_ts`, the result went from about 3 in 9
to 10 in 12 (4/5 without cable and 6/6 with cable). The `HyosTouchPower` bridge now sends this
command on every screen-off, before writing `1` to `enabled`. The driver does not reapply
`lp_sensitivity` after a chip reset. Validation with the new image is pending.

## Intermittent loss on the LineageOS kernel (03/12/2026)

Report: D2TW "stopped out of nowhere". Live checks (screen off, Dozing): `sec_ts` entered low power
(`ENTER(30)`, Sponge `0x30` = double tap + press, `lpm:1 aot:1`) but no interrupt came with the taps
(the IRQ counter in `/proc/interrupts` did not move) and the reader press did nothing either, while
`get_lp_dump` listed the taps (pairs `0088`/`0080` with coordinates) and only one recognized gesture
(`3303…`) per boot. Ruled out one by one: the wet flag (disabled over I2C, register `0x30` without
`SETFUNC_WET`; it also works with `wet:1`), the USB cable/charger, FOD (`fod_enable,0`), the touch
firmware (IC = bin, `SE23770128`), the kexec boot (same with the plain boot from S-Boot) and a full
battery disconnect. It came back later in the same boot, right after a
`set_low_power_sensitivity,1` from the bridge preceded a low power entry (`AOT` event, screen woke).

Cause: the Y79A firmware loses the low power sensitivity on a chip reset and uses it only when it
enters low power; `HyosTouchPower` sends it only on the global wakefulness changes it sees, and
the logcat showed long stretches of screen on/off with low power entries and no bridge call. A send
made while already in low power (the manual test) does not apply.

Fixes (in 0.2.7; the owner confirmed double tap to wake working on 04/12/2026 with the 0.2.8 test
build, kernel with `0025`):
- LineageOS kernel patch `0025`: `ts->lp_sensitivity` defaults to 1 at probe and
  `sec_ts_set_lowpowermode()` writes it before every entry;
- `HyosTouchPower`: the write to `/sys/class/sec/tsp/enabled` (ExtremeKRNL node, absent on the
  LineageOS kernel, EACCES on every wakefulness change) is removed; the LineageOS power HAL already
  writes `/sys/class/sec/tsp/input/enabled`.

## Intermittent loss again, with `0025` (13/12/2026, y2slte, 0.2.9)

Report: double tap to wake "dies after a while unused, comes and goes; a reboot does not bring it
back". The reader press with the screen off fails at the same times.

Driver state during the failures was clean: `lp:(30)`, `aot:1`, sensitivity written on every entry
(`0025` active), no reset, communication error or mode change failure. The taps reach the chip
(`get_lp_dump` lists press/release pairs with coordinates), but the firmware recognizes no gesture
and raises no interrupt. None of these brought it back: `aot_enable,1` in low power, a low power
exit and re-entry, the sensitivity in normal mode, `aot_enable` 0/1, `fod_enable,0`, replaying the
fingerprint HAL commands (`fod_enable,1,1,0`, `set_fod_rect`, `set_temperature,1`) or a chip
power cycle (`module_off_master`/`module_on_master`; one gesture right after, then failures again).
The bridge's sec_cmd queue was not jammed.

A passive monitor (`dmesg -w`, filtered logcat, IRQ count every minute, `get_lp_dump` on every low
power exit; read-only) ran for ~15 h of normal use. Findings:
- LP dump coordinate entries (10 bytes, five little-endian words): `data0` low nibble 8 = press,
  0 = release, 1 = recognized gesture, 2 = low power entry (with UTC), 3 = exit; x = `data1 >> 4`,
  y = `data2 >> 4`.
- Every press whose `data4` low byte was `04` was ignored; every recognized gesture came from
  presses with `00`. From 06:52 to 13:46 (about 55 sessions, discharging, chip charger mode 0)
  almost all presses were `00` and every tapped session woke. The failing sessions (04:59-05:43,
  19:17, 19:30) had only `04` presses, and the chip was in charger mode (`TSP CHARGER MODE:1`,
  status `1d 6e`) with the USB cable to the PC.
- Not absolute: some gestures were recognized in charger mode (minutes after a plug-in, and once at
  19:38), and scattered `04` presses happen on battery too.
- Sessions without taps (13:46-18:47, on the charger) show `irq=0` and are not failures.

Working hypothesis (not confirmed): the Y79A firmware flags touches as invalid (`04`, probably
noise) under charger noise and does not count them for the double tap. The driver never tells the
chip about a wired charger (`charger=0x0`; it has no VBUS notifier, only `set_wirelesscharger_mode`);
the firmware detects it itself. This contradicts the 03/12 entry above, which ruled out the cable
with too few samples.

Controlled test the same evening (19:49, cable to the PC, chip still in charger mode since 19:13):
double tap woke the screen, presses `00`. So charger mode alone does not cause the `04` flag; the
charger hypothesis is weakened. What makes the firmware flag a press `04` is still unknown
(candidates: moisture on the finger or screen, as the firmware's wet detection; noise only in some
conditions). The monitor keeps running; next failures should be noted with their conditions.

Firmware look (static, same evening): the chip runs `firmware/tsp_sec/y79a_y2.bin` of the
LineageOS kernel tree (header version `2377 0128`, the same as the chip). It is a container
(`TFIS`) with three `TFCS` blocks: Cortex-M Thumb code loaded at `0x2000` (178 KB, vector table at
its start), a 17.5 KB `TFPS` parameter table at `0x31000` (no code) and a 720-byte block at
`0x3fc00`. It disassembles with the LineageOS Clang's `llvm-objdump` (raw block wrapped with
`llvm-objcopy -I binary`). 416 of its 3348 calls go to `0x80xxxx`, a mask ROM inside the chip that
the file does not contain; the LP dump writer and the gesture code were not found in the flash
code (no 10-byte ring indexing, no `0xF4`/`0x3A6` constants), so they are probably in that ROM and
the meaning of `04` cannot be read statically from this file.

## Double tap over the always-on display (21/12/2026)

Report on the Galaxy M21s: double tap to wake worked with the screen off but not with the HyperOS AOD
showing; the S20+ has the same chain. Both LineageOS vendors use the libperfmgr power HAL, whose
`powerhint.json` writes `/sys/class/sec/tsp/input/enabled` = 1 on the `INTERACTIVE` hint and 0
otherwise, and `aot_enable,1` on the `DOUBLE_TAP_TO_WAKE` mode (sent by PowerManagerService at start).
A closed touchscreen with `aot_enable,1` sits in low power and reports a double tap as `KEY_WAKEUP`
(Melfas `mss100` on the M21s, `sec_ts` on the S20+).

Live check on the M21s (polling `enabled` and the wakefulness): after power off, `Dozing` with
`enabled=0`, and when the AOD switched the display to `DOZE` (~0.4 s later) `enabled` went back to 1 while
still `Dozing`, so the touchscreen was in normal mode and a double tap was two plain taps. With the
default `config_powerDecoupleInteractiveModeFromDisplay=false`, PowerManagerService sends `INTERACTIVE`
from the display state, and `DOZE` counts as not inactive.

Fix: `port/product/Touch low power during AOD`, a static RRO for `android` with
`config_powerDecoupleInteractiveModeFromDisplay=true`; the `INTERACTIVE` hint then follows the
wakefulness (`Dozing` = not interactive). Tested on the M21s with the same resource in a bind-mounted
DevicesAndroidOverlay and a framework restart: `Dozing` kept `enabled=0` over the AOD, and the owner
confirmed double tap wakes from the AOD. Not tested on the S20+. On the M21s the switch in HyperOS
settings does not reach the driver yet (no `ITouchFeature` HAL there; `aot_enable` comes only from the
AOSP `double_tap_to_wake` mode).

Testing notes (21/12/2026): a `cmd overlay fabricate` overlay made from the shell only takes value types 16–31 (no
dimensions) and is dropped when the framework restarts, so resource tests used the rebuilt product overlay
(DevicesAndroidOverlay) bind-mounted over the original and a framework restart. The libperfmgr power HAL runs as root with the
system group; its single `dac_override` denial at boot is an early write before the sysfs nodes get their owners, and the later
writes to `/sys/class/sec/tsp/input/enabled` and `cmd` work.

## The S20+ kept the bool false (22/12/2026)

Reported on the S20+ (0.4.0): double tap still did not wake over the AOD. `HyosTouchAodOverlay` was installed and enabled,
but `cmd overlay lookup android android:bool/config_powerDecoupleInteractiveModeFromDisplay` answered `false`. Three static
overlays set that bool: the LineageOS vendor's `FrameworkResOverlayCommon` (`/vendor/overlay`, priority 100, true), the nezha
`FrameworksResCommon_Sys` (`android.overlay.common`, `/product/overlay`, priority 100, **false**) and ours (`/product/overlay`,
priority 10, true). In one partition the higher priority wins, and product wins over vendor, so nezha's false won; the
M21s donor's overlay does not set it, which is why the M21s worked. `cmd overlay set-priority` does nothing on a static
overlay. Fix: our overlay at priority 999. Confirmed the same night on the S20+ (0.4.0): the fixed APK (priority 999, same certificate) bound over the image copy by a temporary KernelSU module (`/data/adb/modules/hyos_touchaod_test`, post-fs-data bind mount), the bool resolved true after a reboot and double tap woke the phone over the AOD (owner). Remove the module once an image with the fix is installed.
