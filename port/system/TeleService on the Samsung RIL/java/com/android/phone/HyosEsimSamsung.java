// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * HyOS990: HyperOS "enable eSIM" switch on the Samsung RIL (Exynos 990 S20+).
 *
 * The HyperOS TeleService (QcMiuiEsimManager$QcAidlEsimInner) reads and writes the eSIM/tray
 * selection in the Qualcomm modem NV item /nv/item_files/modem/uim/uimdrv/uim_hw_config through
 * the qcrilmsgtunnel OEM hook. On the Samsung Shannon modem there is no qcril behind the tunnel:
 * every call fails with RADIO_NOT_AVAILABLE, getCurrentSimType() returns -4, the switch reports an
 * error and is_enable_esim_for_user stays 0. The Xiaomi LPA (com.miui.euicc) then treats the
 * eUICC as disabled, never lists its profiles, and the eSIM subscription shows up as a physical
 * SIM (isEmbedded=0).
 *
 * On the Samsung RIL the slot 2 selection is ril.simslottype2 (1 = eSIM, 0 = physical tray 2).
 * These hooks answer the current type from it. A different state moves slot 2 through the vendor
 * service: persist.radio.hyos.esim_switch (radio_prop, "esim" or "psim") starts hyos_esim
 * --to-esim or --to-psim (vendor/eSIM on slot 2, hyos990-esim.rc), which sends the stock Samsung
 * SimSwitchManager command (power off, 0x10 or 0x11, power on); persist.radio.hyos.esim_off keeps
 * the choice for the boot service. On a worker thread (the Settings switch runs in an AsyncTask)
 * it waits up to 30 s for ril.simslottype2; on the main thread it only sends the request, so the
 * phone process never blocks.
 *
 * Xiaomi state values: 0 = eSIM enabled, 1 = eSIM disabled (physical); -4 = unknown.
 * Copyright (C) 2026 At30c. GPL-3.0-or-later.
 */
package com.android.phone;

import android.os.Looper;
import android.os.SystemProperties;
import android.util.Log;

public final class HyosEsimSamsung {
    private static final String TAG = "HyOS-eSIM";
    private static final String SLOT_TYPE = "ril.simslottype2";
    private static final String REQUEST = "persist.radio.hyos.esim_switch";
    private static final String USER_OFF = "persist.radio.hyos.esim_off";

    private HyosEsimSamsung() {}

    /** Samsung RIL: it publishes the slot 2 type (empty on the Qualcomm RIL). */
    public static boolean handles() {
        return !SystemProperties.get(SLOT_TYPE, "").isEmpty();
    }

    public static int currentSimType() {
        return "1".equals(SystemProperties.get(SLOT_TYPE, "")) ? 0 : 1;
    }

    public static int setState(int state) {
        if (state != 0 && state != 1) {
            Log.w(TAG, "eSIM switch: unknown state " + state);
            return -1;
        }
        SystemProperties.set(USER_OFF, state == 1 ? "1" : "0");
        int current = currentSimType();
        if (state == current) {
            MiuiEsimManagerBase.setEsimSecureValue(state);
            Log.i(TAG, "eSIM switch: state " + state + " already active on the modem; setting updated");
            return 0;
        }
        String target = state == 0 ? "1" : "0";
        SystemProperties.set(REQUEST, "");
        SystemProperties.set(REQUEST, state == 0 ? "esim" : "psim");
        Log.i(TAG, "eSIM switch: state " + state + " requested; slot 2 to "
                + (state == 0 ? "the eSIM" : "tray 2"));
        if (Looper.myLooper() == Looper.getMainLooper()) {
            MiuiEsimManagerBase.setEsimSecureValue(state);
            return 0;
        }
        for (int i = 0; i < 60; i++) {
            try {
                Thread.sleep(500);
            } catch (InterruptedException e) {
                break;
            }
            if (target.equals(SystemProperties.get(SLOT_TYPE, ""))) {
                MiuiEsimManagerBase.setEsimSecureValue(state);
                Log.i(TAG, "eSIM switch: slot 2 switched (" + SLOT_TYPE + "=" + target + ")");
                return 0;
            }
        }
        Log.w(TAG, "eSIM switch: slot 2 did not switch in 30 s (" + SLOT_TYPE + "="
                + SystemProperties.get(SLOT_TYPE, "") + ")");
        return -1;
    }
}
