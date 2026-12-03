# Phantom notifications (AOD edge glow)

Investigated on 29/11/2026 (LineageOS base, 0.2.0). Report: the HyperOS edge glow that announces
a new notification on the Always-On Display lit up with no new notification. The same happened on
OneUI with the voicemail notification (user note).

## Cause

1. **SIM flag.** Both TIM SIMs carry the CPHS voicemail indicator set: `EF_CPHS_MWI: 5A55FFFF`
   (low nibble `A` of the first byte = voice message waiting, `5` = none); `EF_MWIS` is missing and
   the count is unknown (`VoiceMessageCount from SIM CPHS = -1`). TeleService therefore shows
   "Novo correio de voz" for SIM 1 and SIM 2 (`com.android.phone`, ids 53/103, channel
   `voiceMail`). The flag is written by the network; it is cleared when the carrier sends a clear
   indication (normally after the voicemail box is checked).
2. **Refresh loop.** SIM 1's registration is denied (`registrationState=DENIED`, "Só chamadas de
   emergência"); the modem retries every ~2 minutes and the carrier name changes, which fires
   `Subscription changed`. On each change `CallNotifier.updatePhoneStateListeners(isRefresh=true)`
   calls `NotificationMgr.updateMwi(subId, visible, true)`, which posts the same notification
   again (129 `notification_enqueue` for `voiceMail` in 37 minutes).
3. **AOD.** With the screen off, every re-post was followed ~1 s later by SystemUI's
   "Resumed drawing after screen turned on": the AOD (inside `com.android.systemui`) woke for the
   notification effect (checked at 15:31:37, 15:33:28, 15:35:51 and 15:37:25).

## Fix

`platforms/exynos990/port/system/TeleService on the Samsung RIL`, `mwi.pl`: at the start of `updateMwi(IZZ)V`, a
refresh (`isRefresh=true`) of a notification already visible for that subscription returns without
posting. Real indicator changes arrive with `isRefresh=false` and still post or cancel it; a
notification the user dismissed is no longer brought back by refreshes. The edit needs at least 6
locals (the method has 20) and must match once.

Status: validated live on 29/11/2026 with the APK bind-mounted (together with the eSIM switch
fix): a forced refresh (root broadcast of `CARRIER_CONFIG_CHANGED` to `com.android.phone`) ran
`updatePhoneStateListeners: update CF/MWI` for both subscriptions with no `notification_enqueue`
for `voiceMail` afterwards, and the two voicemail notifications stayed. In the 20 minutes before,
there were no subscription changes and the AOD did not wake at all: the `Subscription changed`
bursts of the earlier log seem tied to the LPA retrying the disabled eUICC
(`updateEmbeddedSubscriptions` with result 100011), which the eSIM switch fix also ended. The SIM 1 registration denial itself is a network/line
matter, not a ROM fault.

Other notifications seen at the time (not phantom): "Ativar o Modo Criança?" (`com.xiaomi.misettings`,
first-boot suggestion), USB debugging and USB charging (system), Continuity/Networking
(`mi_connect_service`, ongoing).
