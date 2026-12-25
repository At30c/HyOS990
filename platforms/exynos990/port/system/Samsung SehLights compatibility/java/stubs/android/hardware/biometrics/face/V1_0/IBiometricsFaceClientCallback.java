package android.hardware.biometrics.face.V1_0; public interface IBiometricsFaceClientCallback extends android.os.IHwInterface {
    void onEnrollResult(long d, int f, int u, int r) throws android.os.RemoteException;
    void onAuthenticated(long d, int f, int u, java.util.ArrayList<Byte> t) throws android.os.RemoteException;
    void onAcquired(long d, int u, int a, int v) throws android.os.RemoteException;
    void onError(long d, int u, int e, int v) throws android.os.RemoteException; }
