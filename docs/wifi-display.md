# Wi-Fi Display (HyperOS "Cast", Miracast source) on Exynos

HyperOS casts the screen through Qualcomm's stack: MiLink → `WifiDisplayController` →
`ExtendedRemoteDisplay` → `com.qualcomm.wfd.service` (`WFDSession`, `libwfdnative`) →
`/system_ext/bin/wfdservice64` (`libwfdservice`, `libwfdmmsrc_system`) → the vendor AIDL service
`vendor.qti.hardware.wifidisplaysession_aidl` V1. That vendor service (RTSP, encoder, MPEG-TS/RTP)
is Qualcomm-only and missing on the S20+. HyOS990 writes its own (issue #1).

## Pieces

| Piece | Where | What |
|---|---|---|
| Session service | `modules/exynos990/wfd/` | the four AIDL instances, RTSP source (`Rtsp.cpp`), MFC H.264 encoder (`MfcEncoder.cpp`), MPEG-TS over RTP (`TsRtp.cpp`), PCM receiver (`AudioInput.cpp`) |
| AIDL declarations | `modules/exynos990/wfd/aidl/` | reconstructed from the transaction codes and parcel layout of the nezha NDK library |
| Audio HAL module | `modules/exynos990/wfd/audio_hal/` | `audio.wfd.default.so`, module `wfd`: the `AUDIO_DEVICE_OUT_PROXY` output (`wfd_audio_policy_configuration.xml`) |
| Build | `scripts/wfd_build.sh`, `configs/wfd/CMakeLists.txt`, catalog group `wfd` | NDK r25c, AIDL 33, against the port vendor/system libraries |
| Vendor module | `platforms/exynos990/port/vendor/Wi-Fi Display source` | builds and installs the above; `hyos_wfd` SELinux domain; audio policy include |
| system_ext module | `platforms/exynos990/port/system_ext/Wi-Fi Display seccomp` | completes `wfdservice64.policy` with the arm64 calls; sets `vendor.wfdservice64=enable` after boot (a vendor rc runs setprop as vendor_init, denied for `vendor_wfd_service_prop`) |

## Contract with wfdservice64 (found on the device, 13/12/2026)

- Out vectors: `libwfdservice` reads element 1 (HIDL-era layout), so both elements are filled.
- Callbacks: `IWifiDisplaySessionCb.notify(clientData, name, params)`; `clientData` is the
  pointer given in `createSession`.
- `SessionStateChanged`: `[state, x, sessionId]`. `StreamControlCompleted`:
  `[sessionId, PLAY|PLAY_DONE|PAUSE|PAUSE_DONE|TEARDOWN]`.
- Video track: `notifyMediaTrackCreated(clientData, trackObj, WFD_TRACK_VIDEO)` → wfdservice64
  calls `IWifiDisplaySessionVideoTrack.createMediaTrack`; then `trackInfoUpdated(VideoInfo)` makes
  it create the capture surface and `trackStart` starts it. `MMStreamStarted` goes as event
  `MMEvent` with `[MMStreamStarted, w, h, hdcp]`; libwfdservice appends the surface.
- `VideoInfo` order: height, width, frame rate, min buffers, can skip, max skip ms, IDR ms,
  color format (1 = ARGB32), UBWC.
- `encode()`: one DMA-BUF fd (RGBA, stride 1920, 1920x1088x4 + 4096 bytes) and one int;
  `SampleInfo.long0` is the capture time (µs, CLOCK_MONOTONIC), `long1` the `WFDMediaBuffer` to
  hand back with `setFreeBuffer`.
- Audio: there is no PCM in the AIDL. wfdservice64 connects the audio policy device
  `AUDIO_DEVICE_OUT_PROXY` ("WFD proxy device") and Qualcomm's vendor service reads the audio HAL
  proxy port. Without a module declaring that device the connection fails
  (`APM::HwModule: could not find HW module for device WFD proxy device`).

## Video

- The RTSP source (port 7236) runs M1–M5, then answers SETUP/PLAY/PAUSE/TEARDOWN/
  `wfd_idr_request` and sends a keep-alive `GET_PARAMETER` every 25 s.
- Mode: every H.264 entry of the sink's `wfd_video_formats` is read; preference 1080p60, 1080p30,
  720p60, 720p30, 480p60, constrained high over constrained baseline, with the level the mode
  needs. The Windows "Wireless Display" receiver gets 1080p60 constrained high, level 4.2.
- M4 needs a non-zero native field and a `wfd_audio_codecs` line, or the Windows receiver answers
  400.
- Encoder: our own V4L2 client of the MFC (`/dev/video7`). Order: controls, `S_FMT` of the
  frames (RGBX8888, the resolution the driver checks) before the bitstream, `REQBUFS` DMABUF on
  both queues (MMAP is refused), bitstream buffers from ION (system heap, uncached), `STREAMON`.
  The MFC `poll` only reports the frame queue ("wait source buffer"), so both queues are
  dequeued without blocking. SPS/PPS are prepended to every IDR.
- Defaults: 12 Mbit/s, GOP 2 s. Test properties: `persist.vendor.hyos.wfd.bitrate`,
  `persist.vendor.hyos.wfd.max_fps` (30 or 60), `persist.vendor.hyos.wfd.high_profile` (0/1).
- Transport: MPEG-2 TS, PAT/PMT (program 1, PMT PID 0x100, PCR PID 0x1000, H.264 0x1011, LPCM
  0x1100), PES with PTS 100 ms ahead of the PCR, AUD before each access unit, 7 TS packets per
  RTP packet (payload type 33). The PCR comes from the send time; with the screen static (the
  capture only delivers frames on changes) PAT/PMT/PCR keep going every 100 ms, which stopped the
  sink's IDR requests every ~10 s.

## Audio (tested on the device, 14/12/2026)

- `audio.wfd.default.so` declares the module `wfd` with the `WFD Proxy Out` device
  (`AUDIO_DEVICE_OUT_PROXY`), 48 kHz stereo 16-bit. Its writes go to the session service over the
  abstract datagram socket `@hyos_wfd_audio` and are paced in real time.
- The service sends LPCM when the sink lists LPCM 48 kHz: private_stream_1 PES of 10 ms with the
  4-byte LPCM header and big-endian samples, as the AOSP wifi-display source packed it
  (frameworks/av `media/libstagefright/wifi-display`, Converter.cpp, Apache-2.0).
- The module only works from an image: it must be in `/vendor/lib64/hw` and the audio policy is
  read by audioserver, so the test kit cannot carry it.
- Turning the proxy on (found in libwfdservice, 14/12/2026): the service announces the audio track
  (`notifyMediaTrackCreated(WFD_TRACK_AUDIO)`) when LPCM was agreed; wfdservice64 creates its
  `WFD_Audio_track` (`createMediaTrack`), the service calls `start`, sends `MMEvent`
  `[AUDIO_STREAM, ENABLED]` and then `AudioEvent` `[AudioProxyOpened]`. Only the last one makes
  `WiFiDisplaySession::broadcastWifiDisplayAudioIntent(true)` connect the proxy device ("Calling Audio
  System Proxy enable"; it also needs the AV mode from `setAVMode` to be 1 or 3, the Windows
  receiver gives 3). `AudioProxyClosed` goes out at teardown. wfdservice64 uses 2 channels when the
  audio `trackInfoUpdated` gives none.
- Device test: the media output moves from the speaker to `AUDIO_DEVICE_OUT_PROXY`, the `wfd`
  module opens `wfd output`, connects to `@hyos_wfd_audio`, and the Windows receiver plays the
  sound. The service must run in `hyos_wfd`: from the root test domain (`ksu`) the module's
  `sendto` is denied.

## Test kit (development only)

`/data/local/tmp/hyos-wfd/wfdkit.sh` on the unit: stops the init wfdservice64, starts our service
and wfdservice64 in a private mount namespace with the completed seccomp policy bind-mounted, and
stops `com.qualcomm.wfd.service:wfd_service` so it binds again. `isdeclared_shim.c` (kit only)
lets wfdservice64 find our service without the VINTF fragment.

## Known

- The cast stops when Spotify opens: Spotify asks for the default media route on start, which
  makes the legacy MediaRouter disconnect the Wi-Fi display; the same happens on other phones.
- One Wi-Fi Direct link drop (13/12/2026 21:47) after a burst of IDR requests and a 313 KB IDR;
  cause not established. If it repeats, cap the IDR size.
- "WFD SMS Pixel Format Mismatch Error Detected" is logged by libwfdmmsrc every frame; the colors
  are right.

## Installing test images without fastbootd (14/12/2026)

OrangeFox's fastbootd has no boot control HAL: it reports no slots and reads metadata slot 0
(`vendor_a`... with the sizes of an older layout), so flashing there while the phone runs on `_b`
could write over extents `_b` uses. Instead, from OrangeFox (which maps the `_b` partitions and
leaves them unmounted): check the device-mapper table against `lpdump --slot=1`, write the
filesystem part of each image (the AVB footer is not needed: the fstab has no AVB flags and
vbmeta has verification off) with `dd`, zero the rest of the partition and compare the whole
partition with the expected SHA-256. The filesystem must fit the current partition: resizing
needs fastbootd or an OTA. `super` had only ~4 MB free; `odm_b-cow`, `product_b-cow` and
`mi_ext_b-cow` (1.6 GB) were left over with no update pending.

## Testing a new service binary on the device

Bind-mount the binary, labeled `hyos_wfd_exec`, over the vendor one, remount the bind `suid`
(on a `nosuid` mount init may not change domain: `nosuid_transition` denied) and restart the init
service, wfdservice64 (`vendor.wfdservice64` disable/enable) and
`com.qualcomm.wfd.service:wfd_service`. Gone at reboot.
