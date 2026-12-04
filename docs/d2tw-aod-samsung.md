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
