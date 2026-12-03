# HyOS990: minimal Binder bridge to the Samsung ISehLights extension.
# The interface and the transaction format derive from the stock SM-G986B services.jar
# and from the "Backport legacy SehLights HAL code" patch by Salvo Giangreco
# <giangrecosalvo9@gmail.com>, GPL-3.0-or-later, in the UN1CA project.
.class public final Lcom/android/server/lights/HyosSehLights;
.super Ljava/lang/Object;
.source "HyosSehLights.java"


# direct methods
.method public static setLightState(Landroid/hardware/light/ILights;ILandroid/hardware/light/HwLightState;I)V
    .locals 5
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Landroid/os/RemoteException;
        }
    .end annotation

    invoke-interface {p0}, Landroid/os/IInterface;->asBinder()Landroid/os/IBinder;

    move-result-object v0

    invoke-interface {v0}, Landroid/os/IBinder;->getExtension()Landroid/os/IBinder;

    move-result-object v0

    if-nez v0, :cond_extension

    # HyOS990: without the Samsung extension (LineageOS lights HAL), use the AOSP call. The raw
    # level goes in flashOnMs, marked by flashOffMs = "HYOS" (LineageOS HAL patch 0002): the
    # 8-bit color alone makes the brightness ramps jump.
    iput p3, p2, Landroid/hardware/light/HwLightState;->flashOnMs:I

    const v1, 0x48594f53

    iput v1, p2, Landroid/hardware/light/HwLightState;->flashOffMs:I

    invoke-interface {p0, p1, p2}, Landroid/hardware/light/ILights;->setLightState(ILandroid/hardware/light/HwLightState;)V

    return-void

    :cond_extension
    invoke-static {}, Landroid/os/Parcel;->obtain()Landroid/os/Parcel;

    move-result-object v1

    invoke-static {}, Landroid/os/Parcel;->obtain()Landroid/os/Parcel;

    move-result-object v2

    :try_start_0
    const-string v3, "vendor.samsung.hardware.light.ISehLights"

    invoke-virtual {v1, v3}, Landroid/os/Parcel;->writeInterfaceToken(Ljava/lang/String;)V

    invoke-virtual {v1, p1}, Landroid/os/Parcel;->writeInt(I)V

    const/4 v3, 0x0

    invoke-virtual {v1, p2, v3}, Landroid/os/Parcel;->writeTypedObject(Landroid/os/Parcelable;I)V

    invoke-virtual {v1, p3}, Landroid/os/Parcel;->writeInt(I)V

    const/4 v4, 0x1

    invoke-interface {v0, v4, v1, v2, v3}, Landroid/os/IBinder;->transact(ILandroid/os/Parcel;Landroid/os/Parcel;I)Z

    move-result p0

    if-nez p0, :cond_transacted

    new-instance p0, Ljava/lang/UnsupportedOperationException;

    const-string p1, "ISehLights.setLightState not implemented"

    invoke-direct {p0, p1}, Ljava/lang/UnsupportedOperationException;-><init>(Ljava/lang/String;)V

    throw p0

    :cond_transacted
    invoke-virtual {v2}, Landroid/os/Parcel;->readException()V
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    invoke-virtual {v2}, Landroid/os/Parcel;->recycle()V

    invoke-virtual {v1}, Landroid/os/Parcel;->recycle()V

    return-void

    :catchall_0
    move-exception p0

    invoke-virtual {v2}, Landroid/os/Parcel;->recycle()V

    invoke-virtual {v1}, Landroid/os/Parcel;->recycle()V

    throw p0
.end method
