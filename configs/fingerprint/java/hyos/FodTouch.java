// HyOS990: touch test bridge for the Samsung ultrasonic fingerprint.
// Reads the sec_ts touchscreen (/dev/input/event2, coordinates 0..4095) and, when a finger
// enters the sensor area, sends sehRequest(22, 2) to the Samsung HAL; when the last
// finger leaves the area, sends sehRequest(22, 1). This is what the LineageOS Samsung AIDL
// HAL does in onPointerDown/onPointerUp (SEM_REQUEST_TOUCH_EVENT). Diagnostics only.
//
// The (22, 2) is sent with a delay (default 80 ms). In the HAL, this request aborts the wait
// for the sensor interrupt (DeviceWaitAbort). When it arrived in the same millisecond as the
// qbt2000 "Finger Down" interrupt, the wait returned EINTR, the HAL treated it as a capture
// failure and restarted enrollment with the finger down, which the trustlet refused
// (do_enroll_stub 48 -> onError 8/1001). With the delay, the interrupt is read first.
// If the finger leaves before the delay, the (22, 2) is dropped and no (22, 1) is sent.
//
// Credits: codes and touch logic from the LineageOS Samsung fingerprint AIDL HAL (Apache-2.0).
package hyos;

import android.os.HwBinder;
import android.os.HwParcel;
import android.os.IHwBinder;
import java.io.FileInputStream;
import java.util.ArrayList;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;

public final class FodTouch {
    static final String IFACE = "vendor.samsung.hardware.biometrics.fingerprint@3.0::ISehBiometricsFingerprint";
    // Center of the Samsung SemUdfpsHelper (720, 2481) and margin around the 186 px icon.
    static int cx = 720, cy = 2481, radius = 140, delayMs = 80;
    static final int SLOTS = 10;
    // A single thread sends all requests, preserving the down/up order.
    static final ScheduledExecutorService queue = Executors.newSingleThreadScheduledExecutor();
    static volatile boolean downSent = false;

    static int request(int cmd, int param) throws Exception {
        IHwBinder hal = HwBinder.getService(IFACE, "default");
        HwParcel req = new HwParcel();
        req.writeInterfaceToken(IFACE);
        req.writeInt32(cmd);
        req.writeInt32(param);
        req.writeInt8Vector(new ArrayList<Byte>());
        HwParcel rep = new HwParcel();
        hal.transact(11, req, rep, 0);
        rep.verifySuccess();
        int r = rep.readInt32();
        req.releaseTemporaryStorage();
        return r;
    }

    static void send(int param) {
        try {
            int r = request(22, param);
            if (param == 2) downSent = true; else downSent = false;
            System.out.println(System.currentTimeMillis() + " " + (param == 2 ? "finger down (22,2)" : "finger up (22,1)") + " result=" + r);
        } catch (Exception e) {
            System.out.println(System.currentTimeMillis() + " error in (22," + param + "): " + e);
        }
    }

    public static void main(String[] args) throws Exception {
        if (args.length >= 3) { cx = Integer.parseInt(args[0]); cy = Integer.parseInt(args[1]); radius = Integer.parseInt(args[2]); }
        if (args.length >= 4) delayMs = Integer.parseInt(args[3]);
        int[] id = new int[SLOTS], x = new int[SLOTS], y = new int[SLOTS];
        for (int i = 0; i < SLOTS; i++) id[i] = -1;
        int slot = 0;
        boolean inArea = false;
        ScheduledFuture<?> pending = null;
        byte[] ev = new byte[24]; // 64-bit struct input_event: timeval(16) type(2) code(2) value(4)
        System.out.println("FodTouch: area " + cx + "," + cy + " radius " + radius + " delay " + delayMs + " ms");
        try (FileInputStream in = new FileInputStream("/dev/input/event2")) {
            while (true) {
                int read = 0;
                while (read < 24) { int n = in.read(ev, read, 24 - read); if (n < 0) return; read += n; }
                int type = (ev[16] & 0xff) | (ev[17] & 0xff) << 8;
                int code = (ev[18] & 0xff) | (ev[19] & 0xff) << 8;
                int value = (ev[20] & 0xff) | (ev[21] & 0xff) << 8 | (ev[22] & 0xff) << 16 | (ev[23] & 0xff) << 24;
                if (type == 3) { // EV_ABS
                    if (code == 0x2f) slot = Math.max(0, Math.min(SLOTS - 1, value));
                    else if (code == 0x39) id[slot] = value;
                    else if (code == 0x35) x[slot] = value * 1440 / 4096;
                    else if (code == 0x36) y[slot] = value * 3200 / 4096;
                } else if (type == 0 && code == 0) { // SYN_REPORT
                    boolean now = false;
                    for (int i = 0; i < SLOTS; i++) {
                        if (id[i] >= 0 && Math.abs(x[i] - cx) <= radius && Math.abs(y[i] - cy) <= radius) now = true;
                    }
                    if (now == inArea) continue;
                    inArea = now;
                    if (now) {
                        pending = queue.schedule(() -> send(2), delayMs, TimeUnit.MILLISECONDS);
                    } else if (pending != null && pending.cancel(false)) {
                        System.out.println(System.currentTimeMillis() + " short touch, (22,2) dropped");
                    } else {
                        queue.execute(() -> { if (downSent) send(1); });
                    }
                }
            }
        }
    }
}
