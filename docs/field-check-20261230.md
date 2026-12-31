# Field check of 0.4.5 on the S20+ (30/12/2026)

The owner spent most of the day away from home with the S20+ (SM-G985F, 0.4.5, slot `_b`) and asked for a check
of everything. Read-only ADB collection at 22:05, 23 h after the 0.4.5 boot: batterystats (since the 05:53 charge
and the full history), sensorservice, location, telephony, connectivity and network stack, Wi-Fi, thermal,
memory, exit info, logcat (all buffers) and dmesg. No network names, addresses, positions or cell identities are
recorded here.

## Summary

- Stable: no tombstone since 25/12 (none on 0.4.5), no ANR on 30/12, no reboot in 23 h.
- Battery: 15 h 42 min on battery, 3 h 37 min of screen, about 3900 mAh. Mostly use: TikTok 910 mAh (2 h on
  screen), Spotify 553 mAh (7 h of music, 4 h of it with the screen off, over Bluetooth earbuds), 930 MB of
  mobile data. 38 % with the screen off in 12 h.
- GPS: 43 first fixes, mean 6.1 s (most 3 to 13 s), top-4 C/N0 mean 36 dB-Hz; fixes stayed fast during the data
  outage below (orbit data cached). The 29/12 fixes hold.
- Temperatures normal (big cores 42 °C, case 37.5 °C while charging). The 78 °C read first came right after a
  3 min face scan.
- eSIM on slot 2 loaded; the disabled physical SIM reads `NOT_READY`, as intended.

## Problems found in the ROM

1. **SecureElement app crashes at every boot; com.miui.tsmclient waits for it.** `com.android.se` crashed at
   23:03 and 23:04 on 29/12, right after the boot, with `BackgroundServiceStartNotAllowedException` in
   `SEApplication.onCreate` (it starts `SecureElementService` itself). The HyperOS app is persistent only when
   `android.hardware.se.omapi.uicc` is declared (`android:persistentWhenFeatureAvailable`); the LineageOS vendor
   declares only `android.hardware.se.omapi.ese` (Gemalto `secure_element_gto` HAL, `ISecureElement/eSE1`), the
   donor declares both. After two crashes the system stops starting it, so `secure_element` never exists and
   tsmclient (uid 1027, the Xiaomi NFC wallet) runs WorkManager jobs that never finish: each one timed out
   after 10 min and the next started ("Exempted app com.miui.tsmclient considered buggy"), 1 h 56 min of
   wakelock and 56 mAh on 30/12. Live test (owner's approval): `dumpsys deviceidle whitelist +com.android.se`
   and `am startservice` brought the service up (`secure_element` found); tsmclient made a burst of about 300
   OMAPI calls in one minute (the eSE refuses its basic channel, its applets are Chinese wallet ones) and its job
   then ended with `jobFinished` after 1 min 41 s. Fix: `port/system/Secure element background start` (a
   sysconfig `allow-in-power-save` entry for `com.android.se`). Removing tsmclient (China-only cards) also
   removes the burst: done on 31/12/2026 at the owner's request (`app/MITSMClient` in `port/product/Debloat`; hidden
   live for user 0 on the S20+: no crash, the NFC settings work, Google Pay stays the payment service).
2. **Network validation against Chinese servers.** NetworkMonitor probes `http(s)://connect.rom.miui.com/generate_204`
   (Alibaba Cloud, Singapore) and `https://www.baidu.com`, with `v.qq.com`, `m.baidu.com` and `www.aliyun.com` as
   fallbacks; the HTTPS probes took 1.4 to 2.3 s from Brazil on a good network. They come from the CN
   `product/overlay/NetworkStackOverlay.apk` (`com.android.networkstack.overlay.miui`, immutable; also in the
   amethyst donor); the `captive_portal_*` settings are empty and lose to the overlay anyway. Without its URL
   resources NetworkStack uses the AOSP Google ones. Fixed on 31/12/2026 by `port/product/AOSP network validation`
   (the overlay rebuilt without its `config_captive_portal_*` resources, `config_dhcp_client_hostname` kept); tested
   on the S20+ with a KernelSU test module: Wi-Fi and mobile data validated through
   `connectivitycheck.gstatic.com` (HTTP 178 and 310 ms) and `www.google.com` (HTTPS 659 and 535 ms).
3. **Face engine log flood.** During a scan the face HAL process wrote about 585 lines a second (mostly INFO from
   the Samsung `sec_fr_*` tags), so the 12 MB main buffer covered 2.6 min and logd used 22 min of CPU in 23 h; the
   SEC_FR trusted app also prints every invoke into the kernel log (`SW> sec_fr : TA_InvokeCommandEntryPoint`), so
   dmesg covered 38 s. This flood erased the logs of the data outage below. Live test (owner's approval):
   `setprop log.tag.<tag> W` for the five per-frame tags; the unlock was unchanged (1.8 s) and a 2.4 s scan left
   168 lines, mostly session setup. Fix: the five `log.tag.sec_fr_*=W` in the props of both face modules. Follow-up
   on 31/12/2026: the remaining per-frame line, `FaceServiceCallback` ("sendOnAcquired vendorCode=11", about every
   35 ms), is a tag of the Samsung `libFaceService` itself, not of our HAL, and became a sixth `log.tag` prop; the
   kernel side became patch `0036` of the LineageOS kernel series (the `sec_fr` lines of the TEEGRIS log
   forwarding rate limited to 40 every 5 s). Tested together on a one-boot test kernel (31/12/2026): six face
   unlocks, all authenticated in 0.6 to 1.4 s, about 170 lines each (session setup only), and 160 `sec_fr` lines
   in the kernel log with 1061 dropped.
4. Minor SELinux denials worth a look: `cameraserver` cannot find `vendor.perfservice` (31/12/2026: the lookup
   comes from the Xiaomi libgui extension, `getPerfService` for `notifyFrameSched`, not from a camera boost; the
   nezha policy does not allow it either, so it is now a `dontaudit` in `vendor/HyperOS performance HAL`),
   `hal_camera_default` (our camera service) is denied `sys_nice` (31/12/2026: allowed in `vendor/Xiaomi MIVI
   camera`; the service already had `capabilities SYS_NICE` in its rc, as rodin's `camerahalserver`),
   system_server's `miui.bg` reads a `max_freq` labeled `sysfs`; SurfaceFlinger and SystemUI cannot read
   `vendor_frc_prop` (frame rate conversion, absent here, harmless). 90 % of the 5115 denials in the window were
   TikTok touching CPU files (correctly refused).

## Not the ROM

- **64 min without internet (11:54 to 12:58)** on the slot 2 eSIM with great or good LTE signal: data stall
  (`TimeDuration=3866934`), validation INVALID every 15 to 45 s; it ended after the owner's actions
  (`RECOVERED_REASON_USER`), then again for 53 s at 12:59. The 16 radio power-offs of the day are airplane mode
  (reason 0, `airplane_mode_on` rewritten 32 times by the system), turned on by the owner (the longest 13:01 to
  16:29). Most likely the carrier's cell; the Chinese probes make such moments look worse but cannot be shown to
  have caused it (the logs were gone).
- **Wi-Fi authentication failures** at 17:20, 17:59, 20:22, 20:53 and 21:20: a saved WPA2 hotspot with a common
  default name, joined at different access points with the wrong password. Forgetting the saved network stops it.
- The Samsung accessory service crashed at 12:47:42 (NPE in its BLE reconnect) one second after airplane mode
  turned Bluetooth off: a bug in that app.
- TikTok was refused the camera at 17:16 because it lacks the camera permission.
- Spotify keeps the accelerometer and linear acceleration (gyroscope and fusion) on while playing.
- About 200 mobile connectivity events an hour with the screen on: AOSP's bandwidth estimator flips the downlink
  estimate between about 10 and 29 Mbps (`onBandwidthUpdated`) every 1 to 2 s, and each flip is a capabilities
  change; the Qualcomm `QtiDataNetwork` layer only passes it on.
- The camera service's sensor registrations (gyroscope, rotation, RGB IR) during the 3 min face scan were released
  when the camera closed: no leak.

## To look at later

- The Broadcom GNSS SPI thread (`spi14`) uses about 7 % of a core and `lhd` about 3 % with the GNSS engine off
  (`mStarted=false`); compare with the stock firmware.
- 252 apps killed for low memory on 30/12, about 56 GB swapped in and 59 GB out of zram in 23 h, 20 000 direct
  allocation stalls; memory pressure itself was low at the time of the collection.
