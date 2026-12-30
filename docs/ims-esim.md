# IMS (VoLTE/VoWiFi) and eSIM: HyperOS 17 × S20+

Study of 14/11/2026, done on the images extracted in `out/extract/`
(HyperOS nezha OS4.0.5.0.XPACNXM and Samsung G986BXXSNHYB1). The generated lists
are in `out/analysis/ims/`. **Nothing was integrated into the build nor tested on the
device**: the port assembly stage does not exist yet. The analysis of the LPA from the
global ROM (nezha OS3.0.337.0.XPAMIXM) was added on the same day.

## Summary

| Item | Feasible? | Reason |
|---|---|---|
| Xiaomi (Qualcomm) IMS on the S20+ | **No** | Depends on the `vendor.qti.hardware.radio.ims` HALs and on the Qualcomm modem; the S20+ vendor is Exynos/Shannon and does not have them. |
| Samsung IMS on HyperOS | **Possible, high risk** | The native part (`imsd`, `eris`) resolves almost everything with the HyperOS libraries. The Java part depends on Samsung's SEP framework and on a binding to telephony that differs from AOSP: it requires an adapter and a compatibility library. |
| eSIM through Samsung's LPA (`EuiccService`) on HyperOS | **Feasible** | Uses only the public AOSP `EuiccService` API and accesses the card through APDU (`iccOpenLogicalChannelBySlot`/`iccTransmitApduLogicalChannel`), which HyperOS telephony forwards to the Samsung vendor's `IRadio@1.4`. Four `Sem*` classes and the signature question are missing. |
| Xiaomi eSIM provisioning | **Absent from the CN ROM** | HyperOS has the AOSP `EuiccController` in `TeleService` and the permission for the `com.miui.euicc` package, but that LPA's APK is not in the Chinese ROM. |
| **Xiaomi LPA taken from the global ROM (`MIUIEsimLPA`)** | **Feasible, recommended option** | It is in nezha global OS3.0.337.0.XPAMIXM, signed with the **same platform certificate** as the CN base; all framework dependencies exist in CN. See "LPA from the global ROM" below. |

## LPA from the global ROM (verified on 14/11/2026)

ROM: `nezha_global` OS3.0.337.0.XPAMIXM (HyperOS 3, Android 17), downloaded and
extracted in `out/extract/hyperos/nezha_global/OS3.0.337.0.XPAMIXM/` (extraction deleted on 15/11/2026 to free disk space; the package remains in `out/downloads/hyperos/nezha_global/` and can be extracted again). In the catalog,
there is no HyperOS 4 outside China for any device; only nezha and the 15T Pro
(klimt) have a global build with Android 17.

- LPAs found in `mi_ext/product/priv-app/`: `MIUIEsimLPA` (package
  `com.miui.euicc`, `EuiccService`) and `EuiccGoogle`. `EuiccGoogle` requires the
  Google services (GMS), absent from the CN base, and is left out.
- **Signature**: `MIUIEsimLPA.apk`, the CN `framework-res.apk` and the global one
  have the same certificate (SHA-256 `C9:00:9D:01:…:90:25`, `O=Xiaomi, OU=MIUI`),
  the same as 60 privileged apps in CN. It does not use `sharedUserId`: it is an ordinary
  privileged app, and there is no need to re-sign or patch `services.jar`.
- **Java dependencies** (1,768 referenced types, compared with the CN
  bootclasspath, `system_ext` and `product`): whatever does not exist in CN is
  bundled in the APK (`com.miui.euicc`, the `onetrack` SDK, `android.support`,
  `com.miui.support`) or is the optional `android.adservices` API (CN has the
  `com.android.adservices` APEX). `miui.telephony.TelephonyManagerEx` exists in CN.
  `androidx.window.*` is declared in `system_ext/etc/permissions`. No
  native libraries.
- **Card access**: APDU through telephony (`iccOpenLogicalChannelBySlot`,
  `iccTransmitApduLogicalChannelBySlot`, `EuiccCardManager`), with OMAPI
  (`android.se.omapi`) as an alternative. It is the same path as Samsung's
  `IRadio@1.4`.
- **Privileged permissions**: CN already lists `com.miui.euicc` in
  `system/etc/permissions/privapp-permissions-miui-system.xml`, but the app lives
  in `product`, which requires the list in `product/etc/permissions`. Global uses
  `mi_ext/product/etc/permissions/privapp-permissions-miext.xml`, which adds
  `START_FOREGROUND_SERVICES_FROM_BACKGROUND` and
  `START_ACTIVITIES_FROM_BACKGROUND`. In the port, use the union of both lists.
- Remaining risk: the app is from HyperOS 3 and the base is 4. Dependencies resolve,
  but the behavior can only be confirmed on the device.

For the port: copy `MIUIEsimLPA/` to `product/priv-app/`, create the permission
list in `product/etc/permissions/`, declare
`android.hardware.telephony.euicc` in `system/etc/permissions` (the nezha file
is in the vendor) and, optionally, `EsimTransferOverlay.apk` (overlay for the
`com.android.provision` setup wizard). This way the Samsung LPA, the
`Sem*` library and OpenEUICC are no longer needed.

## How it works on HyperOS 17 (Xiaomi, Qualcomm)

- `system_ext/priv-app/ims/ims.apk`: Qualcomm's `ImsService`
  (`org.codeaurora.ims`, `sharedUserId` `android.uid.qtiphone`). It talks to the
  modem through `vendor.qti.hardware.radio.ims` (Qualcomm vendor HAL).
- Support: `imssettings`, `ImsDataChannelService`, `QtiTelephony`,
  `CarrierStudioCarrierConfig` and, in product, `ImsServiceEntitlement` (AOSP,
  VoWiFi activation through TS.43).
- IMS package selection: overlay `product/overlay/TelephonyResCommon_Sys.apk`
  (`config_ims_mmtel_package` → `org.codeaurora.ims`). The framework uses the AOSP
  `ImsResolver`, which binds to the `android.telephony.ims.ImsService` action.
- eSIM: feature `android.hardware.telephony.euicc` and `.mep` declared in the nezha
  **vendor** (`vendor/etc/permissions/android.hardware.telephony.euicc.mep.xml`),
  which does not come into the port. `TeleService` carries the
  `android.telephony.euicc.action.*` actions (standard eSIM interface); the Xiaomi LPA
  (`com.miui.euicc`) only appears in the privileged permissions list
  (`privapp-permissions-miui-system.xml`).

## How it works on the S20+ (Samsung, Shannon)

IMS chain:

```
imsservice.apk (com.sec.imsservice, uid system)
   └─ libsec-ims.so ── socket "imsd" ── /system/bin/imsd
                                          └─ vendor.samsung.hardware.radio.channel@2.0::ISehChannel/imsd ─ modem
EpdgService.apk ── /system/bin/eris (strongswan) ── ISehChannel/epdgd  (VoWiFi)
```

- `/system/bin/imsd` (`imsd.rc`: user `system`, groups `radio net_raw inet
  net_admin`, capabilities `NET_RAW NET_ADMIN`) and `/system/bin/eris`
  (`init.rilepdg.rc`).
- Libraries: `libsec-ims.so`, `libaresdns.so`, `libsecril-client.so`,
  `libresampler_ims.so`, `liberis_strongswan/charon/simaka`.
- Apps: `imsservice`, `EpdgService`, `ImsSettings`, `UnifiedWFC`, `ImsLogger`;
  eSIM: `EuiccService` (LPA, `com.samsung.euicc`) and `EsimClient` (UI).
- Vendor HALs (stay in the port): `ISehChannel@2.0` instances `imsd`, `imsd2`,
  `epdgd`, `epdgd2`; `ISehRadio@2.2`; `IRadio@1.4`.
- Binding to telephony: `imsservice` does **not** extend
  `android.telephony.ims.ImsService` and does not declare that action. It exposes the
  legacy `com.android.ims.internal.IImsService` (`GoogleImsService`), which
  returns the AIDL features (`IImsMmTelFeature`, `IImsRegistration`,
  `IImsConfig`, `IImsRcsFeature`, `ISipTransport`). What binds to it is Samsung's
  modified `telephony-common`, plus `imsmanager.jar`
  (`com.sec.ims.*`).

## Compatibility check

### Native part (done by symbol names with `llvm-nm`)

Against the HyperOS libraries, including those of the `com.android.runtime` and
`com.android.art` APEXes:

- Resolve: `imsd`, `eris`, `libsec-ims`, `libsecril-client`, `libresampler_ims`,
  `liberis_charon`, `liberis_simaka`.
- `libaresdns.so` does not exist in HyperOS: bring Samsung's.
- `liberis_strongswan.so` uses OpenSSL 1.1 symbols that Android 17's BoringSSL
  does not export: `OPENSSL_lh_doall_arg`, `OPENSSL_lh_free`, `OPENSSL_lh_insert`,
  `OPENSSL_lh_new`, `OPENSSL_lh_retrieve` and `sk_delete_ptr`. It needs a
  compatibility library (shim) or Android 13's `libcrypto` renamed.
  Only affects VoWiFi.

### Java part (by type descriptors in the `.dex` files, against the HyperOS bootclasspath)

`imsservice`: 129 missing types; without the false positives (classes bundled in the
APK itself), what remains are those of Samsung's SEP framework (`framework.jar`):

- `com.samsung.android.ims.*` (`SemImsService`, `SemImsRegistration`,
  `SemCapabilities`, listeners) and `com.samsung.android.cmc*` (calls on other
  devices, dispensable);
- `com.samsung.android.feature.SemCscFeature`, `SemFloatingFeature`,
  `SemCarrierFeature`, `SemGateConfig`; `android.os.SemSystemProperties`,
  `SemHqmManager`;
- `com.android.internal.telephony.ISemTelephony` (service of Samsung's
  `TeleService`), `TelephonyFeatures`, `PublishDialog`,
  `com.android.ims.internal.ISecImsMmTelEventListener`;
- `android.sec.enterprise.*` (Knox), `SemEmergencyManager`, `SemWifiManager`.

`EuiccService`: besides the bundled libraries (volley, diagmon, Samsung SDKs),
only `SemCscFeature`, `SemFloatingFeature`, `SemSystemProperties` and
`SemHqmManager` are missing. No private Samsung telephony API.

### Signature

`imsservice` and `EuiccService` use `sharedUserId="android.uid.system"`. On
HyperOS, `PackageManager` rejects the package, because the signature is not the
Xiaomi platform one.

## Integration plan (for the future port assembly stage)

### eSIM (priority: feasible)

> Superseded by the LPA from the global ROM (section above). The plan below, with
> Samsung's `EuiccService`, remains as an alternative.

1. eSIM confirmed by the user on 14/11/2026 on the SM-G986B and the SM-G985F. The
   corresponding CSC flag was not found in the extracted partitions (`optics` was not
   extracted), but that does not prevent the plan.
2. Bring `EuiccService` (and optionally `EsimClient`) to
   `system/priv-app`, together with `privapp-permissions-com.samsung.euicc.xml`.
3. Declare `android.hardware.telephony.euicc` in `system/etc/permissions`
   (the nezha file is in the vendor and does not come over).
4. Signature, one of two options:
   - (a) remove `sharedUserId` from the manifest, re-sign with our own key and
     list the privileged permissions (`WRITE_EMBEDDED_SUBSCRIPTIONS`,
     `READ_PRIVILEGED_PHONE_STATE`, `MODIFY_PHONE_STATE`, `BIND_EUICC_SERVICE`)
     in the allowlist. Requires `apktool` or equivalent in the catalog (new group);
   - (b) patch `services.jar` to accept the Samsung signature for these packages.
     It is more invasive.
5. Compatibility library `hyos-sem-compat.jar` (our own code,
   bootclasspath or `uses-library`) with `SemCscFeature`/`SemFloatingFeature`
   (reading `/system/etc/floating_feature.xml` and the CSC configuration),
   `SemSystemProperties` (delegating to `SystemProperties`) and an empty
   `SemHqmManager`. Requires the SDK and `d8` in the catalog.
6. SELinux: app domain (today `system_app`); with option (a), it becomes
   `priv_app`, which can already talk to `EuiccController`.

### IMS (high risk; do it after a stable boot)

1. Native: bring `imsd`, `eris`, the `.rc` files, `libaresdns` and the IMS libraries;
   SELinux rules for the `imsd`/`eris` domains and for access to
   `ISehChannel`. Make the OpenSSL→BoringSSL shim for strongswan (VoWiFi only).
2. Java: bring `imsservice`, `EpdgService`, `ImsSettings` and `imsmanager.jar`
   (`uses-library`). Extend the compatibility library with
   `com.samsung.android.ims.*` (data and AIDL classes, copyable from
   `framework.jar` as reference) and `TelephonyFeatures`.
3. `ISemTelephony` will have no service: `imsservice` must tolerate `null`, or
   a minimal service will be needed. Not verified.
4. Our own adapter: a small service with the action
   `android.telephony.ims.ImsService` and the `BIND_IMS_SERVICE` permission, whose
   `IImsServiceController` forwards `createMmTelFeature`, `getRegistration`,
   `getConfig` and `getSipTransport` to the AIDL binders that Samsung's `GoogleImsService`
   already creates. Framework overlay: `config_ims_mmtel_package`
   pointing to the adapter, and removal of Qualcomm's `ims.apk`.
5. Main risk: the internal IMS AIDL interfaces (`IImsMmTelFeature`,
   `IImsRegistration`, `IImsConfig`) are **not stable**. Samsung compiled
   against Android 13 and HyperOS uses Android 17's. If the transaction
   codes changed, calls land on the wrong methods. Before any
   code, the interfaces (method order) must be compared between Samsung's
   `framework.jar` and HyperOS's.
6. Samsung enables VoLTE per carrier (`content://com.sec.ims.settings/mno`
   and CSC configuration): CSC DBT is German, so it must be checked whether
   the user's carriers are on the list.

## eSIM disabled after reboot (22/11/2026)

Symptom: after a reboot, the eSIM (TIM, `subId=2`) disappeared and did not come back. Slot 2 was
`ABSENT` since boot, with `Euicc enabled=false`; HyperOS has no LPA installed.

- The Exynos S20+ is TSDS (`SEC_FLOATING_FEATURE_COMMON_CONFIG_EMBEDDED_SIM_SLOTSWITCH=tsds2`): two
  physical trays and the eSIM share the modem's second channel. With `tsds2`, the eSIM is only on
  channel 2 when `ril.simslottype2=1` (rule from the `AndroidDsPush` of Samsung's `EuiccService`).
  On the device it was `0`: channel 2 on the empty physical tray, hence `CARDSTATE_ABSENT`.
- Cause: `/mnt/vendor/efs/nv.log` records at the 19:08 boot `MD5 mismatch (0)` and
  `Nv restored`. The modem found `nv_data.bin` corrupted and restored `.nv_data.bak`, from
  17/05/2025, before the eSIM was chosen. The same log shows that the NV backup is not updated
  ("Not exist secure efs, NvBackup stopped"); every new restore goes back to that old NV.
  The corruption probably comes from an unclean shutdown (CIP kernel pending item: panic in
  `ufshcd_shutdown` on reboot), but this was not confirmed.
- `TelephonyManager.setSimPowerStateForSlot` (`service call phone 166 i32 1 i32 1`) was accepted
  by the modem and changed nothing: the slot was already powered on.
- Fix applied live: the OEM command of the `SimSwitchManager` of Samsung's `TelephonyUI`,
  `15 14 00 06 01 XX` through `invokeOemRilRequestRaw`, sent by the new tool
  `modules/exynos990/sehradio_raw` in the Samsung sequence `21` (power off), `10` (Psim → Esim),
  `20` (power on). `ril.simslottype2` became `1`, slot 2 came back `LOADED` and subscription 2
  returned to logical slot 1, as the default for voice, data and SMS. After toggling airplane
  mode on and off, the eSIM registered voice on TIM (`REG_HOME`, 3G).
- Final state: eSIM mobile data still without packet registration (`NOT_REG_MT_NOT_SEARCHING_OP`),
  with the mobile data switch off (`mobile_data=0`), which was not changed. The physical SIM in
  slot 0 is rejected by the carrier with reason 2 ("IMSI unknown in HLR"), typical of a deactivated chip.
- Boot service (same day, at the user's request): module `platforms/exynos990/port/vendor/eSIM on slot 2`
  (priority 900). It installs `/vendor/bin/hyos_esim` (the same source, with the `--esim-boot` mode) and
  `hyos990-esim.rc` (`oneshot`, `user radio`, started on `sys.boot_completed=1`). The boot
  mode only acts with `persist.ril.esim.slotswitch=tsds2` and waits up to 3 min for a stable state of
  slot 2. It does not act if `ril.simslottype2=1` or if tray 2 has a SIM; otherwise it sends `21`, `10`
  and `20` and checks the switch. It logs to logcat with the tag `HyOS-eSIM`.
- Build (`compile.sh`): NDK r25c from the audio group, linked against the port's system
  libraries; external symbols are checked against VNDK 30 extracted from the vendor APEX and
  against Bionic (none missing).
- SELinux (`apply.sh`, block `HYOS990-ESIM` in `vendor_sepolicy.cil`): domain `hyos_esim`,
  transition from init, hwbinder and hwservicemanager. It joins
  `hal_telephony_client` (lookup of `ISehRadio` and calls to `rild`, through the platform
  rules) and `hal_telephony_server`, `hal_telephony`, `halclientdomain` and
  `halserverdomain`, like the Samsung helpers (`vendor_secril_config_svc`): the platform only
  lets the vendor read `radio_prop` under that attribute. The `hidl_base_hwservice` lookup was removed, because
  the platform forbids it to everyone. Verified with `secilc` on the port's full policy:
  normal compilation with exit code 0 and, in strict mode, the same 648 `neverallow` failures as the
  current policy, none new.
- Device validation pending: `hyos_esim` AVCs on the first boot and the behavior on a
  new NV restore. The LPA (profiles) remains out of scope.

## Global LPA module (23/11/2026)

User request: generate the Xiaomi LPA module discussed on 22/11. It handles the profiles
(download, enable, switch and delete eSIM through Settings); routing of channel 2 stays
with the `hyos_esim` service, because the LPA does not know Samsung's TSDS switch.

- `scripts/lpa_global.sh prepare`: extracts from the global Fastboot package only `mi_ext_a` (the super
  is A/B): `tar` of `super.img`, `simg2img`, `lpunpack -p mi_ext_a`, `fsck.erofs`. It stores in
  `out/extract/lpa-global/OS3.0.337.0.XPAMIXM/` the `MIUIEsimLPA.apk`, the
  `privapp-permissions-miext.xml`, `SHA256SUMS` and `ORIGEM.txt` (SHA-256 of the package
  `27698b89…9878`). `check` verifies the hashes. Group `lpa-global` in the catalog.
- Package downloaded again on 23/11 (12.1 GB, MD5 checked by the downloader) in
  `out/downloads/hyperos/nezha_global/`; the previous extraction had been deleted on 15/11.
- APK checked: signature `c9009d01…9025` (the Xiaomi platform one, same as the base's
  `framework-res`), no native libraries.
- Module `port/product/Xiaomi eSIM LPA` (priority 40, `SIGN=false` to keep the original
  signature): `product/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk`,
  `product/etc/permissions/privapp-permissions-hyos-euicc.xml` (union of the
  `com.miui.euicc` permissions from CN and global) and `product/etc/permissions/android.hardware.telephony.euicc.xml`
  (no partition of the port declared the feature). `EsimTransferOverlay.apk` (setup
  wizard) was left out.
- `tests/test_lpa_global.sh` (synthetic): copy, union without permissions of other packages,
  feature, refusal without LPA, with a wrong hash and on reapplication.
- 29/12/2026: the two LPA files (`MIUIEsimLPA.apk`, `privapp-permissions-miext.xml`, the hashes of
  `configs/lpa-global.conf`) are now blobs of `blobs/nezha_global` (`mi_ext` of the same global
  package), and the module declares `BLOBS=nezha_global`: in place (SHA-256 checked) they are used,
  otherwise the build downloads the package, extracts them and stores them with their SHA-256, the one
  rule of every blob (`docs/blobs.md`). `scripts/lpa_global.sh` stays as a manual tool.
- Device validation pending: `pm list features | grep euicc`, `dumpsys package com.miui.euicc`
  (granted permissions), `dumpsys euicc` and whether telephony recognizes the eSIM slot as eUICC
  (depends on what the Samsung radio HAL reports in the slot states). Risk: the app is from
  HyperOS 3 on top of base 4.

## Pending items

- Compare the method order of the IMS AIDL interfaces (Android 13 × 17).
- eSIM: test `MIUIEsimLPA` on the device (module `product/Xiaomi eSIM LPA`, 23/11)
  (HyperOS 3 on top of base 4). Does not require APK/dex tools.
- IMS: the APK/dex tools (`apktool`, `d8`, SDK) will only be needed
  for the adapter and the compatibility library.

## Disabling the physical SIM (24/11/2026)

The HyperOS SIM toggle goes `setIccCardActivate` → `ISub.setUiccApplicationsEnabled` → RIL
`enableUiccApplications`, which requires IRadio 1.5; the Samsung RIL is 1.4 and the request is
dropped (`areUiccApplicationsEnabled not supported on service SIM < 1.5`). Samsung's
`ISehRadio::setSimOnOff` (transaction 17; `sehradio_raw --sim-onoff`) is accepted by the modem
(`SEC_SIM_ON_OFF`, result `0x8000`) but does not change the card state. AOSP
`setSimPowerStateForSlot` (IRadio 1.1 `SET_SIM_CARD_POWER`) does power the card down (`ABSENT`)
and back up. Candidate fix: fall back to `setSimCardPower` in `RIL.enableUiccApplications` when
the HAL is older than 1.5. Not implemented yet. To see the Samsung RIL log, set
`ro.vendor.boot.debug_level=0x4948` before `ril-daemon` starts (a KernelSU `system.prop` works);
never restart `ril-daemon` live.
Powering the card down hides it from the HyperOS SIM screen ("Nenhum cartão SIM", no toggle), so a
plain fallback would make re-enabling impossible from Settings. Pass-through (state 2) is a no-op
on the Samsung RIL.

Implemented (24/11/2026) in `system/Physical SIM toggle` and
`system_ext/Physical SIM toggle (Qualcomm path)`: on IRadio < 1.5 the toggle powers the card
down/up through `setSimCardPower`, the ICCID of a card disabled by the user is kept in
`persist.radio.hyos.simoff.<phone>`, and that card is reported as present with UICC applications
disabled so the SIM screen keeps the toggle. `QtiSubscriptionManagerService` is sent to the AOSP
path because its Qualcomm provisioner route does nothing on Exynos. Validated live (disable and
enable from the SIM screen); persistence across reboots still pending.

The eSIM property is permanent since 24/11/2026: `vendor/eSIM on slot 2` sets
`ro.vendor.miui.support_esim=true`. The `is_enable_esim_for_user` setting is left to the
"enable eSIM" switch of the SIM screen (TeleService `MiuiEsimManagerBase` writes it).

## "Enable eSIM" switch on the LineageOS base (29/11/2026)

Report: Settings showed the eSIM as disabled, enabling it failed every time, and the active eSIM
was listed as a physical SIM. Logs of the tap and of a full boot (scratchpad, not kept):

1. **The switch.** `com.android.phone/.settings.MobileNetworkSettings` → `QcMiuiEsimManager$QcAidlEsimInner`
   (TeleService). `getCurrentSimType()` reads `/nv/item_files/modem/uim/uimdrv/uim_hw_config`
   (or `uim_current_sim_type` with `config_qc_esim_nv_update`) through `ModemUtils.callHook("onHookEfsOptSync")`
   → `MiRilHook-QCOM` → `IQcrilMsgTunnel`; no qcril behind it on the Shannon modem:
   `sendOemRilRequestRaw returns -1`, `CommandException: RADIO_NOT_AVAILABLE`, type -4, the
   switch fails (`esim_event`). Xiaomi values: 0 = eSIM enabled, 1 = physical; `setEsimSecureValue`
   writes `is_enable_esim_for_user` 1 for state 0.
2. **The "physical SIM".** `is_enable_esim_for_user=0` makes the Xiaomi LPA (`com.miui.euicc`)
   log "The eUICC is in Disabled" and refuse the profile list (`updateEmbeddedSubscriptions:
   cardId=1, result=UNKNOWN(100011)`), so subscription 2 (card string = the 32-digit EID) stays
   `isEmbedded=0`. Setting the value to 1 as root: `result=OK` ("TIM eSIM"), subscription 2
   `isEmbedded=1`, `profileClass=2`.
3. **The boot service.** `hyos_esim` waited for `persist.ril.esim.slotswitch`, but the LineageOS
   RIL publishes `persist.radio.esim.slotswitch=tsds2` (`radio_prop`); the old name read empty
   (and `default_prop`, denied to the domain) for 180 s, then "model without tray 2/eSIM switch".

Fixes:

- `system/TeleService on the Samsung RIL` (TeleService hooks, `HyosEsimSamsung`). Validated live
  with the APK bind-mounted over the installed one: the user enabled the eSIM from Settings
  ("state 0 already active on the modem; setting updated", value 1, subscription embedded). A
  request for state 1 (eSIM off, back to tray 2) is refused and logged: the hardware switch from
  the UI is not implemented (the Samsung raw command of `sehradio_raw` would need a trigger from
  the radio domain to the vendor service).
- `sehradio_aidl.cpp` reads `persist.radio.esim.slotswitch` first, then the Samsung name. Run live
  as root: found `tsds2` at once, "slot 2: state=LOADED, ril.simslottype2=1".

Other Qualcomm-only calls seen in the same boot (no visible effect found, left as they are):
`MiRilHook-QCOM` common messages 58, 62, 98, 150–152, `onPkHookModemFeatureGet`,
`onPkHookPropGet ro.vendor.radio.build_profile`, `onPkHookStartCollectData` (all
`RADIO_NOT_AVAILABLE` through the tunnel, 38 `OEM_HOOK_RAW` in total); RIL requests the Samsung
IRadio does not implement (`IS_VONR_ENABLED`, `SET_LINK_CAPACITY_REPORTING_CRITERIA`,
`SET_NULL_CIPHER_AND_INTEGRITY_ENABLED`: `REQUEST_NOT_SUPPORTED`, handled by the framework);
`radio` reads of `ro.vendor.radio.*` (`vendor_radio_prop`) denied, defaults used.

## 01/12/2026: eSIM falls to 2G after boot and stays there

- User report: after a reboot the eSIM (TIM, slot 2) drops to "G" and only comes back after a reboot
  or airplane mode plus forcing 4G. Logs: `out/diagnostics/sim-2g-20261201/`.
- After boot the eSIM registered on LTE (voice and data), data validated; about 30 s later the modem
  moved to EDGE on its own (no request from the framework). On 2G/EDGE the network refuses the CS
  (voice) registration with cause 17 (`REG_DENIED_EM`, `reasonForDenial = 17`) and data does not
  register, and the modem keeps retrying there instead of going back to LTE. An airplane toggle from
  adb left it out of service for minutes in the same state.
- On LTE only (`cmd phone set-allowed-network-types-for-users -s 1`, LTE|LTE_CA) it registered in 6 s
  with voice (combined attach, CS fallback) and data in service. Calls in that mode were not tested
  (no VoLTE/IMS on this vendor).
- At the user's request 2G was removed for the eSIM: allowed types
  UMTS|HSDPA|HSUPA|HSPA|LTE|HSPA+|TD_SCDMA|LTE_CA|NR (`user=873348`, stored in the subscription
  database). Not yet a ROM change; to check: survival across reboots (HyperOS NetworkModeManager
  re-applies a mode at boot) and whether 3G CS has the same refusal.

### 01/12/2026 (later): the per-subscription setting is lost

The eSIM lost its service again in the evening. Its subscription had a new id (2), still allowing 2G
(`user=906119`), and the no-2G value was left on id 1 (now the physical SIM). The module
`port/system/No 2G on the SIMs` applies the no-2G types by slot at every boot (`hyos_no2g` service,
shell, `cmd phone set-allowed-network-types-for-users`), so a new subscription id no longer matters.
Script tested live; the service ships with the next build.

### 2G came back: HyperOS rewrites the user reason (02/12/2026)

The user reported the eSIM on 2G again with 0.2.4. On the device, slot 1 had GSM/GPRS/EDGE allowed
and CS registration DENIED (emergency only). The radio log shows why the boot-time setting did not
hold: when the phone process restarted (04:30), `NetworkModeManager` and
`InternalTelephonyUtils.updateAllowedNetworkTypesFromDb` (`miui-telephony-common.jar`) read
`Settings.Global preferred_network_mode2=32` (NR_LTE_TDSCDMA_GSM_WCDMA) through
`DefaultSimManager.getPreferredNetworkModeFromDb` and set it as the **user** reason again. The same
happens at SIM events.

Fix: `hyos_no2g.sh` now sets the AOSP **ENABLE_2G** reason (3, the reason behind the AOSP "Allow 2G"
switch) to every type except GPRS, EDGE, CDMA, 1xRTT and GSM (1015732). The framework intersects all
reasons in `getEffectiveAllowedNetworkTypes`, so the HyperOS rewrites of the user reason no longer
bring 2G back. There is no `cmd phone` command for that reason, so the script uses
`service call phone` with `ITelephony.setAllowedNetworkTypesForReason(subId, reason, long, String)`
and `getAllowedNetworkTypesForReason(subId, reason)`; the module's `apply.sh` reads both transaction
codes from the `ITelephony$Stub` of the build's `framework.jar` (93 and 94 on 0.2.4) and checks the
signatures, so a framework update cannot make it call another method. The value is stored per
subscription (`allowedNetworkTypesForReasons=user=906119,enable_2g=1015732` in `dumpsys isub`); the
script runs at every boot for new subscription ids. An inactive subscription (the disabled physical
SIM) is refused by the framework and gets the reason when it becomes active and the device boots.

Live on 02/12/2026: after the call, the effective types of subscription 2 dropped 2G
(`filteredRaf = UMTS|...|LTE_CA`) and the eSIM went from OUT_OF_SERVICE to IN_SERVICE on LTE within
20 s; the script (codes 93/94) ran as shell and left the value in place.

## 29/12/2026: turning the eSIM off from Settings

Report: the eSIM could not be turned off from the mobile network settings, only from the Xiaomi LPA
(profile disable). The switch ("Ativar eSIM", `mButtonEnableEsim`) runs `setEsimState` in an
AsyncTask; through `QcMiuiEsimManager$QcAidlEsimInner.setEsimStateEx` it reached `HyosEsimSamsung`,
which only accepted the state the modem already used: turning the eSIM off returned -1
(`trackerEsimEvent action = disable_esim, result = -1`) and the switch flipped back.

On the TSDS S20+ "eSIM off" is channel 2 on physical tray 2 (empty here). The stock command for that
direction comes from `SimSwitchManager.switchSimSlot` of the stock `TelephonyUI` (G986BXXSDEVB1, read
from the public y2s dump `Android-Dumps/samsung/y2s`, not stored): `15 14 00 06 01 11` for
"Esim -> Psim" and `... 10` for "Psim -> Esim", between power off `21` and power on `20`, on slot
index 1.

- `hyos_esim` (modules/exynos990/sehradio_raw) gained `--to-esim` and `--to-psim` (power off, switch,
  wait up to 10 s for `ril.simslottype2`, power on; then it clears the request property), and the boot
  mode leaves channel 2 on tray 2 when `persist.radio.hyos.esim_off=1`.
- `vendor/eSIM on slot 2`: services `hyos_esim_on`/`hyos_esim_off` in `hyos990-esim.rc`, started by
  `persist.radio.hyos.esim_switch=esim|psim` (`radio_prop`: the phone process may set it; the
  `hyos_esim` domain may only read it, so its own reset is refused).
- `system/TeleService on the Samsung RIL`: `HyosEsimSamsung.setState` writes the choice to
  `persist.radio.hyos.esim_off`, sends the request and, on a worker thread, waits up to 30 s for
  `ril.simslottype2`; on the main thread (several HyperOS callers: hot swap, recovery at boot) it
  only sends the request. `is_enable_esim_for_user` is updated as before.
- Validated live with a test build of `hyos_esim` run as root: to tray 2 (`ril.simslottype2=0`,
  slot 2 `ABSENT`, TIM gone) and back to the eSIM (`LOADED`, TIM voice and data in LTE after about
  9 s). The Settings switch path (TeleService and the rc triggers) waits for a build.
- 30/12/2026, on 0.4.5 the switch did nothing: the 0.4.5 boot log has `init: /vendor/etc/init/hyos990-esim.rc:
  30: ParseTriggers() failed: unexported property trigger found: persist.radio.hyos.esim_switch` (and line 33):
  init drops a vendor rc trigger on a property vendor_init may not read, so TeleService set `psim` and gave
  up after 30 s. The two triggers moved to `platforms/exynos990/port/system/eSIM switch triggers`
  (`/system/etc/init/hyos990-esim-switch.rc`, init's own context, `REQUIRES=ESIM_SLOT=2`); each resets the
  request to `idle` before starting the service, so a persistent value does not start a switch at the next
  boot. The services stay in the vendor rc. Tested live with a root loop doing what the new rc does (reset to
  `idle`, `setprop ctl.start hyos_esim_off|on`): off from Settings moved slot 2 to tray 2 in 3 s
  (`0x21`, `0x11`, `0x20`; `ril.simslottype2=0`, slot 2 ABSENT) and Settings confirmed; on brought the eSIM
  back (`0x21`, `0x10`, `0x20`; TIM READY then LOADED). The init trigger itself is checked at the next boot.
