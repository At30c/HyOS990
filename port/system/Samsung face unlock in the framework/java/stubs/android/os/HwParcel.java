package android.os; import java.util.ArrayList; public class HwParcel {
    public HwParcel() { }
    public final void writeInterfaceToken(String s) { } public final void writeStrongBinder(IHwBinder b) { }
    public final void verifySuccess() { } public final void releaseTemporaryStorage() { } public final void release() { }
    public final void enforceInterface(String s) { } public final ArrayList<Byte> readInt8Vector() { return null; }
    public final int readInt32() { return 0; } public final long readInt64() { return 0; }
    public final HidlMemory readHidlMemory() { return null; } public final void writeStatus(int s) { }
    public final void writeStringVector(ArrayList<String> v) { } public final void writeString(String s) { }
    public final void send() { } }
