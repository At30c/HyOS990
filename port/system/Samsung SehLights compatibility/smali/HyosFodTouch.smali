.class public final Lcom/android/server/power/HyosFodTouch;
.super Ljava/lang/Object;
.source "HyosFodTouch.java"

# interfaces
.implements Ljava/lang/Runnable;


# annotations
.annotation system Ldalvik/annotation/MemberClasses;
    value = {
        Lcom/android/server/power/HyosFodTouch$Action;
    }
.end annotation


# static fields
.field private static final CX:I = 0x2d0

.field private static final CY:I = 0x9b1

.field private static final DELAY_MS:I = 0x50

.field private static final IFACE:Ljava/lang/String; = "vendor.samsung.hardware.biometrics.fingerprint@3.0::ISehBiometricsFingerprint"

.field private static final RADIUS:I = 0x8c

.field private static final SLOTS:I = 0xa

.field private static final TAG:Ljava/lang/String; = "HyosFodTouch"

.field private static final TSP_CMD:Ljava/lang/String; = "/sys/class/sec/tsp/cmd"

.field private static instance:Lcom/android/server/power/HyosFodTouch;


# instance fields
.field private final down:Lcom/android/server/power/HyosFodTouch$Action;

.field private downSent:Z

.field private final queue:Landroid/os/Handler;

.field private final tsp:Ljava/lang/Runnable;

.field private final up:Lcom/android/server/power/HyosFodTouch$Action;


# direct methods
.method private constructor <init>(Landroid/os/Handler;)V
    .locals 2

    .line 50
    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    .line 44
    new-instance v0, Lcom/android/server/power/HyosFodTouch$Action;

    const/4 v1, 0x2

    invoke-direct {v0, p0, v1}, Lcom/android/server/power/HyosFodTouch$Action;-><init>(Lcom/android/server/power/HyosFodTouch;I)V

    iput-object v0, p0, Lcom/android/server/power/HyosFodTouch;->down:Lcom/android/server/power/HyosFodTouch$Action;

    .line 45
    new-instance v0, Lcom/android/server/power/HyosFodTouch$Action;

    const/4 v1, 0x1

    invoke-direct {v0, p0, v1}, Lcom/android/server/power/HyosFodTouch$Action;-><init>(Lcom/android/server/power/HyosFodTouch;I)V

    iput-object v0, p0, Lcom/android/server/power/HyosFodTouch;->up:Lcom/android/server/power/HyosFodTouch$Action;

    .line 46
    new-instance v0, Lcom/android/server/power/HyosFodTouch$Action;

    const/4 v1, 0x0

    invoke-direct {v0, p0, v1}, Lcom/android/server/power/HyosFodTouch$Action;-><init>(Lcom/android/server/power/HyosFodTouch;I)V

    iput-object v0, p0, Lcom/android/server/power/HyosFodTouch;->tsp:Ljava/lang/Runnable;

    .line 51
    iput-object p1, p0, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    .line 52
    return-void
.end method

.method static synthetic access$000(Ljava/lang/String;)V
    .locals 0

    .line 33
    invoke-static {p0}, Lcom/android/server/power/HyosFodTouch;->tspCommand(Ljava/lang/String;)V

    return-void
.end method

.method static synthetic access$100(Lcom/android/server/power/HyosFodTouch;)Z
    .locals 0

    .line 33
    iget-boolean p0, p0, Lcom/android/server/power/HyosFodTouch;->downSent:Z

    return p0
.end method

.method static synthetic access$102(Lcom/android/server/power/HyosFodTouch;Z)Z
    .locals 0

    .line 33
    iput-boolean p1, p0, Lcom/android/server/power/HyosFodTouch;->downSent:Z

    return p1
.end method

.method static synthetic access$200(I)V
    .locals 0
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Ljava/lang/Exception;
        }
    .end annotation

    .line 33
    invoke-static {p0}, Lcom/android/server/power/HyosFodTouch;->request(I)V

    return-void
.end method

.method private read()V
    .locals 15
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Ljava/lang/Exception;
        }
    .end annotation

    .line 144
    const/16 v0, 0xa

    new-array v1, v0, [I

    new-array v2, v0, [I

    new-array v3, v0, [I

    .line 145
    const/4 v4, 0x0

    move v5, v4

    :goto_0
    if-ge v5, v0, :cond_0

    const/4 v6, -0x1

    aput v6, v1, v5

    add-int/lit8 v5, v5, 0x1

    goto :goto_0

    .line 146
    :cond_0
    nop

    .line 147
    nop

    .line 148
    const/16 v5, 0x18

    new-array v6, v5, [B

    .line 149
    new-instance v7, Ljava/io/FileInputStream;

    const-string v8, "/dev/input/event2"

    invoke-direct {v7, v8}, Ljava/io/FileInputStream;-><init>(Ljava/lang/String;)V

    .line 150
    :try_start_0
    const-string v8, "HyosFodTouch"

    const-string v9, "reading touch for the reader at 720,2481"

    invoke-static {v8, v9}, Landroid/util/Slog;->i(Ljava/lang/String;Ljava/lang/String;)I

    move v8, v4

    move v9, v8

    .line 152
    :goto_1
    move v10, v4

    .line 153
    :goto_2
    if-ge v10, v5, :cond_2

    .line 154
    rsub-int/lit8 v11, v10, 0x18

    invoke-virtual {v7, v6, v10, v11}, Ljava/io/FileInputStream;->read([BII)I

    move-result v11
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 155
    if-gez v11, :cond_1

    .line 184
    invoke-virtual {v7}, Ljava/io/FileInputStream;->close()V

    .line 155
    return-void

    .line 156
    :cond_1
    add-int/2addr v10, v11

    .line 157
    goto :goto_2

    .line 158
    :cond_2
    const/16 v10, 0x10

    :try_start_1
    aget-byte v11, v6, v10

    and-int/lit16 v11, v11, 0xff

    const/16 v12, 0x11

    aget-byte v12, v6, v12

    and-int/lit16 v12, v12, 0xff

    shl-int/lit8 v12, v12, 0x8

    or-int/2addr v11, v12

    .line 159
    const/16 v12, 0x12

    aget-byte v12, v6, v12

    and-int/lit16 v12, v12, 0xff

    const/16 v13, 0x13

    aget-byte v13, v6, v13

    and-int/lit16 v13, v13, 0xff

    shl-int/lit8 v13, v13, 0x8

    or-int/2addr v12, v13

    .line 160
    const/16 v13, 0x14

    aget-byte v13, v6, v13

    and-int/lit16 v13, v13, 0xff

    const/16 v14, 0x15

    aget-byte v14, v6, v14

    and-int/lit16 v14, v14, 0xff

    shl-int/lit8 v14, v14, 0x8

    or-int/2addr v13, v14

    const/16 v14, 0x16

    aget-byte v14, v6, v14

    and-int/lit16 v14, v14, 0xff

    shl-int/lit8 v10, v14, 0x10

    or-int/2addr v10, v13

    const/16 v13, 0x17

    aget-byte v13, v6, v13

    and-int/lit16 v13, v13, 0xff

    shl-int/2addr v13, v5

    or-int/2addr v10, v13

    .line 162
    const/4 v13, 0x3

    if-ne v11, v13, :cond_6

    .line 163
    const/16 v11, 0x2f

    if-ne v12, v11, :cond_3

    const/16 v8, 0x9

    invoke-static {v8, v10}, Ljava/lang/Math;->min(II)I

    move-result v8

    invoke-static {v4, v8}, Ljava/lang/Math;->max(II)I

    move-result v8

    goto/16 :goto_5

    .line 164
    :cond_3
    const/16 v11, 0x39

    if-ne v12, v11, :cond_4

    aput v10, v1, v8

    goto/16 :goto_5

    .line 165
    :cond_4
    const/16 v11, 0x35

    if-ne v12, v11, :cond_5

    mul-int/lit16 v10, v10, 0x5a0

    div-int/lit16 v10, v10, 0x1000

    aput v10, v2, v8

    goto :goto_5

    .line 166
    :cond_5
    const/16 v11, 0x36

    if-ne v12, v11, :cond_c

    mul-int/lit16 v10, v10, 0xc80

    div-int/lit16 v10, v10, 0x1000

    aput v10, v3, v8

    goto :goto_5

    .line 167
    :cond_6
    if-nez v11, :cond_c

    if-nez v12, :cond_c

    .line 168
    nop

    .line 169
    move v10, v4

    move v11, v10

    :goto_3
    if-ge v10, v0, :cond_8

    .line 170
    aget v12, v1, v10

    if-ltz v12, :cond_7

    aget v12, v2, v10

    add-int/lit16 v12, v12, -0x2d0

    invoke-static {v12}, Ljava/lang/Math;->abs(I)I

    move-result v12

    const/16 v13, 0x8c

    if-gt v12, v13, :cond_7

    aget v12, v3, v10

    add-int/lit16 v12, v12, -0x9b1

    .line 171
    invoke-static {v12}, Ljava/lang/Math;->abs(I)I

    move-result v12

    if-gt v12, v13, :cond_7

    const/4 v11, 0x1

    .line 169
    :cond_7
    add-int/lit8 v10, v10, 0x1

    goto :goto_3

    .line 173
    :cond_8
    if-ne v11, v9, :cond_9

    goto/16 :goto_1

    .line 174
    :cond_9
    nop

    .line 175
    if-eqz v11, :cond_a

    .line 176
    iget-object v9, p0, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    iget-object v10, p0, Lcom/android/server/power/HyosFodTouch;->down:Lcom/android/server/power/HyosFodTouch$Action;

    const-wide/16 v12, 0x50

    invoke-virtual {v9, v10, v12, v13}, Landroid/os/Handler;->postDelayed(Ljava/lang/Runnable;J)Z

    goto :goto_4

    .line 177
    :cond_a
    iget-object v9, p0, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    iget-object v10, p0, Lcom/android/server/power/HyosFodTouch;->down:Lcom/android/server/power/HyosFodTouch$Action;

    invoke-virtual {v9, v10}, Landroid/os/Handler;->hasCallbacks(Ljava/lang/Runnable;)Z

    move-result v9

    if-eqz v9, :cond_b

    .line 178
    iget-object v9, p0, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    iget-object v10, p0, Lcom/android/server/power/HyosFodTouch;->down:Lcom/android/server/power/HyosFodTouch$Action;

    invoke-virtual {v9, v10}, Landroid/os/Handler;->removeCallbacks(Ljava/lang/Runnable;)V

    goto :goto_4

    .line 180
    :cond_b
    iget-object v9, p0, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    iget-object v10, p0, Lcom/android/server/power/HyosFodTouch;->up:Lcom/android/server/power/HyosFodTouch$Action;

    invoke-virtual {v9, v10}, Landroid/os/Handler;->post(Ljava/lang/Runnable;)Z
    :try_end_1
    .catchall {:try_start_1 .. :try_end_1} :catchall_0

    .line 183
    :goto_4
    move v9, v11

    :cond_c
    :goto_5
    goto/16 :goto_1

    .line 149
    :catchall_0
    move-exception v0

    :try_start_2
    invoke-virtual {v7}, Ljava/io/FileInputStream;->close()V
    :try_end_2
    .catchall {:try_start_2 .. :try_end_2} :catchall_1

    goto :goto_6

    :catchall_1
    move-exception v1

    invoke-virtual {v0, v1}, Ljava/lang/Throwable;->addSuppressed(Ljava/lang/Throwable;)V

    :goto_6
    throw v0
.end method

.method private static request(I)V
    .locals 4
    .annotation system Ldalvik/annotation/Throws;
        value = {
            Ljava/lang/Exception;
        }
    .end annotation

    .line 81
    const-string v0, "vendor.samsung.hardware.biometrics.fingerprint@3.0::ISehBiometricsFingerprint"

    const-string v1, "default"

    invoke-static {v0, v1}, Landroid/os/HwBinder;->getService(Ljava/lang/String;Ljava/lang/String;)Landroid/os/IHwBinder;

    move-result-object v1

    .line 82
    new-instance v2, Landroid/os/HwParcel;

    invoke-direct {v2}, Landroid/os/HwParcel;-><init>()V

    .line 83
    invoke-virtual {v2, v0}, Landroid/os/HwParcel;->writeInterfaceToken(Ljava/lang/String;)V

    .line 84
    const/16 v0, 0x16

    invoke-virtual {v2, v0}, Landroid/os/HwParcel;->writeInt32(I)V

    .line 85
    invoke-virtual {v2, p0}, Landroid/os/HwParcel;->writeInt32(I)V

    .line 86
    new-instance p0, Ljava/util/ArrayList;

    invoke-direct {p0}, Ljava/util/ArrayList;-><init>()V

    invoke-virtual {v2, p0}, Landroid/os/HwParcel;->writeInt8Vector(Ljava/util/ArrayList;)V

    .line 87
    new-instance p0, Landroid/os/HwParcel;

    invoke-direct {p0}, Landroid/os/HwParcel;-><init>()V

    .line 89
    const/16 v0, 0xb

    const/4 v3, 0x0

    :try_start_0
    invoke-interface {v1, v0, v2, p0, v3}, Landroid/os/IHwBinder;->transact(ILandroid/os/HwParcel;Landroid/os/HwParcel;I)V

    .line 90
    invoke-virtual {p0}, Landroid/os/HwParcel;->verifySuccess()V
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 92
    invoke-virtual {v2}, Landroid/os/HwParcel;->releaseTemporaryStorage()V

    .line 93
    invoke-virtual {p0}, Landroid/os/HwParcel;->release()V

    .line 94
    nop

    .line 95
    return-void

    .line 92
    :catchall_0
    move-exception v0

    invoke-virtual {v2}, Landroid/os/HwParcel;->releaseTemporaryStorage()V

    .line 93
    invoke-virtual {p0}, Landroid/os/HwParcel;->release()V

    .line 94
    throw v0
.end method

.method public static declared-synchronized screenOn()V
    .locals 3

    const-class v0, Lcom/android/server/power/HyosFodTouch;

    monitor-enter v0

    .line 69
    :try_start_0
    sget-object v1, Lcom/android/server/power/HyosFodTouch;->instance:Lcom/android/server/power/HyosFodTouch;

    if-eqz v1, :cond_0

    iget-object v2, v1, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    iget-object v1, v1, Lcom/android/server/power/HyosFodTouch;->tsp:Ljava/lang/Runnable;

    invoke-virtual {v2, v1}, Landroid/os/Handler;->post(Ljava/lang/Runnable;)Z
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    .line 70
    :cond_0
    monitor-exit v0

    return-void

    .line 68
    :catchall_0
    move-exception v1

    monitor-exit v0

    throw v1
.end method

.method public static declared-synchronized start()V
    .locals 4

    const-class v0, Lcom/android/server/power/HyosFodTouch;

    monitor-enter v0

    .line 57
    :try_start_0
    sget-object v1, Lcom/android/server/power/HyosFodTouch;->instance:Lcom/android/server/power/HyosFodTouch;
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_0

    if-eqz v1, :cond_0

    monitor-exit v0

    return-void

    .line 58
    :cond_0
    :try_start_1
    new-instance v1, Landroid/os/HandlerThread;

    const-string v2, "HyosFodTouch"

    const/4 v3, -0x2

    invoke-direct {v1, v2, v3}, Landroid/os/HandlerThread;-><init>(Ljava/lang/String;I)V

    .line 59
    invoke-virtual {v1}, Landroid/os/HandlerThread;->start()V

    .line 60
    new-instance v2, Lcom/android/server/power/HyosFodTouch;

    new-instance v3, Landroid/os/Handler;

    invoke-virtual {v1}, Landroid/os/HandlerThread;->getLooper()Landroid/os/Looper;

    move-result-object v1

    invoke-direct {v3, v1}, Landroid/os/Handler;-><init>(Landroid/os/Looper;)V

    invoke-direct {v2, v3}, Lcom/android/server/power/HyosFodTouch;-><init>(Landroid/os/Handler;)V

    sput-object v2, Lcom/android/server/power/HyosFodTouch;->instance:Lcom/android/server/power/HyosFodTouch;

    .line 61
    iget-object v1, v2, Lcom/android/server/power/HyosFodTouch;->queue:Landroid/os/Handler;

    iget-object v2, v2, Lcom/android/server/power/HyosFodTouch;->tsp:Ljava/lang/Runnable;

    invoke-virtual {v1, v2}, Landroid/os/Handler;->post(Ljava/lang/Runnable;)Z

    .line 62
    new-instance v1, Ljava/lang/Thread;

    sget-object v2, Lcom/android/server/power/HyosFodTouch;->instance:Lcom/android/server/power/HyosFodTouch;

    const-string v3, "HyosFodTouchReader"

    invoke-direct {v1, v2, v3}, Ljava/lang/Thread;-><init>(Ljava/lang/Runnable;Ljava/lang/String;)V

    .line 63
    const/4 v2, 0x1

    invoke-virtual {v1, v2}, Ljava/lang/Thread;->setDaemon(Z)V

    .line 64
    invoke-virtual {v1}, Ljava/lang/Thread;->start()V
    :try_end_1
    .catchall {:try_start_1 .. :try_end_1} :catchall_0

    .line 65
    monitor-exit v0

    return-void

    .line 56
    :catchall_0
    move-exception v1

    monitor-exit v0

    throw v1
.end method

.method private static tspCommand(Ljava/lang/String;)V
    .locals 2

    .line 73
    :try_start_0
    new-instance v0, Ljava/io/FileOutputStream;

    const-string v1, "/sys/class/sec/tsp/cmd"

    invoke-direct {v0, v1}, Ljava/io/FileOutputStream;-><init>(Ljava/lang/String;)V
    :try_end_0
    .catch Ljava/lang/Exception; {:try_start_0 .. :try_end_0} :catch_0

    .line 74
    :try_start_1
    invoke-virtual {p0}, Ljava/lang/String;->getBytes()[B

    move-result-object v1

    invoke-virtual {v0, v1}, Ljava/io/FileOutputStream;->write([B)V
    :try_end_1
    .catchall {:try_start_1 .. :try_end_1} :catchall_0

    .line 75
    :try_start_2
    invoke-virtual {v0}, Ljava/io/FileOutputStream;->close()V
    :try_end_2
    .catch Ljava/lang/Exception; {:try_start_2 .. :try_end_2} :catch_0

    .line 77
    goto :goto_1

    .line 73
    :catchall_0
    move-exception v1

    :try_start_3
    invoke-virtual {v0}, Ljava/io/FileOutputStream;->close()V
    :try_end_3
    .catchall {:try_start_3 .. :try_end_3} :catchall_1

    goto :goto_0

    :catchall_1
    move-exception v0

    :try_start_4
    invoke-virtual {v1, v0}, Ljava/lang/Throwable;->addSuppressed(Ljava/lang/Throwable;)V

    :goto_0
    throw v1
    :try_end_4
    .catch Ljava/lang/Exception; {:try_start_4 .. :try_end_4} :catch_0

    .line 75
    :catch_0
    move-exception v0

    .line 76
    const-string v1, "HyosFodTouch"

    invoke-static {v1, p0, v0}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I

    .line 78
    :goto_1
    return-void
.end method


# virtual methods
.method public run()V
    .locals 3

    .line 131
    :goto_0
    :try_start_0
    invoke-direct {p0}, Lcom/android/server/power/HyosFodTouch;->read()V
    :try_end_0
    .catch Ljava/lang/Exception; {:try_start_0 .. :try_end_0} :catch_0

    .line 134
    goto :goto_1

    .line 132
    :catch_0
    move-exception v0

    .line 133
    const-string v1, "HyosFodTouch"

    const-string v2, "touch reading interrupted"

    invoke-static {v1, v2, v0}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I

    .line 136
    :goto_1
    const-wide/16 v0, 0x1388

    :try_start_1
    invoke-static {v0, v1}, Ljava/lang/Thread;->sleep(J)V
    :try_end_1
    .catch Ljava/lang/InterruptedException; {:try_start_1 .. :try_end_1} :catch_1

    .line 139
    goto :goto_0

    .line 137
    :catch_1
    move-exception v0

    .line 138
    return-void
.end method
