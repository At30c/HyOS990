.class final Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;
.super Landroid/os/HwBinder;
.source "HyosSehFace.java"


# annotations
.annotation system Ldalvik/annotation/EnclosingClass;
    value = Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;
.end annotation

.annotation system Ldalvik/annotation/InnerClass;
    accessFlags = 0x18
    name = "Callback"
.end annotation


# instance fields
.field private final mBase:Landroid/os/HwBinder;


# direct methods
.method constructor <init>(Landroid/os/HwBinder;)V
    .locals 0

    .line 256
    invoke-direct {p0}, Landroid/os/HwBinder;-><init>()V

    .line 257
    iput-object p1, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;->mBase:Landroid/os/HwBinder;

    return-void
.end method


# virtual methods
.method public onTransact(ILandroid/os/HwParcel;Landroid/os/HwParcel;I)V
    .locals 15
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Landroid/os/RemoteException;
        }
    .end annotation

    move-object v0, p0

    move/from16 v1, p1

    move-object/from16 v2, p2

    move-object/from16 v3, p3

    const/4 v4, 0x1

    const-string v5, "android.hardware.biometrics.face@1.0::IBiometricsFaceClientCallback"

    const/4 v6, 0x0

    if-eq v1, v4, :cond_3

    const/4 v4, 0x4

    if-eq v1, v4, :cond_2

    const v4, 0xf43484e

    const-string v7, "android.hidl.base@1.0::IBase"

    const-string v8, "vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFaceClientCallback"

    if-eq v1, v4, :cond_1

    const v4, 0xf445343

    if-eq v1, v4, :cond_0

    packed-switch v1, :pswitch_data_0

    .line 359
    iget-object v0, v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;->mBase:Landroid/os/HwBinder;

    move/from16 v4, p4

    invoke-virtual {v0, v1, v2, v3, v4}, Landroid/os/HwBinder;->onTransact(ILandroid/os/HwParcel;Landroid/os/HwParcel;I)V

    return-void

    .line 309
    :pswitch_0
    invoke-virtual {v2, v8}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 310
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readHidlMemory()Landroid/os/HidlMemory;

    move-result-object v1

    .line 311
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v0

    .line 312
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v4

    .line 313
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v5

    .line 314
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v2

    .line 317
    :try_start_0
    invoke-static {v1}, Landroid/os/HidlMemoryUtil;->hidlMemoryToByteArray(Landroid/os/HidlMemory;)[B

    move-result-object v7
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 320
    :try_start_1
    invoke-virtual {v1}, Landroid/os/HidlMemory;->close()V
    :try_end_1
    .catch Ljava/lang/Exception; {:try_start_1 .. :try_end_1} :catch_0

    .line 325
    :catch_0
    invoke-virtual {v3, v6}, Landroid/os/HwParcel;->writeStatus(I)V

    .line 326
    invoke-virtual/range {p3 .. p3}, Landroid/os/HwParcel;->send()V

    .line 327
    invoke-static {v7, v0, v4, v5, v2}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->onPreview([BIIII)V

    return-void

    :catchall_0
    move-exception v0

    move-object v2, v0

    .line 320
    :try_start_2
    invoke-virtual {v1}, Landroid/os/HidlMemory;->close()V
    :try_end_2
    .catch Ljava/lang/Exception; {:try_start_2 .. :try_end_2} :catch_1

    .line 324
    :catch_1
    throw v2

    .line 331
    :pswitch_1
    invoke-virtual {v2, v8}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 332
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt64()J

    move-result-wide v4

    .line 333
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v6

    .line 334
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v7

    .line 335
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt8Vector()Ljava/util/ArrayList;

    move-result-object v8

    .line 336
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt8Vector()Ljava/util/ArrayList;

    .line 337
    iget-object v0, v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;->mBase:Landroid/os/HwBinder;

    move-object v3, v0

    check-cast v3, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;

    invoke-interface/range {v3 .. v8}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;->onAuthenticated(JIILjava/util/ArrayList;)V

    return-void

    .line 297
    :pswitch_2
    invoke-virtual {v2, v8}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 298
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt8Vector()Ljava/util/ArrayList;

    move-result-object v0

    invoke-static {v0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$smtoArray(Ljava/util/ArrayList;)[B

    move-result-object v0

    .line 299
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v1

    .line 300
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v4

    .line 301
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v5

    .line 302
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v2

    .line 303
    invoke-virtual {v3, v6}, Landroid/os/HwParcel;->writeStatus(I)V

    .line 304
    invoke-virtual/range {p3 .. p3}, Landroid/os/HwParcel;->send()V

    .line 305
    invoke-static {v0, v1, v4, v5, v2}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->onPreview([BIIII)V

    return-void

    .line 352
    :cond_0
    invoke-virtual {v2, v7}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 353
    invoke-virtual {v3, v6}, Landroid/os/HwParcel;->writeStatus(I)V

    .line 354
    invoke-virtual {v3, v8}, Landroid/os/HwParcel;->writeString(Ljava/lang/String;)V

    .line 355
    invoke-virtual/range {p3 .. p3}, Landroid/os/HwParcel;->send()V

    return-void

    .line 341
    :cond_1
    invoke-virtual {v2, v7}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 342
    new-instance v0, Ljava/util/ArrayList;

    invoke-direct {v0}, Ljava/util/ArrayList;-><init>()V

    .line 343
    invoke-virtual {v0, v8}, Ljava/util/ArrayList;->add(Ljava/lang/Object;)Z

    .line 344
    invoke-virtual {v0, v5}, Ljava/util/ArrayList;->add(Ljava/lang/Object;)Z

    .line 345
    invoke-virtual {v0, v7}, Ljava/util/ArrayList;->add(Ljava/lang/Object;)Z

    .line 346
    invoke-virtual {v3, v6}, Landroid/os/HwParcel;->writeStatus(I)V

    .line 347
    invoke-virtual {v3, v0}, Landroid/os/HwParcel;->writeStringVector(Ljava/util/ArrayList;)V

    .line 348
    invoke-virtual/range {p3 .. p3}, Landroid/os/HwParcel;->send()V

    return-void

    .line 287
    :cond_2
    invoke-virtual {v2, v5}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 288
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt64()J

    move-result-wide v10

    .line 289
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v12

    .line 290
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v13

    .line 291
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v14

    .line 292
    invoke-static {v6}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfputsInFrameSent(Z)V

    .line 293
    iget-object v0, v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;->mBase:Landroid/os/HwBinder;

    move-object v9, v0

    check-cast v9, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;

    invoke-interface/range {v9 .. v14}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;->onError(JIII)V

    return-void

    .line 269
    :cond_3
    invoke-virtual {v2, v5}, Landroid/os/HwParcel;->enforceInterface(Ljava/lang/String;)V

    .line 270
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt64()J

    move-result-wide v7

    .line 271
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v9

    .line 272
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v10

    .line 273
    invoke-virtual/range {p2 .. p2}, Landroid/os/HwParcel;->readInt32()I

    move-result v11

    .line 274
    iget-object v0, v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;->mBase:Landroid/os/HwBinder;

    move-object v12, v0

    check-cast v12, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;

    .line 275
    invoke-static {}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfgetsInFrameSent()Z

    move-result v0

    if-nez v0, :cond_4

    .line 276
    invoke-static {v4}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfputsInFrameSent(Z)V

    const/16 v4, 0x16

    const/16 v5, 0x13

    move-object v0, v12

    move-wide v1, v7

    move v3, v10

    .line 277
    invoke-interface/range {v0 .. v5}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;->onAcquired(JIII)V

    :cond_4
    if-lez v11, :cond_5

    return-void

    .line 282
    :cond_5
    invoke-static {v6}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfputsInFrameSent(Z)V

    move-object v0, v12

    move-wide v1, v7

    move v3, v9

    move v4, v10

    move v5, v11

    .line 283
    invoke-interface/range {v0 .. v5}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;->onEnrollResult(JIII)V

    return-void

    :pswitch_data_0
    .packed-switch 0x8
        :pswitch_2
        :pswitch_1
        :pswitch_0
    .end packed-switch
.end method

.method public queryLocalInterface(Ljava/lang/String;)Landroid/os/IHwInterface;
    .locals 0

    const/4 p0, 0x0

    return-object p0
.end method
