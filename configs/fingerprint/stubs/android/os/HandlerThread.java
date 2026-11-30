// SPDX-License-Identifier: GPL-3.0-or-later
// Compile-only stub: on the device the real framework class is used.
package android.os;
public class HandlerThread extends Thread {
    public HandlerThread(String name, int priority) {}
    public Looper getLooper() { return null; }
}
