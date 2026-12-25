package android.os; public abstract class HwBinder implements IHwBinder {
    public HwBinder() { }
    public final void transact(int code, HwParcel request, HwParcel reply, int flags) throws RemoteException { }
    public abstract void onTransact(int code, HwParcel request, HwParcel reply, int flags) throws RemoteException; }
