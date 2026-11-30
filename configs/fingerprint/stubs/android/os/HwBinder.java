// SPDX-License-Identifier: GPL-3.0-or-later
// Compile-only stub: on the device the real framework class is used.
package android.os;
public abstract class HwBinder implements IHwBinder {
    public static IHwBinder getService(String iface, String name) throws RemoteException { throw new RuntimeException(); }
}
