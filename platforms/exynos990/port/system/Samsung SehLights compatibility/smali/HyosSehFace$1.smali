.class Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;
.super Ljava/lang/Object;
.source "HyosSehFace.java"

# interfaces
.implements Ljava/lang/Runnable;


# annotations
.annotation system Ldalvik/annotation/EnclosingMethod;
    value = Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->onPreview([BIIII)V
.end annotation

.annotation system Ldalvik/annotation/InnerClass;
    accessFlags = 0x0
    name = null
.end annotation


# instance fields
.field final synthetic val$data:[B

.field final synthetic val$format:I

.field final synthetic val$height:I

.field final synthetic val$orientation:I

.field final synthetic val$surface:Landroid/view/Surface;

.field final synthetic val$width:I


# direct methods
.method constructor <init>(Landroid/view/Surface;[BIIII)V
    .locals 0
    .annotation system Ldalvik/annotation/Signature;
        value = {
            "()V"
        }
    .end annotation

    .line 127
    iput-object p1, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$surface:Landroid/view/Surface;

    iput-object p2, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$data:[B

    iput p3, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$width:I

    iput p4, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$height:I

    iput p5, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$format:I

    iput p6, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$orientation:I

    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    return-void
.end method


# virtual methods
.method public run()V
    .locals 7

    const/4 v0, 0x0

    .line 131
    :try_start_0
    iget-object v1, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$surface:Landroid/view/Surface;

    iget-object v2, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$data:[B

    iget v3, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$width:I

    iget v4, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$height:I

    iget v5, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$format:I

    iget v6, p0, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace$1;->val$orientation:I

    invoke-static/range {v1 .. v6}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$smdraw(Landroid/view/Surface;[BIIII)V
    :try_end_0
    .catchall {:try_start_0 .. :try_end_0} :catchall_1

    .line 135
    invoke-static {}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfgetsLock()Ljava/lang/Object;

    move-result-object p0

    monitor-enter p0

    .line 136
    :try_start_1
    invoke-static {v0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfputsBusy(Z)V

    .line 137
    monitor-exit p0

    goto :goto_0

    :catchall_0
    move-exception v0

    monitor-exit p0
    :try_end_1
    .catchall {:try_start_1 .. :try_end_1} :catchall_0

    throw v0

    :catchall_1
    move-exception p0

    :try_start_2
    const-string v1, "HyosSehFace"

    const-string v2, "Preview frame not drawn"

    .line 133
    invoke-static {v1, v2, p0}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I
    :try_end_2
    .catchall {:try_start_2 .. :try_end_2} :catchall_3

    .line 135
    invoke-static {}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfgetsLock()Ljava/lang/Object;

    move-result-object p0

    monitor-enter p0

    .line 136
    :try_start_3
    invoke-static {v0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfputsBusy(Z)V

    .line 137
    monitor-exit p0

    :goto_0
    return-void

    :catchall_2
    move-exception v0

    monitor-exit p0
    :try_end_3
    .catchall {:try_start_3 .. :try_end_3} :catchall_2

    throw v0

    :catchall_3
    move-exception p0

    .line 135
    invoke-static {}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfgetsLock()Ljava/lang/Object;

    move-result-object v1

    monitor-enter v1

    .line 136
    :try_start_4
    invoke-static {v0}, Lcom/android/server/biometrics/sensors/face/hidl/HyosSehFace;->-$$Nest$sfputsBusy(Z)V

    .line 137
    monitor-exit v1
    :try_end_4
    .catchall {:try_start_4 .. :try_end_4} :catchall_4

    .line 138
    throw p0

    :catchall_4
    move-exception p0

    .line 137
    :try_start_5
    monitor-exit v1
    :try_end_5
    .catchall {:try_start_5 .. :try_end_5} :catchall_4

    throw p0
.end method
