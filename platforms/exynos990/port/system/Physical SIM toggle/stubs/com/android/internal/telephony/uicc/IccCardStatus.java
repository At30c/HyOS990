// SPDX-License-Identifier: GPL-3.0-or-later
package com.android.internal.telephony.uicc;
public class IccCardStatus {
    public enum CardState { CARDSTATE_ABSENT, CARDSTATE_PRESENT, CARDSTATE_ERROR, CARDSTATE_RESTRICTED }
    public CardState mCardState;
    public String iccid;
    public IccCardApplicationStatus[] mApplications;
    public int mGsmUmtsSubscriptionAppIndex, mCdmaSubscriptionAppIndex, mImsSubscriptionAppIndex;
}
