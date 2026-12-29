# GNSS on the Broadcom chip (S20+, 29/12/2026)

The owner: the GPS works badly. Measured on y2slte 0.4.4 (LineageOS 24.0 vendor, HyperOS nezha system).

## The stack

- Chip: Broadcom BCM4775 (`/data/vendor/gps/chip.info`: `Broadcom,BCM4775,545188`), L1 + L5, on SPI
  (`/dev/ttyBCM`, IRQ `ttyBCM`). The same chip hosts the Samsung sensor hub (SSP, the kernel's Broadcom sensor hub
  driver over the `bbd` bridge): `lhd` (`/vendor/etc/sensor/lhd.conf`) runs the hub, `gpsd`
  (`/vendor/etc/gnss/gps.xml`, started through `/vendor/bin/hw/gps.sh`, user gps, primary group system) the GNSS
  engine.
- HAL: `android.hardware.gnss@2.1-service.samsung` (HIDL 2.1, user system, groups system gps), which talks to gpsd
  through FIFOs and lock files in `/data/vendor/gps`. It implements `IGnssXtra` (orbit data injection).
- HyperOS framework: `GnssLocationProvider` with the Xiaomi layer ("MI GLP" in `dumpsys location`): it sets the SUPL
  server to `supl.google.com:7275` and sends `force_xtra_injection` about once an hour.

## CPU load blamed on the GPS

`kworker/u18:*-bcm477x_wq` plus `spi14` (about a quarter of a little core) and the sensors HAL thread
`HubConnection` (about 10 %) are sensor traffic through the chip, not GNSS: 203 interrupts per second on `ttyBCM`
with location off, while Spotify held the accelerometer (`OrientationEventListener`) and the linear acceleration
sensor (accelerometer and gyroscope fusion, gyroscope at 200 Hz). The load follows the apps that use motion sensors.

## Orbit data (fixed in a module)

No orbit data ever reached the chip: on Qualcomm phones XTRA is fetched by the Qualcomm vendor (izat), and the
framework's own PSDS downloader had no server in `/system/etc/gps_debug.conf` (all commented). gpsd's own LTO sync
(`HttpSyncLto` in gps.xml) never saved a file either, and in two 15-minute watches gpsd (uid 1021) opened no TCP
connection at all. The Broadcom server answers (`gllto.glpals.com/7day/v5/latest/lto2.dat`, 180915 bytes, renewed
daily). With `LONGTERM_PSDS_SERVER_1` set (live: gps_debug.conf bind-mounted for system_server, configuration
reloaded with a `CARRIER_CONFIG_CHANGED` broadcast to the system package, then `force_psds_injection`) the
framework downloaded it in 0.7 s and injected it; libgps logged `proxy__gps_xtra_inject_xtra_data: data
length(180915), waitingXtraInj(1)` (the HAL had been waiting for it) and gpsd stored `lto2.dat` and
`ltoStatus.txt`. Module `platforms/exynos990/port/system/GNSS orbit data from Broadcom`.

## Lock files (fixed in a module)

gpsd logged `FifoLock: open("/data/vendor/gps/.gps.interface.pipe.to_jni.lock") failed with 13(Permission
denied)` (and the same for `.flp.`) at every start: the HAL had created both files as system:system 0600 at the
first boot of the LineageOS base (29/11). Live fix: system:system 0660 (a first try with the gps group did not help,
gpsd's primary group is system); the errors stopped. Module `platforms/exynos990/port/vendor/GNSS lock files for
gpsd` creates them at post-fs-data.

## Time to first fix at a window

`delete_aiding_data` clears everything (ephemeris, almanac, time, position), so runs 2-5 are full cold starts and
noisier than a normal start, which keeps time and the last position; the view of the sky also changed between runs.

| Run | State | TTFF |
|---|---|---|
| 1 | No orbit data, almanac and time from earlier sessions | 100.7 s |
| 2 | Cleared, orbit data injected | 142.6 s |
| 3 | Cleared, orbit data, gpsd restarted | 222.3 s |
| 4 | Cleared, orbit data, gpsd restarted | 86.1 s |
| 5 | Cleared, orbit data, lock files fixed | about 54 s from the first engine start (the session after it: 2.0 s) |

Signal at the window: top-4 average C/N0 about 30-34 dB-Hz, GPS, BeiDou and Galileo used in the fix, L5 too.

## Still open

- SUPL never connects: gpsd takes its `SUPL` wake lock at every start and drops it within 0.3-3.4 s, and no TCP
  connection to `supl.google.com:7275` appeared. The first reference cell the HAL gets is all zeros
  (`proxy__agps_ril_set_ref_location: type(2), mcc(0), mnc(0), lac(0), cid(0)`), while telephony has the registered
  LTE cell of the eSIM (slot 2, the data and default subscription); later requests use a saved reference whose
  values are not logged.
- gpsd logs only to logcat (tag `gpsd`, debug level); `LogDirectory` and `LogEnabled="true"` in gps.xml did not
  start file logging.
- Check both modules on the first build that carries them (orbit data downloaded at boot or on the hourly request,
  lock files 0660 after a Format Data).
