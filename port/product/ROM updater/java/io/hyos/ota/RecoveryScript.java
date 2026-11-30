// SPDX-License-Identifier: GPL-3.0-or-later
package io.hyos.ota;

import android.app.Application;
import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileWriter;

/**
 * HyOS990: hands the package to TWRP before the Updater calls RecoverySystem.installPackage.
 *
 * TWRP reads the boot commands before mounting /cache and does not see the --update_package
 * written by RecoverySystem; /cache/recovery/openrecoveryscript runs after the partitions are
 * mounted. Same solution as io.unica.fota.RecoveryScript from ShitStockMod (the
 * At30c/ShitStockModOrSomething fork of Salvo Giangreco's UN1CA, GPL-3.0-or-later).
 *
 * The shared storage path (/storage/emulated/0) becomes /data/media/0, which TWRP sees with
 * data mounted (the ROM does not encrypt data). The previous last_status is deleted: the ZIP
 * updater-script writes INSTALL_ERROR at the start and INSTALL_SUCCESS at the end. The script
 * lasts until the next Updater start (onStart).
 */
public final class RecoveryScript {
    private static final String TAG = UpdateQuery.TAG;
    private static final String[] PREFIXES = {
        "/storage/emulated/0/", "/storage/self/primary/", "/sdcard/", "/mnt/user/0/primary/"
    };

    private RecoveryScript() {}

    /**
     * Updater Application.onCreate, main process only: deletes a leftover openrecoveryscript
     * (installation cancelled at the password confirmation), so TWRP does not install the
     * package by itself on a manual entry, and resumes serving a pending download.
     */
    public static void onStart(Context context) {
        try {
            if (!context.getPackageName().equals(Application.getProcessName())) return;
            if (new File("/cache/recovery/openrecoveryscript").delete()) {
                Log.i(TAG, "old openrecoveryscript deleted");
            }
        } catch (Throwable t) {
            Log.w(TAG, "failed to clean up the openrecoveryscript", t);
        }
        PartProxy.resume(context);
    }

    public static void prepare(String path) {
        if (path == null) return;
        try {
            String c = new File(path).getCanonicalPath();
            for (String p : PREFIXES) {
                if (c.startsWith(p)) {
                    c = "/data/media/0/" + c.substring(p.length());
                    break;
                }
            }
            if (c.indexOf('\n') >= 0) throw new IllegalArgumentException("invalid path");
            try (FileWriter w = new FileWriter("/cache/recovery/openrecoveryscript")) {
                w.write("install " + c + "\nreboot\n");
            }
            new File("/cache/recovery/last_status").delete();
            Log.i(TAG, "openrecoveryscript written: install " + c);
        } catch (Throwable t) {
            Log.e(TAG, "failed to write the openrecoveryscript", t);
        }
    }
}
