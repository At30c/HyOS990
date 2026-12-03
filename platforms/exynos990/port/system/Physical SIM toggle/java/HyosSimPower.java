/*
 * HyOS990: enabling/disabling a physical SIM on radio HALs older than IRadio 1.5.
 *
 * The HyperOS SIM toggle ends in RIL.enableUiccApplications, which only exists from IRadio 1.5;
 * the Samsung SM-G986B RIL is 1.4 and drops the request. This class emulates the 1.5 behavior
 * with the IRadio 1.1 setSimCardPower command, which the Samsung RIL implements:
 *  - disabling powers the card down and keeps its ICCID in persist.radio.hyos.simoff.<phone>;
 *  - while the card is powered down by the user, the card status read from the RIL is reported
 *    as a present card with that ICCID and no applications, which is what the framework sees
 *    for a SIM whose UICC applications are disabled (subscription inactive, toggle visible);
 *  - enabling powers the card up and forgets the ICCID.
 * After a reboot the modem powers the card up again; the framework then reapplies the stored
 * "disabled" choice through enableUiccApplications and the card is powered down again.
 *
 * HyOS990 project code. Uses only the AOSP telephony contracts (Apache-2.0) that it hooks into.
 */
package com.android.internal.telephony;

import android.os.AsyncResult;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.SystemProperties;

import com.android.internal.telephony.uicc.IccCardApplicationStatus;
import com.android.internal.telephony.uicc.IccCardStatus;

public final class HyosSimPower {
    private static final String PROP = "persist.radio.hyos.simoff.";
    private static final int SIM_SERVICE = 5;
    private static final int POWER_DOWN = 0;
    private static final int POWER_UP = 1;
    private static final int MAX_PHONES = 8;

    private static final boolean[] sPoweredDown = new boolean[MAX_PHONES];
    private static final String[] sIccId = new String[MAX_PHONES];

    private HyosSimPower() {}

    private static int phone(RIL ril) {
        Integer id = ril.mPhoneId;
        return id == null || id < 0 || id >= MAX_PHONES ? 0 : id;
    }

    /** True when the radio HAL lacks the IRadio 1.5 UICC applications enablement. */
    public static boolean handles(RIL ril) {
        HalVersion version = ril.getHalVersion(SIM_SERVICE);
        return version != null && version.less(RIL.RADIO_HAL_VERSION_1_5);
    }

    /** Replaces RIL.enableUiccApplications on IRadio < 1.5. */
    public static void enable(final RIL ril, final boolean enable, final Message result) {
        final int phone = phone(ril);
        if (!enable) {
            String iccId = sIccId[phone];
            SystemProperties.set(PROP + phone, iccId == null || iccId.isEmpty() ? "unknown" : iccId);
        }
        ril.riljLog("HyosSimPower: " + (enable ? "powering up" : "powering down") + " the SIM card");
        Handler handler = new Handler(Looper.getMainLooper()) {
            @Override
            public void handleMessage(Message msg) {
                AsyncResult ar = (AsyncResult) msg.obj;
                Throwable error = ar == null ? null : ar.exception;
                if (error == null) {
                    sPoweredDown[phone] = !enable;
                    if (enable) SystemProperties.set(PROP + phone, "");
                    ril.mUiccApplicationsEnablementRegistrants.notifyRegistrants(
                            new AsyncResult(null, Boolean.valueOf(enable), null));
                } else {
                    ril.riljLog("HyosSimPower: setSimCardPower failed: " + error);
                    if (!enable) SystemProperties.set(PROP + phone, "");
                }
                if (result != null) {
                    AsyncResult.forMessage(result, null, error);
                    result.sendToTarget();
                }
            }
        };
        ril.setSimCardPower(enable ? POWER_UP : POWER_DOWN, handler.obtainMessage(),
                ril.mRILDefaultWorkSource);
    }

    /** Replaces RIL.areUiccApplicationsEnabled on IRadio < 1.5. */
    public static void areEnabled(RIL ril, Message result) {
        if (result == null) return;
        AsyncResult.forMessage(result, Boolean.valueOf(!sPoweredDown[phone(ril)]), null);
        result.sendToTarget();
    }

    /** Called with every card status read from the IRadio 1.4 HAL. */
    public static void adjust(RIL ril, IccCardStatus status) {
        if (status == null || !handles(ril)) return;
        int phone = phone(ril);
        String saved = SystemProperties.get(PROP + phone, "");
        if (status.mCardState == IccCardStatus.CardState.CARDSTATE_PRESENT) {
            if (status.iccid != null && !status.iccid.isEmpty()) sIccId[phone] = status.iccid;
            sPoweredDown[phone] = false;
            return;
        }
        if (status.mCardState != IccCardStatus.CardState.CARDSTATE_ABSENT || saved.isEmpty()) return;
        // Powered down by the user: report a present card without applications.
        sPoweredDown[phone] = true;
        status.mCardState = IccCardStatus.CardState.CARDSTATE_PRESENT;
        if (!"unknown".equals(saved)) status.iccid = saved;
        status.mApplications = new IccCardApplicationStatus[0];
        status.mGsmUmtsSubscriptionAppIndex = -1;
        status.mCdmaSubscriptionAppIndex = -1;
        status.mImsSubscriptionAppIndex = -1;
        ril.riljLog("HyosSimPower: card powered down by the user; reported with UICC applications disabled");
    }
}
