.class public final Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;
.super Ljava/lang/Object;
.source "HyosSehFace.java"


# annotations
.annotation system Ldalvik/annotation/MemberClasses;
    value = {
        Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;
    }
.end annotation


# static fields
.field private static final BASE:Ljava/lang/String; = "android.hidl.base@1.0::IBase"

.field private static final CALLBACK:Ljava/lang/String; = "android.hardware.biometrics.face@1.0::IBiometricsFaceClientCallback"

.field private static final FACE_ACQUIRED_VENDOR:I = 0x16

.field private static final FORMAT_NV21:I = 0x11

.field private static final INTERFACE_CHAIN:I = 0xf43484e

.field private static final INTERFACE_DESCRIPTOR:I = 0xf445343

.field private static final MI_FACE_IN_FRAME:I = 0x13

.field private static final ON_ENROLL_RESULT:I = 0x1

.field private static final ON_ERROR:I = 0x4

.field private static final SEH_CALLBACK:Ljava/lang/String; = "vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFaceClientCallback"

.field private static final SEH_FACE:Ljava/lang/String; = "vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFace"

.field private static final SEH_ON_AUTHENTICATED:I = 0x9

.field private static final SEH_ON_PREVIEW_FRAME:I = 0xa

.field private static final SEH_ON_PREVIEW_UPDATED:I = 0x8

.field private static final SEH_SET_CALLBACK:I = 0xf

.field private static final TAG:Ljava/lang/String; = "HyosSehFace"

.field private static sBusy:Z

.field private static sFormatLogged:Z

.field private static sHandler:Landroid/os/Handler;

.field private static volatile sInFrameSent:Z

.field private static final sLock:Ljava/lang/Object;

.field private static volatile sSurface:Landroid/view/Surface;


# direct methods
.method static bridge synthetic -$$Nest$sfgetsInFrameSent()Z
    .locals 1

    sget-boolean v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sInFrameSent:Z

    return v0
.end method

.method static bridge synthetic -$$Nest$sfgetsLock()Ljava/lang/Object;
    .locals 1

    sget-object v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sLock:Ljava/lang/Object;

    return-object v0
.end method

.method static bridge synthetic -$$Nest$sfputsBusy(Z)V
    .locals 0

    sput-boolean p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sBusy:Z

    return-void
.end method

.method static bridge synthetic -$$Nest$sfputsInFrameSent(Z)V
    .locals 0

    sput-boolean p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sInFrameSent:Z

    return-void
.end method

.method static bridge synthetic -$$Nest$smdraw(Landroid/view/Surface;[BIIII)V
    .locals 0

    invoke-static/range {p0 .. p5}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->draw(Landroid/view/Surface;[BIIII)V

    return-void
.end method

.method static bridge synthetic -$$Nest$smtoArray(Ljava/util/ArrayList;)[B
    .locals 0

    invoke-static {p0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->toArray(Ljava/util/ArrayList;)[B

    move-result-object p0

    return-object p0
.end method

.method static constructor <clinit>()V
    .locals 1

    .line 74
    new-instance v0, Ljava/lang/Object;

    invoke-direct {v0}, Ljava/lang/Object;-><init>()V

    sput-object v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sLock:Ljava/lang/Object;

    return-void
.end method

.method private constructor <init>()V
    .locals 0

    .line 81
    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    return-void
.end method

.method private static clamp(I)I
    .locals 1

    shr-int/lit8 p0, p0, 0xa

    const/16 v0, 0xff

    if-gez p0, :cond_0

    const/4 p0, 0x0

    goto :goto_0

    :cond_0
    if-le p0, v0, :cond_1

    move p0, v0

    :cond_1
    :goto_0
    return p0
.end method

.method private static draw(Landroid/view/Surface;[BIIII)V
    .locals 18

    move-object/from16 v1, p0

    move-object/from16 v0, p1

    move/from16 v2, p2

    move/from16 v3, p3

    move/from16 v4, p4

    move/from16 v5, p5

    .line 148
    sget-boolean v6, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sFormatLogged:Z

    const/4 v7, 0x1

    if-nez v6, :cond_0

    .line 149
    sput-boolean v7, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sFormatLogged:Z

    .line 150
    array-length v6, v0

    new-instance v8, Ljava/lang/StringBuilder;

    invoke-direct {v8}, Ljava/lang/StringBuilder;-><init>()V

    const-string v9, "Preview "

    invoke-virtual {v8, v9}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v8

    invoke-virtual {v8, v2}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v8

    const-string v9, "x"

    invoke-virtual {v8, v9}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v8

    invoke-virtual {v8, v3}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v8

    const-string v9, " format "

    invoke-virtual {v8, v9}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v8

    invoke-virtual {v8, v4}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v8

    const-string v9, " orientation "

    invoke-virtual {v8, v9}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v8

    invoke-virtual {v8, v5}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v8

    const-string v9, " bytes "

    invoke-virtual {v8, v9}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v8

    invoke-virtual {v8, v6}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v6

    invoke-virtual {v6}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v6

    const-string v8, "HyosSehFace"

    invoke-static {v8, v6}, Landroid/util/Slog;->i(Ljava/lang/String;Ljava/lang/String;)I

    :cond_0
    const-string v6, "debug.hyos.face_preview.swap_uv"

    const/4 v8, 0x0

    .line 153
    invoke-static {v6, v8}, Landroid/os/SystemProperties;->getBoolean(Ljava/lang/String;Z)Z

    move-result v6

    .line 154
    invoke-static {v0, v2, v3, v4, v6}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->toArgb([BIIIZ)[I

    move-result-object v0

    if-eqz v0, :cond_8

    .line 155
    invoke-virtual/range {p0 .. p0}, Landroid/view/Surface;->isValid()Z

    move-result v4

    if-nez v4, :cond_1

    goto/16 :goto_4

    .line 156
    :cond_1
    sget-object v4, Landroid/graphics/Bitmap$Config;->ARGB_8888:Landroid/graphics/Bitmap$Config;

    invoke-static {v0, v2, v3, v4}, Landroid/graphics/Bitmap;->createBitmap([IIILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;

    move-result-object v4

    const-string v0, "debug.hyos.face_preview.rotation"

    .line 157
    invoke-static {v0, v5}, Landroid/os/SystemProperties;->getInt(Ljava/lang/String;I)I

    move-result v0

    const-string v5, "debug.hyos.face_preview.mirror"

    .line 158
    invoke-static {v5, v7}, Landroid/os/SystemProperties;->getBoolean(Ljava/lang/String;Z)Z

    move-result v5

    const/16 v6, 0x2b

    const-string v9, "debug.hyos.face_preview.circle"

    .line 162
    invoke-static {v9, v6}, Landroid/os/SystemProperties;->getInt(Ljava/lang/String;I)I

    move-result v6

    const/4 v9, 0x0

    .line 163
    invoke-virtual {v1, v9}, Landroid/view/Surface;->lockCanvas(Landroid/graphics/Rect;)Landroid/graphics/Canvas;

    move-result-object v9

    const/high16 v10, -0x1000000

    .line 165
    :try_start_0
    invoke-virtual {v9, v10}, Landroid/graphics/Canvas;->drawColor(I)V

    .line 166
    invoke-virtual {v9}, Landroid/graphics/Canvas;->getWidth()I

    move-result v10

    int-to-float v10, v10

    .line 167
    invoke-virtual {v9}, Landroid/graphics/Canvas;->getHeight()I

    move-result v11

    int-to-float v11, v11

    cmpl-float v12, v10, v11

    if-lez v12, :cond_2

    const-string v12, "debug.hyos.face_preview.portrait"

    .line 172
    invoke-static {v12, v7}, Landroid/os/SystemProperties;->getBoolean(Ljava/lang/String;Z)Z

    move-result v12

    if-eqz v12, :cond_2

    div-float v12, v10, v11

    div-float v13, v11, v10

    .line 173
    invoke-virtual {v9, v12, v13}, Landroid/graphics/Canvas;->scale(FF)V

    move/from16 v17, v11

    move v11, v10

    move/from16 v10, v17

    :cond_2
    const/high16 v12, 0x40000000    # 2.0f

    if-lez v6, :cond_3

    .line 179
    new-instance v13, Landroid/graphics/Path;

    invoke-direct {v13}, Landroid/graphics/Path;-><init>()V

    div-float v14, v10, v12

    div-float v15, v11, v12

    .line 180
    invoke-static {v10, v11}, Ljava/lang/Math;->min(FF)F

    move-result v16

    int-to-float v6, v6

    mul-float v16, v16, v6

    const/high16 v6, 0x42c80000    # 100.0f

    div-float v6, v16, v6

    sget-object v7, Landroid/graphics/Path$Direction;->CW:Landroid/graphics/Path$Direction;

    invoke-virtual {v13, v14, v15, v6, v7}, Landroid/graphics/Path;->addCircle(FFFLandroid/graphics/Path$Direction;)V

    .line 181
    invoke-virtual {v9, v13}, Landroid/graphics/Canvas;->clipPath(Landroid/graphics/Path;)Z

    .line 183
    :cond_3
    rem-int/lit16 v6, v0, 0xb4

    if-eqz v6, :cond_4

    const/4 v7, 0x1

    goto :goto_0

    :cond_4
    move v7, v8

    :goto_0
    if-eqz v7, :cond_5

    int-to-float v6, v3

    goto :goto_1

    :cond_5
    int-to-float v6, v2

    :goto_1
    if-eqz v7, :cond_6

    int-to-float v7, v2

    goto :goto_2

    :cond_6
    int-to-float v7, v3

    :goto_2
    div-float v6, v10, v6

    div-float v7, v11, v7

    .line 186
    invoke-static {v6, v7}, Ljava/lang/Math;->max(FF)F

    move-result v6

    .line 187
    new-instance v7, Landroid/graphics/Matrix;

    invoke-direct {v7}, Landroid/graphics/Matrix;-><init>()V

    neg-int v2, v2

    int-to-float v2, v2

    div-float/2addr v2, v12

    neg-int v3, v3

    int-to-float v3, v3

    div-float/2addr v3, v12

    .line 188
    invoke-virtual {v7, v2, v3}, Landroid/graphics/Matrix;->postTranslate(FF)Z

    int-to-float v0, v0

    .line 189
    invoke-virtual {v7, v0}, Landroid/graphics/Matrix;->postRotate(F)Z

    if-eqz v5, :cond_7

    neg-float v0, v6

    goto :goto_3

    :cond_7
    move v0, v6

    .line 190
    :goto_3
    invoke-virtual {v7, v0, v6}, Landroid/graphics/Matrix;->postScale(FF)Z

    div-float/2addr v10, v12

    div-float/2addr v11, v12

    .line 191
    invoke-virtual {v7, v10, v11}, Landroid/graphics/Matrix;->postTranslate(FF)Z

    .line 192
    new-instance v0, Landroid/graphics/Paint;

    const/4 v2, 0x2

    invoke-direct {v0, v2}, Landroid/graphics/Paint;-><init>(I)V

    invoke-virtual {v9, v4, v7, v0}, Landroid/graphics/Canvas;->drawBitmap(Landroid/graphics/Bitmap;Landroid/graphics/Matrix;Landroid/graphics/Paint;)V
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 194
    invoke-virtual {v1, v9}, Landroid/view/Surface;->unlockCanvasAndPost(Landroid/graphics/Canvas;)V

    .line 195
    invoke-virtual {v4}, Landroid/graphics/Bitmap;->recycle()V

    return-void

    :catchall_0
    move-exception v0

    .line 194
    invoke-virtual {v1, v9}, Landroid/view/Surface;->unlockCanvasAndPost(Landroid/graphics/Canvas;)V

    .line 195
    invoke-virtual {v4}, Landroid/graphics/Bitmap;->recycle()V

    .line 196
    throw v0

    :cond_8
    :goto_4
    return-void
.end method

.method static onPreview([BIIII)V
    .locals 9

    .line 120
    sget-object v1, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sSurface:Landroid/view/Surface;

    if-eqz v1, :cond_3

    if-eqz p0, :cond_3

    if-lez p1, :cond_3

    if-gtz p2, :cond_0

    goto :goto_0

    .line 122
    :cond_0
    sget-object v0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sLock:Ljava/lang/Object;

    monitor-enter v0

    .line 123
    :try_start_0
    sget-boolean v2, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sBusy:Z

    if-eqz v2, :cond_1

    monitor-exit v0

    return-void

    :cond_1
    const/4 v2, 0x1

    .line 124
    sput-boolean v2, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sBusy:Z

    .line 125
    sget-object v2, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sHandler:Landroid/os/Handler;

    if-nez v2, :cond_2

    .line 126
    new-instance v2, Landroid/os/HandlerThread;

    const-string v3, "HyosFacePreview"

    invoke-direct {v2, v3}, Landroid/os/HandlerThread;-><init>(Ljava/lang/String;)V

    .line 127
    invoke-virtual {v2}, Landroid/os/HandlerThread;->start()V

    .line 128
    new-instance v3, Landroid/os/Handler;

    invoke-virtual {v2}, Landroid/os/HandlerThread;->getLooper()Landroid/os/Looper;

    move-result-object v2

    invoke-direct {v3, v2}, Landroid/os/Handler;-><init>(Landroid/os/Looper;)V

    sput-object v3, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sHandler:Landroid/os/Handler;

    .line 130
    :cond_2
    monitor-exit v0
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 131
    sget-object v7, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sHandler:Landroid/os/Handler;

    new-instance v8, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;

    move-object v0, v8

    move-object v2, p0

    move v3, p1

    move v4, p2

    move v5, p3

    move v6, p4

    invoke-direct/range {v0 .. v6}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;-><init>(Landroid/view/Surface;[BIIII)V

    invoke-virtual {v7, v8}, Landroid/os/Handler;->post(Ljava/lang/Runnable;)Z

    return-void

    :catchall_0
    move-exception p0

    .line 130
    :try_start_1
    monitor-exit v0
    :try_end_1
    .catchall {:try_start_1 .. :try_end_1} :catchall_0

    throw p0

    :cond_3
    :goto_0
    return-void
.end method

.method public static setCallback(Landroid/hardware/biometrics/face/V1_0/IBiometricsFace;Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;)Landroid/hardware/biometrics/face/V1_0/OptionalUint64;
    .locals 6
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Landroid/os/RemoteException;
        }
    .end annotation

    const-string v0, "HyosSehFace"

    .line 87
    instance-of v1, p1, Landroid/os/HwBinder;

    if-eqz v1, :cond_0

    .line 88
    new-instance v1, Landroid/os/HwParcel;

    invoke-direct {v1}, Landroid/os/HwParcel;-><init>()V

    .line 90
    :try_start_0
    new-instance v2, Landroid/os/HwParcel;

    invoke-direct {v2}, Landroid/os/HwParcel;-><init>()V

    const-string v3, "vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFace"

    .line 91
    invoke-virtual {v2, v3}, Landroid/os/HwParcel;->writeInterfaceToken(Ljava/lang/String;)V

    .line 92
    new-instance v3, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;

    move-object v4, p1

    check-cast v4, Landroid/os/HwBinder;

    invoke-direct {v3, v4}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$Callback;-><init>(Landroid/os/HwBinder;)V

    invoke-virtual {v2, v3}, Landroid/os/HwParcel;->writeStrongBinder(Landroid/os/IHwBinder;)V

    .line 93
    invoke-interface {p0}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFace;->asBinder()Landroid/os/IHwBinder;

    move-result-object v3

    const/16 v4, 0xf

    const/4 v5, 0x0

    invoke-interface {v3, v4, v2, v1, v5}, Landroid/os/IHwBinder;->transact(ILandroid/os/HwParcel;Landroid/os/HwParcel;I)V

    .line 94
    invoke-virtual {v1}, Landroid/os/HwParcel;->verifySuccess()V

    .line 95
    invoke-virtual {v2}, Landroid/os/HwParcel;->releaseTemporaryStorage()V

    .line 96
    new-instance v2, Landroid/hardware/biometrics/face/V1_0/OptionalUint64;

    invoke-direct {v2}, Landroid/hardware/biometrics/face/V1_0/OptionalUint64;-><init>()V

    .line 97
    invoke-virtual {v2, v1}, Landroid/hardware/biometrics/face/V1_0/OptionalUint64;->readFromParcel(Landroid/os/HwParcel;)V

    const-string v3, "Samsung face callback registered (enrollment preview on)"

    .line 98
    invoke-static {v0, v3}, Landroid/util/Slog;->i(Ljava/lang/String;Ljava/lang/String;)I
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 103
    invoke-virtual {v1}, Landroid/os/HwParcel;->release()V

    return-object v2

    :catchall_0
    move-exception v2

    :try_start_1
    const-string v3, "sehSetCallback failed, using setCallback"

    .line 101
    invoke-static {v0, v3, v2}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I
    :try_end_1
    .catchall {:try_start_1 .. :try_end_1} :catchall_1

    .line 103
    invoke-virtual {v1}, Landroid/os/HwParcel;->release()V

    goto :goto_0

    :catchall_1
    move-exception p0

    invoke-virtual {v1}, Landroid/os/HwParcel;->release()V

    .line 104
    throw p0

    .line 106
    :cond_0
    :goto_0
    invoke-interface {p0, p1}, Landroid/hardware/biometrics/face/V1_0/IBiometricsFace;->setCallback(Landroid/hardware/biometrics/face/V1_0/IBiometricsFaceClientCallback;)Landroid/hardware/biometrics/face/V1_0/OptionalUint64;

    move-result-object p0

    return-object p0
.end method

.method public static setPreviewSurface(Landroid/view/Surface;)V
    .locals 1

    .line 111
    sput-object p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sSurface:Landroid/view/Surface;

    if-eqz p0, :cond_0

    const/4 p0, 0x0

    .line 113
    sput-boolean p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->sInFrameSent:Z

    const-string p0, "HyosSehFace"

    const-string v0, "Enrollment preview surface set"

    .line 114
    invoke-static {p0, v0}, Landroid/util/Slog;->i(Ljava/lang/String;Ljava/lang/String;)I

    :cond_0
    return-void
.end method

.method private static toArgb([BIIIZ)[I
    .locals 16

    move-object/from16 v0, p0

    move/from16 v1, p1

    move/from16 v2, p2

    xor-int/lit8 v3, p4, 0x1

    mul-int v4, v1, v2

    .line 204
    new-array v5, v4, [I

    .line 205
    array-length v6, v0

    mul-int/lit8 v7, v4, 0x3

    div-int/lit8 v7, v7, 0x2

    const/high16 v8, -0x1000000

    if-lt v6, v7, :cond_4

    const/16 v6, 0x11

    move/from16 v10, p3

    if-eq v10, v6, :cond_0

    array-length v6, v0

    mul-int/lit8 v10, v4, 0x2

    if-ge v6, v10, :cond_4

    :cond_0
    const/4 v6, 0x0

    :goto_0
    if-ge v6, v2, :cond_3

    shr-int/lit8 v7, v6, 0x1

    mul-int/2addr v7, v1

    add-int/2addr v7, v4

    const/4 v10, 0x0

    :goto_1
    if-ge v10, v1, :cond_2

    mul-int v11, v6, v1

    add-int/2addr v11, v10

    .line 209
    aget-byte v12, v0, v11

    and-int/lit16 v12, v12, 0xff

    add-int/lit8 v12, v12, -0x10

    if-gez v12, :cond_1

    const/4 v12, 0x0

    :cond_1
    and-int/lit8 v13, v10, -0x2

    add-int/2addr v13, v7

    add-int v14, v13, p4

    .line 212
    aget-byte v14, v0, v14

    and-int/lit16 v14, v14, 0xff

    add-int/lit8 v14, v14, -0x80

    add-int/2addr v13, v3

    .line 213
    aget-byte v13, v0, v13

    and-int/lit16 v13, v13, 0xff

    add-int/lit8 v13, v13, -0x80

    mul-int/lit16 v12, v12, 0x4a8

    mul-int/lit16 v15, v14, 0x662

    add-int/2addr v15, v12

    .line 215
    invoke-static {v15}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->clamp(I)I

    move-result v15

    mul-int/lit16 v14, v14, 0x341

    sub-int v14, v12, v14

    mul-int/lit16 v9, v13, 0x190

    sub-int/2addr v14, v9

    .line 216
    invoke-static {v14}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->clamp(I)I

    move-result v9

    mul-int/lit16 v13, v13, 0x812

    add-int/2addr v12, v13

    .line 217
    invoke-static {v12}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->clamp(I)I

    move-result v12

    shl-int/lit8 v13, v15, 0x10

    or-int/2addr v13, v8

    shl-int/lit8 v9, v9, 0x8

    or-int/2addr v9, v13

    or-int/2addr v9, v12

    .line 218
    aput v9, v5, v11

    add-int/lit8 v10, v10, 0x1

    goto :goto_1

    :cond_2
    add-int/lit8 v6, v6, 0x1

    goto :goto_0

    :cond_3
    return-object v5

    .line 223
    :cond_4
    array-length v1, v0

    if-lt v1, v4, :cond_6

    array-length v1, v0

    if-ge v1, v7, :cond_6

    const/4 v9, 0x0

    :goto_2
    if-ge v9, v4, :cond_5

    .line 225
    aget-byte v1, v0, v9

    and-int/lit16 v1, v1, 0xff

    shl-int/lit8 v2, v1, 0x10

    or-int/2addr v2, v8

    shl-int/lit8 v3, v1, 0x8

    or-int/2addr v2, v3

    or-int/2addr v1, v2

    .line 226
    aput v1, v5, v9

    add-int/lit8 v9, v9, 0x1

    goto :goto_2

    :cond_5
    return-object v5

    .line 230
    :cond_6
    array-length v1, v0

    mul-int/lit8 v2, v4, 0x4

    if-lt v1, v2, :cond_8

    const/4 v9, 0x0

    :goto_3
    if-ge v9, v4, :cond_7

    mul-int/lit8 v1, v9, 0x4

    .line 233
    aget-byte v2, v0, v1

    and-int/lit16 v2, v2, 0xff

    shl-int/lit8 v2, v2, 0x10

    or-int/2addr v2, v8

    add-int/lit8 v3, v1, 0x1

    aget-byte v3, v0, v3

    and-int/lit16 v3, v3, 0xff

    shl-int/lit8 v3, v3, 0x8

    or-int/2addr v2, v3

    add-int/lit8 v1, v1, 0x2

    aget-byte v1, v0, v1

    and-int/lit16 v1, v1, 0xff

    or-int/2addr v1, v2

    aput v1, v5, v9

    add-int/lit8 v9, v9, 0x1

    goto :goto_3

    :cond_7
    return-object v5

    :cond_8
    const/4 v0, 0x0

    return-object v0
.end method

.method private static toArray(Ljava/util/ArrayList;)[B
    .locals 4
    .annotation system Ldalvik/annotation/Signature;
        value = {
            "(",
            "Ljava/util/ArrayList<",
            "Ljava/lang/Byte;",
            ">;)[B"
        }
    .end annotation

    if-nez p0, :cond_0

    const/4 p0, 0x0

    return-object p0

    .line 247
    :cond_0
    invoke-virtual {p0}, Ljava/util/ArrayList;->size()I

    move-result v0

    new-array v1, v0, [B

    const/4 v2, 0x0

    :goto_0
    if-ge v2, v0, :cond_1

    .line 248
    invoke-virtual {p0, v2}, Ljava/util/ArrayList;->get(I)Ljava/lang/Object;

    move-result-object v3

    check-cast v3, Ljava/lang/Byte;

    invoke-virtual {v3}, Ljava/lang/Byte;->byteValue()B

    move-result v3

    aput-byte v3, v1, v2

    add-int/lit8 v2, v2, 0x1

    goto :goto_0

    :cond_1
    return-object v1
.end method
