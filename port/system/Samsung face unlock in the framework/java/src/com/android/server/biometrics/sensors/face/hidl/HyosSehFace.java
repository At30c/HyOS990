/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HyOS990: face enrollment preview for the Samsung HIDL face HAL (vendor.samsung.hardware.biometrics.face@2.0).
 *
 * The Samsung HAL makes preview frames (built by the SEC_FR trusted app from the secure camera frames) only for a
 * client callback registered through ISehBiometricsFace.sehSetCallback (transaction 15); with the AOSP setCallback
 * its preview manager logs "don't need Preview". The frames then arrive through the
 * ISehBiometricsFaceClientCallback extension (transaction 8 sehOnPreviewUpdated with a byte vector, 10
 * sehOnPreviewFrame with shared memory; both width, height, format, orientation, and both two-way: the HAL aborts
 * on a missing reply status) and the authentication result can come through transaction 9 sehOnAuthenticated
 * (oneway). The Samsung framework forwards the frames to its own Settings app
 * (IFaceServiceReceiver.onSemImageProcessed); HyperOS instead passes a preview Surface to FaceManager.enroll, which
 * the HIDL path drops, so the frames are drawn here on that Surface.
 *
 * The HyperOS enrollment screen (Settings NewMultiFaceEnrollFragment) also waits, in its "position your face" step,
 * for the Xiaomi help code 19 (face in the frame) before it shows hints and starts its progress ring; its first ring
 * segment has no end listener, so progress that arrives before code 19 leaves the ring stuck and the success screen
 * never comes. The Samsung HAL has no such code, so the first enrollment result of each enrollment is preceded here
 * by a vendor acquired code 19 (FaceManager turns it into help 1019, which HyperOS reads as code 19).
 * That screen also takes any onEnrollmentProgress as the end of the enrollment (it sets its last step and its
 * success flag, plays the success screen and cancels), as the Xiaomi HAL reports progress only once, at the end.
 * The Samsung HAL reports the remaining percentage many times (85, 70, ... 0), so only the result with nothing
 * remaining is passed on; the earlier ones made the screen cancel an unfinished enrollment.
 *
 * The transaction codes and parcel layouts are those of the Samsung interface (read from the stock SM-G986B
 * services.jar, G986BXXSDEVB1); everything else is HyOS990 code.
 */
package com.android.server.biometrics.sensors.face.hidl;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.hardware.biometrics.face.V1_0.IBiometricsFace;
import android.hardware.biometrics.face.V1_0.IBiometricsFaceClientCallback;
import android.hardware.biometrics.face.V1_0.OptionalUint64;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.HidlMemory;
import android.os.HidlMemoryUtil;
import android.os.HwBinder;
import android.os.HwParcel;
import android.os.IHwInterface;
import android.os.RemoteException;
import android.os.SystemProperties;
import android.util.Slog;
import android.view.Surface;

import java.util.ArrayList;

public final class HyosSehFace {
    private static final String TAG = "HyosSehFace";
    private static final String SEH_FACE = "vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFace";
    private static final String SEH_CALLBACK =
            "vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFaceClientCallback";
    private static final String CALLBACK = "android.hardware.biometrics.face@1.0::IBiometricsFaceClientCallback";
    private static final String BASE = "android.hidl.base@1.0::IBase";
    private static final int ON_ENROLL_RESULT = 1;
    private static final int ON_ERROR = 4;
    private static final int FACE_ACQUIRED_VENDOR = 22;
    private static final int MI_FACE_IN_FRAME = 19;
    private static final int SEH_SET_CALLBACK = 15;
    private static final int SEH_ON_PREVIEW_UPDATED = 8;
    private static final int SEH_ON_AUTHENTICATED = 9;
    private static final int SEH_ON_PREVIEW_FRAME = 10;
    private static final int INTERFACE_CHAIN = 0x0f43484e;
    private static final int INTERFACE_DESCRIPTOR = 0x0f445343;
    private static final int FORMAT_NV21 = 17;

    private static final Object sLock = new Object();
    private static volatile Surface sSurface;
    private static Handler sHandler;
    private static boolean sBusy;
    private static boolean sFormatLogged;
    private static volatile boolean sInFrameSent;

    private HyosSehFace() {
    }

    /** Replaces IBiometricsFace.setCallback in HidlToAidlSessionAdapter; falls back to it on any HAL. */
    public static OptionalUint64 setCallback(IBiometricsFace daemon, IBiometricsFaceClientCallback callback)
            throws RemoteException {
        if (callback instanceof HwBinder) {
            HwParcel reply = new HwParcel();
            try {
                HwParcel request = new HwParcel();
                request.writeInterfaceToken(SEH_FACE);
                request.writeStrongBinder(new Callback((HwBinder) callback));
                daemon.asBinder().transact(SEH_SET_CALLBACK, request, reply, 0);
                reply.verifySuccess();
                request.releaseTemporaryStorage();
                OptionalUint64 result = new OptionalUint64();
                result.readFromParcel(reply);
                Slog.i(TAG, "Samsung face callback registered (enrollment preview on)");
                return result;
            } catch (Throwable t) {
                Slog.w(TAG, "sehSetCallback failed, using setCallback", t);
            } finally {
                reply.release();
            }
        }
        return daemon.setCallback(callback);
    }

    /** FaceEnrollClient: the preview Surface of the enrollment, or null when its handles are released. */
    public static void setPreviewSurface(Surface surface) {
        sSurface = surface;
        if (surface != null) {
            sInFrameSent = false;
            Slog.i(TAG, "Enrollment preview surface set");
        }
    }

    static void onPreview(final byte[] data, final int width, final int height, final int format,
            final int orientation) {
        final Surface surface = sSurface;
        if (surface == null || data == null || width <= 0 || height <= 0) return;
        synchronized (sLock) {
            if (sBusy) return;
            sBusy = true;
            if (sHandler == null) {
                HandlerThread thread = new HandlerThread("HyosFacePreview");
                thread.start();
                sHandler = new Handler(thread.getLooper());
            }
        }
        sHandler.post(new Runnable() {
            @Override
            public void run() {
                try {
                    draw(surface, data, width, height, format, orientation);
                } catch (Throwable t) {
                    Slog.w(TAG, "Preview frame not drawn", t);
                } finally {
                    synchronized (sLock) {
                        sBusy = false;
                    }
                }
            }
        });
    }

    private static void draw(Surface surface, byte[] data, int width, int height, int format, int orientation) {
        if (!sFormatLogged) {
            sFormatLogged = true;
            Slog.i(TAG, "Preview " + width + "x" + height + " format " + format + " orientation " + orientation
                    + " bytes " + data.length);
        }
        boolean swapUv = SystemProperties.getBoolean("debug.hyos.face_preview.swap_uv", false);
        int[] argb = toArgb(data, width, height, format, swapUv);
        if (argb == null || !surface.isValid()) return;
        Bitmap bitmap = Bitmap.createBitmap(argb, width, height, Bitmap.Config.ARGB_8888);
        int rotation = SystemProperties.getInt("debug.hyos.face_preview.rotation", orientation);
        boolean mirror = SystemProperties.getBoolean("debug.hyos.face_preview.mirror", true);
        // The HyperOS enrollment screen draws its ring of ticks over the preview view and shows the camera only
        // inside it: the image is clipped to a circle at the view center, its radius a share of the shorter side
        // (43 %, just inside the ticks on the 1440 px panel; 0 turns the clip off).
        int circle = SystemProperties.getInt("debug.hyos.face_preview.circle", 43);
        Canvas canvas = surface.lockCanvas(null);
        try {
            canvas.drawColor(Color.BLACK);
            float cw = canvas.getWidth();
            float ch = canvas.getHeight();
            // HyperOS sizes the buffer 640x480 (SurfaceHolder.setFixedSize) for a portrait 3:4 view: its native face
            // HAL queues landscape camera frames with a rotating buffer transform, which a Canvas cannot set, so the
            // compositor stretched this drawing unevenly (the circle came out as a tall ellipse). The drawing is done
            // in a portrait ch x cw space mapped onto the buffer; the compositor's stretch undoes the mapping.
            if (cw > ch && SystemProperties.getBoolean("debug.hyos.face_preview.portrait", true)) {
                canvas.scale(cw / ch, ch / cw);
                float swapped = cw;
                cw = ch;
                ch = swapped;
            }
            if (circle > 0) {
                Path clip = new Path();
                clip.addCircle(cw / 2f, ch / 2f, Math.min(cw, ch) * circle / 100f, Path.Direction.CW);
                canvas.clipPath(clip);
            }
            boolean swap = rotation % 180 != 0;
            float bw = swap ? height : width;
            float bh = swap ? width : height;
            float scale = Math.max(cw / bw, ch / bh);
            Matrix matrix = new Matrix();
            matrix.postTranslate(-width / 2f, -height / 2f);
            matrix.postRotate(rotation);
            matrix.postScale(mirror ? -scale : scale, scale);
            matrix.postTranslate(cw / 2f, ch / 2f);
            canvas.drawBitmap(bitmap, matrix, new Paint(Paint.FILTER_BITMAP_FLAG));
        } finally {
            surface.unlockCanvasAndPost(canvas);
            bitmap.recycle();
        }
    }

    /** NV21 (NV12 with swapUv; or a bare luma plane) to ARGB; null for a layout this code does not know. */
    private static int[] toArgb(byte[] data, int width, int height, int format, boolean swapUv) {
        int vOffset = swapUv ? 1 : 0;
        int uOffset = swapUv ? 0 : 1;
        int pixels = width * height;
        int[] out = new int[pixels];
        if (data.length >= pixels * 3 / 2 && (format == FORMAT_NV21 || data.length < pixels * 2)) {
            for (int y = 0; y < height; y++) {
                int uv = pixels + (y >> 1) * width;
                for (int x = 0; x < width; x++) {
                    int l = (data[y * width + x] & 0xff) - 16;
                    if (l < 0) l = 0;
                    int i = uv + (x & ~1);
                    int v = (data[i + vOffset] & 0xff) - 128;
                    int u = (data[i + uOffset] & 0xff) - 128;
                    int y1192 = 1192 * l;
                    int r = clamp(y1192 + 1634 * v);
                    int g = clamp(y1192 - 833 * v - 400 * u);
                    int b = clamp(y1192 + 2066 * u);
                    out[y * width + x] = 0xff000000 | (r << 16) | (g << 8) | b;
                }
            }
            return out;
        }
        if (data.length >= pixels && data.length < pixels * 3 / 2) {
            for (int i = 0; i < pixels; i++) {
                int l = data[i] & 0xff;
                out[i] = 0xff000000 | (l << 16) | (l << 8) | l;
            }
            return out;
        }
        if (data.length >= pixels * 4) {
            for (int i = 0; i < pixels; i++) {
                int p = i * 4;
                out[i] = 0xff000000 | ((data[p] & 0xff) << 16) | ((data[p + 1] & 0xff) << 8) | (data[p + 2] & 0xff);
            }
            return out;
        }
        return null;
    }

    private static int clamp(int value) {
        value >>= 10;
        return value < 0 ? 0 : (value > 255 ? 255 : value);
    }

    private static byte[] toArray(ArrayList<Byte> list) {
        if (list == null) return null;
        byte[] out = new byte[list.size()];
        for (int i = 0; i < out.length; i++) out[i] = list.get(i);
        return out;
    }

    /** ISehBiometricsFaceClientCallback in front of the AOSP HIDL callback converter. */
    static final class Callback extends HwBinder {
        private final HwBinder mBase;

        Callback(HwBinder base) {
            mBase = base;
        }

        @Override
        public IHwInterface queryLocalInterface(String descriptor) {
            return null;
        }

        @Override
        public void onTransact(int code, HwParcel request, HwParcel reply, int flags) throws RemoteException {
            switch (code) {
                case ON_ENROLL_RESULT: {
                    request.enforceInterface(CALLBACK);
                    long deviceId = request.readInt64();
                    int faceId = request.readInt32();
                    int userId = request.readInt32();
                    int remaining = request.readInt32();
                    IBiometricsFaceClientCallback base = (IBiometricsFaceClientCallback) mBase;
                    if (!sInFrameSent) {
                        sInFrameSent = true;
                        base.onAcquired(deviceId, userId, FACE_ACQUIRED_VENDOR, MI_FACE_IN_FRAME);
                    }
                    // HyperOS takes any enrollment progress as the end of the enrollment: it fills its ring, shows
                    // the success screen and cancels the enrollment. Only the last result goes through.
                    if (remaining > 0) return;
                    sInFrameSent = false;
                    base.onEnrollResult(deviceId, faceId, userId, remaining);
                    return;
                }
                case ON_ERROR: {
                    request.enforceInterface(CALLBACK);
                    long deviceId = request.readInt64();
                    int userId = request.readInt32();
                    int error = request.readInt32();
                    int vendorCode = request.readInt32();
                    sInFrameSent = false;
                    ((IBiometricsFaceClientCallback) mBase).onError(deviceId, userId, error, vendorCode);
                    return;
                }
                case SEH_ON_PREVIEW_UPDATED: {
                    request.enforceInterface(SEH_CALLBACK);
                    byte[] data = toArray(request.readInt8Vector());
                    int width = request.readInt32();
                    int height = request.readInt32();
                    int format = request.readInt32();
                    int orientation = request.readInt32();
                    reply.writeStatus(0);
                    reply.send();
                    onPreview(data, width, height, format, orientation);
                    return;
                }
                case SEH_ON_PREVIEW_FRAME: {
                    request.enforceInterface(SEH_CALLBACK);
                    HidlMemory memory = request.readHidlMemory();
                    int width = request.readInt32();
                    int height = request.readInt32();
                    int format = request.readInt32();
                    int orientation = request.readInt32();
                    byte[] data = null;
                    try {
                        data = HidlMemoryUtil.hidlMemoryToByteArray(memory);
                    } finally {
                        try {
                            memory.close();
                        } catch (Exception e) {
                            // nothing to release
                        }
                    }
                    reply.writeStatus(0);
                    reply.send();
                    onPreview(data, width, height, format, orientation);
                    return;
                }
                case SEH_ON_AUTHENTICATED: {
                    request.enforceInterface(SEH_CALLBACK);
                    long deviceId = request.readInt64();
                    int faceId = request.readInt32();
                    int userId = request.readInt32();
                    ArrayList<Byte> token = request.readInt8Vector();
                    request.readInt8Vector();
                    ((IBiometricsFaceClientCallback) mBase).onAuthenticated(deviceId, faceId, userId, token);
                    return;
                }
                case INTERFACE_CHAIN: {
                    request.enforceInterface(BASE);
                    ArrayList<String> chain = new ArrayList<String>();
                    chain.add(SEH_CALLBACK);
                    chain.add(CALLBACK);
                    chain.add(BASE);
                    reply.writeStatus(0);
                    reply.writeStringVector(chain);
                    reply.send();
                    return;
                }
                case INTERFACE_DESCRIPTOR: {
                    request.enforceInterface(BASE);
                    reply.writeStatus(0);
                    reply.writeString(SEH_CALLBACK);
                    reply.send();
                    return;
                }
                default:
                    mBase.onTransact(code, request, reply, flags);
            }
        }
    }
}
