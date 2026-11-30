// SPDX-License-Identifier: GPL-3.0-or-later
// Compile-only stub: on the device the real framework class is used.
package android.os;
public interface IHwBinder {
    void transact(int code, HwParcel request, HwParcel reply, int flags) throws RemoteException;
}
