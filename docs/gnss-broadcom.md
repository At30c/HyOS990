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
| 6 | Cleared, orbit data, lock files, reference cell fixed (below) | 2.6 s (the next sessions 1.96 s and 1.76 s) |

Signal at the window: top-4 average C/N0 about 30-34 dB-Hz, GPS, BeiDou and Galileo used in the fix, L5 too.

## Reference cell (fixed in a module)

The network assistance needs a reference cell, and the chip only ever got an all-zero one
(`proxy__agps_ril_set_ref_location: type(2), mcc(0), mnc(0), lac(0), cid(0)`): gpsd took its `SUPL` wake lock at
every start, dropped it within 0.3-3.4 s and opened no connection. The cause is the slot of the physical SIM, powered
down by `system/Physical SIM toggle`: the Samsung RIL keeps reporting a registered UMTS cell for it with MCC and MNC
000 (`GET_CELL_INFO_LIST [PHONE0]`, alpha `000000`, -113 dBm). `GnssLocationProvider.requestRefLocation` takes the
registered cells of every phone and prefers GSM, then UMTS, then LTE, so that cell won over the LTE cell of the eSIM.
The path itself takes LTE: the framework JNI accepts types 1, 2 and 4 for a HIDL HAL, the Samsung HAL copies the
reference unchanged into the legacy Broadcom library, and gpsd builds LTE and NR location IDs (its strings:
`GLSUPL_CELL_INFO_LTE`, `GLSUPL_CELL_INFO_NR`). The legacy library also has a Samsung path for LTE references
(`proxy_gps_set_seh_ref_location`, type 9), which only the Samsung framework used.

Fix: `getCidFromCellIdentity` returns -1 (its existing "no usable cell" value) for a cell without a valid country
(MCC missing or 000), so the registered LTE cell is used. Tested live (patched services.jar of the phone
bind-mounted, zygote restarted): the HAL got type 4 with the real MCC, MNC, CI, TAC and PCI, gpsd fetched its
assistance from the Broadcom server over HTTP (uid 1021 to `104.18.2.90:80`, the address of `gllto.glpals.com`), and
the first fix after `delete_aiding_data` took 2.6 s (run 6). No connection to `supl.google.com:7275` was needed.
Module `platforms/exynos990/port/system/GNSS reference cell from the active SIM` (after the signature and SehLights
patches of services.jar).

## Still open

- gpsd logs only to logcat (tag `gpsd`, debug level); `LogDirectory` and `LogEnabled="true"` in gps.xml did not
  start file logging.
- Check the three modules on the first build that carries them (orbit data downloaded at boot or on the hourly
  request, lock files 0660 after a Format Data, reference cell type 4).
- The same fake cell may reach other users of `getAllCellInfo` (for example `LocaleTracker` of phone 0).
