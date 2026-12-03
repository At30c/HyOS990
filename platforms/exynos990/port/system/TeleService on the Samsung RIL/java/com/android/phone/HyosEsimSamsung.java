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
 * On the Samsung RIL the slot 2 selection is ril.simslottype2 (1 = eSIM, 0 = physical tray 2),
 * switched at boot by vendor/eSIM on slot 2 (hyos_esim). These hooks answer the current type from
 * it and accept the switch when the requested state is the one the modem already uses. Switching
 * the hardware from the UI (eSIM <-> tray 2) is not implemented: it returns -1 and is logged.
 *
 * Xiaomi state values: 0 = eSIM enabled, 1 = eSIM disabled (physical); -4 = unknown.
 * Copyright (C) 2026 At30c. GPL-3.0-or-later.
 */
package com.android.phone;

import android.os.SystemProperties;
import android.util.Log;

public final class HyosEsimSamsung {
    private static final String TAG = "HyOS-eSIM";

    private HyosEsimSamsung() {}

    /** Samsung RIL: it publishes the slot 2 type (empty on the Qualcomm RIL). */
    public static boolean handles() {
        return !SystemProperties.get("ril.simslottype2", "").isEmpty();
    }

    public static int currentSimType() {
        return "1".equals(SystemProperties.get("ril.simslottype2", "")) ? 0 : 1;
    }

    public static int setState(int state) {
        int current = currentSimType();
        if (state == current) {
            MiuiEsimManagerBase.setEsimSecureValue(state);
            Log.i(TAG, "eSIM switch: state " + state + " already active on the modem; setting updated");
            return 0;
        }
        Log.w(TAG, "eSIM switch: state " + state + " requested, modem uses " + current
                + "; switching slot 2 from the UI is not supported on the Samsung RIL");
        return -1;
    }
}
