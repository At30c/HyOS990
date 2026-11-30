.class public Lhyos/SehTest;
.super Ljava/lang/Object;

# Isolated test: sends sehRequest(cmd, param, empty vec<uint8>) to the Samsung fingerprint
# HAL over HwBinder (transaction 11 of ISehBiometricsFingerprint@3.0).
.method public static main([Ljava/lang/String;)V
    .locals 8

    const/4 v0, 0x0
    aget-object v0, p0, v0
    invoke-static {v0}, Ljava/lang/Integer;->parseInt(Ljava/lang/String;)I
    move-result v1
    const/4 v0, 0x1
    aget-object v0, p0, v0
    invoke-static {v0}, Ljava/lang/Integer;->parseInt(Ljava/lang/String;)I
    move-result v2

    const-string v3, "vendor.samsung.hardware.biometrics.fingerprint@3.0::ISehBiometricsFingerprint"
    const-string v4, "default"
    invoke-static {v3, v4}, Landroid/os/HwBinder;->getService(Ljava/lang/String;Ljava/lang/String;)Landroid/os/IHwBinder;
    move-result-object v4

    new-instance v5, Landroid/os/HwParcel;
    invoke-direct {v5}, Landroid/os/HwParcel;-><init>()V
    invoke-virtual {v5, v3}, Landroid/os/HwParcel;->writeInterfaceToken(Ljava/lang/String;)V
    invoke-virtual {v5, v1}, Landroid/os/HwParcel;->writeInt32(I)V
    invoke-virtual {v5, v2}, Landroid/os/HwParcel;->writeInt32(I)V
    new-instance v6, Ljava/util/ArrayList;
    invoke-direct {v6}, Ljava/util/ArrayList;-><init>()V
    invoke-virtual {v5, v6}, Landroid/os/HwParcel;->writeInt8Vector(Ljava/util/ArrayList;)V

    new-instance v6, Landroid/os/HwParcel;
    invoke-direct {v6}, Landroid/os/HwParcel;-><init>()V
    const/16 v7, 0xb
    const/4 v0, 0x0
    invoke-interface {v4, v7, v5, v6, v0}, Landroid/os/IHwBinder;->transact(ILandroid/os/HwParcel;Landroid/os/HwParcel;I)V
    invoke-virtual {v6}, Landroid/os/HwParcel;->verifySuccess()V
    invoke-virtual {v6}, Landroid/os/HwParcel;->readInt32()I
    move-result v7
    invoke-virtual {v5}, Landroid/os/HwParcel;->releaseTemporaryStorage()V

    sget-object v0, Ljava/lang/System;->out:Ljava/io/PrintStream;
    new-instance v3, Ljava/lang/StringBuilder;
    invoke-direct {v3}, Ljava/lang/StringBuilder;-><init>()V
    const-string v4, "sehRequest result="
    invoke-virtual {v3, v4}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;
    invoke-virtual {v3, v7}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;
    invoke-virtual {v3}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;
    move-result-object v3
    invoke-virtual {v0, v3}, Ljava/io/PrintStream;->println(Ljava/lang/String;)V
    return-void
.end method
