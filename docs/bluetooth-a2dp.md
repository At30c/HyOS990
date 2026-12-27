# Bluetooth A2DP audio on the S20+

AudioPolicy already loaded the A2DP output, but rejected the device. The Samsung
`audio.bluetooth.default.so` depended on `libsehbluetooth_audio_session.so`. The HyperOS
Bluetooth client has a path to the standard Android HIDL 2.1 provider.

The `bluetooth/` part of `vendor/LineageOS` (formerly `vendor/Bluetooth A2DP output`) installs five ARM32 ELFs from the
[Exynoobs LineageOS 19.1 ROM for y2s, from 23/03/2022](https://github.com/Exynoobs/OTA/releases/tag/y2s-20220323).
The module replaces `audio.bluetooth.default.so` with the AOSP PCM output, installs
`android.hardware.bluetooth.audio@2.1-impl.so` and includes the 2.0 and 2.1 interface
libraries and `libbluetooth_audio_session.so` from the same build. The HIDL 6.0 audio
service already tries to register this implementation. The new VINTF fragment declares
`@2.1::IBluetoothAudioProvidersFactory/default`.

The policy includes the Samsung Bluetooth output fragment once. The default context of the
factory is `hal_audio_hwservice` and the Bluetooth domain already belongs to
`hal_audio_client`. The SELinux policy stays as it was, including the rule associated with
the write AVC on the Qualcomm property.

(Historical: the Bluetooth part of `vendor/LineageOS` was deleted with the Samsung vendor base on
29/11/2026 and `scripts/bluetooth_sources.sh` on 07/12/2026, after it broke `./build.sh deps` on a
fresh machine.) `scripts/dependencies.sh install audio` and `install all` prepared the artifacts,
and `bash scripts/bluetooth_sources.sh prepare` could run on its own. The script checks the
SHA-256 of the ROM, rebuilds the vendor ext4 image under `out/tools/`, extracts five files
with `debugfs` and checks the hashes of the module manifest. The intermediate image is
discarded.

The isolated application was exercised twice on each target with the policies and manifests
of the ports and with the RC of the HIDL 6.0 HAL. The five hashes, the VINTF declaration,
the presence of a single XInclude and the symbols `HMI` and
`HIDL_FETCH_IBluetoothAudioProvidersFactory` were checked. The static comparison found the
strong symbols required by the five binaries in the ARM32 libraries of the port, VNDK 30
and the installed runtime. Loading in the process namespace still depends on the boot.

The build and dependency catalog tests passed. The general port test stops at the
temporary debugging assertion that expects `ro.debuggable=1`, while the debugging module
currently sets `ro.debuggable=0`.

The `y2slte` build started from base. After recompiling the Composer, the apps stage rejected
the previous signature of the patches. The resume from patches finished in
`out/logs/build/20261118T075216Z.iA2lHF.log`. Reading `out/images/y2slte/vendor.img`
confirmed the five hashes, the VINTF manifest and the policy include. SHA-256 of the image:
`7b3568f0b2159a0e0bcd130c19c404ba77fece9878842d62fae58dc6e96e6f89`.

On the device, validation must confirm the instance in `lshal`, the opening of the output in
`dumpsys media.audio_policy` and playback on the headphones.

## Drop 15 s after playback starts (20/11/2026)

Capture: `out/logs/bluetooth-20261120T062139/`. The connection and the stream work, but the
stack itself disconnects the headphones 15 s after each playback start:

```
06:20:58.198 StartRequest / btif_av_set_start_suspend_timer
06:20:58.236 BTA_AV_START_EVT status=0 / ack_stream_started: result=0
06:21:13.198 btif_av_start_suspend_timer_timeout -> BTIF_AV_DISCONNECT_REQ_EVT
```

In the HyperOS `libbluetooth_jni.so` (APEX `com.android.bt`),
`bluetooth::audio::a2dp::ack_stream_started` (`a2dp_encoding.cc:212`, @ `0x7f853c`) picks
the path by `GetHalTransport()`:

| Transport | Cancels the timer | Ack |
|---|---|---|
| 1 (HIDL, S20+ 2.1 provider) | **no** | HIDL |
| 2 (AIDL, Qualcomm) | yes | AIDL |

`end_session` and `ack_stream_suspended` cancel in both branches. The omission only affects
HIDL, which the donor does not use.

The module `system/Bluetooth APEX patches` (named `system/A2DP timer in HIDL HAL` until 27/12/2026; this part
only on the Exynos 990) rewrites 24 bytes of the HIDL branch to call
`btif_av_cancel_start_suspend_timer` (@ `0x6ba054`) before the HIDL ack, reusing the
`cmp w8, #2` of the AIDL branch. The pattern must appear exactly once; another HyperOS
version is rejected. The APEX is rebuilt without mounting and re-signed with the project
keys, as in the BPF module.

Validation on the device: play music for more than 15 s and check that
`btif_av_start_suspend_timer_timeout` is absent from logcat.

## 1 to 2 s dropouts every 30 s (20/11/2026)

With the timer fixed, the connection became stable, but the music cut out, more so with the
screen off. In the captures `out/logs/bt-cortes-183121/` and `out/logs/bt-tela-off-1940/`,
A2DP reads less data from the HAL than it needs (`ReadAudioData ... no data 10 ms`, a 23 ms
periodic task taking ~65 ms) and AudioFlinger logs `blocked in hal_stream_write for 126
msecs`. The Bluetooth output has a 10 ms buffer and the HAL queue holds ~40 ms.

The priorities were the AOSP default: `bt_a2dp_source_` and the audio HAL `writer` threads in
SCHED_FIFO. With the screen off, the dropouts came every ~30 s, and each one started together
with the kernel log collector:

| `hyos-cachelog` | First `no data` |
|---|---|
| 19:39:12.286 | 19:39:12.427 |
| 19:39:43.004 | 19:39:43.006 |
| 19:40:13.774 | 19:40:13.722 |

The collector copies 2 MiB of printk with `kmsg_dump_get_buffer` (`logbuf_lock` with
interrupts disabled), ten proc/pstore sources and writes with `fsync`. The kernel patch
`0014-coletor-periodico-so-ate-o-boot.patch` limits the periodic copies to the period before
boot confirmation; afterwards, copies only happen on request. Validation on the device is
pending: with the screen off, absence of `no data` every 30 s.

The Samsung fingerprint HAL (`bauth_FPBAuthService`) polls the sensor every 1 s with the
screen off. This does not coincide with the dropouts and was only recorded.

## aptX HD without Qualcomm split A2DP (27/12/2026)

The owner asked for aptX on the builds. Survey on the M21s (amethyst donor, `com.android.bt` APEX, MiuiBluetooth):

- The stack has the AOSP aptX and aptX HD software encoders (`a2dp_vendor_aptx_encoder.cc`,
  `a2dp_vendor_aptx_hd_encoder.cc`, `aptxbtenc`/`aptxhdbtenc` in `libbluetooth_jni.so`); no LDAC encoder
  (`a2dp_codec_config.cc: init: LDAC not supported, updated priority to -1`) and no aptX Adaptive without the
  Qualcomm controller.
- `codecConfigPriorities` in `dumpsys bluetooth_manager`: aptX 4001 (on), aptX HD -1, LDAC -1, aptX Adaptive -1,
  although `Bluetooth.apk` declares 5001, 6001 and 9001. `A2dpCodecConfig.assignCodecConfigPriorities()` reads the
  aptX HD and LDAC priorities only when `AdapterService.isSplitA2DPSourceAPTXHD()` / `isSplitA2DPSourceLDAC()` are
  true: `Vendor.updateSocFeatureSupport()` sets them from the Qualcomm controller feature bytes (split A2DP).

`system/Bluetooth APEX patches` (both platforms) replaces the `isSplitA2DPSourceAPTXHD()` call and its
`move-result` in that method with `const/4 v3, 0x1` and three nops (`aptxhd_patch.pl`: the method is found by
name in the dex tables, the call site must be unique). `classes.dex` is stored in the APK, so the file keeps its
size; the dex checksum and SHA-1 and the zip CRC-32 are updated, the APK signing block is left as is, and only the
changed 4 KiB blocks of the APK are written in the ext4 payload. Tested on the M21s with a bind mount of the
patched APK in the zygote mount namespace and a restart of `com.android.bluetooth`: aptX HD 5001 in dumpsys, and
the native codec init keeps it (it drops LDAC). Pending: a boot with the rebuilt APEX (PackageManager reads the
certificates of preinstalled APKs without re-verifying them) and a headset with aptX HD.
