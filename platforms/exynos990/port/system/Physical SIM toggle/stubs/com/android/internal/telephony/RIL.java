// SPDX-License-Identifier: GPL-3.0-or-later
package com.android.internal.telephony;
public class RIL extends BaseCommands {
    public static final HalVersion RADIO_HAL_VERSION_1_5 = null;
    protected final Integer mPhoneId = null;
    protected android.os.WorkSource mRILDefaultWorkSource;
    public HalVersion getHalVersion(int service) { return null; }
    public void setSimCardPower(int state, android.os.Message result, android.os.WorkSource ws) {}
    public void riljLog(String msg) {}
}
