/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The Xiaomi vibrator extension HyperOS reaches through IVibrator.getExtension()
 * (com.android.server.vibrator.VibratorManagerServiceImpl), written from the client stub HyperOS ships
 * (system_ext/framework/miui-services.jar, vendor.hardware.vibratorfeature.IVibratorExt, VERSION 1,
 * HASH c89ccddc3b6396de786662badc42594f02ee4957): the method order gives the transaction codes 1 to 7,
 * all two-way. The parameter names are HyOS990's; see VibratorExt.h for what each call carries.
 */
package vendor.hardware.vibratorfeature;

@VintfStability
interface IVibratorExt {
    void play(in int[] data, int loop, long interval, int amplitude);
    void pause();
    void stop();
    void seekTo(long positionMs);
    void setAmplitudeExt(float amplitude, int reason);
    void configStrengthForEffect(int effect, float strength);
    void setUsageExt(int usage);
}
