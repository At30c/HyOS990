.class final Lcom/android/server/power/HyosFodTouch$Action;
.super Ljava/lang/Object;
.source "HyosFodTouch.java"

# interfaces
.implements Ljava/lang/Runnable;


# annotations
.annotation system Ldalvik/annotation/EnclosingClass;
    value = Lcom/android/server/power/HyosFodTouch;
.end annotation

.annotation system Ldalvik/annotation/InnerClass;
    accessFlags = 0x1a
    name = "Action"
.end annotation


# instance fields
.field private final owner:Lcom/android/server/power/HyosFodTouch;

.field private final param:I


# direct methods
.method constructor <init>(Lcom/android/server/power/HyosFodTouch;I)V
    .locals 0

    .line 103
    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    .line 104
    iput-object p1, p0, Lcom/android/server/power/HyosFodTouch$Action;->owner:Lcom/android/server/power/HyosFodTouch;

    .line 105
    iput p2, p0, Lcom/android/server/power/HyosFodTouch$Action;->param:I

    .line 106
    return-void
.end method


# virtual methods
.method public run()V
    .locals 5

    .line 110
    iget v0, p0, Lcom/android/server/power/HyosFodTouch$Action;->param:I

    if-nez v0, :cond_0

    .line 111
    const-string v0, "fod_enable,1,1,0"

    invoke-static {v0}, Lcom/android/server/power/HyosFodTouch;->access$000(Ljava/lang/String;)V

    .line 112
    const-string v0, "set_fod_rect,566,2327,874,2636"

    invoke-static {v0}, Lcom/android/server/power/HyosFodTouch;->access$000(Ljava/lang/String;)V

    .line 113
    const-string v0, "set_temperature,1"

    invoke-static {v0}, Lcom/android/server/power/HyosFodTouch;->access$000(Ljava/lang/String;)V

    .line 114
    return-void

    .line 116
    :cond_0
    const/4 v1, 0x1

    if-ne v0, v1, :cond_1

    iget-object v0, p0, Lcom/android/server/power/HyosFodTouch$Action;->owner:Lcom/android/server/power/HyosFodTouch;

    invoke-static {v0}, Lcom/android/server/power/HyosFodTouch;->access$100(Lcom/android/server/power/HyosFodTouch;)Z

    move-result v0

    if-nez v0, :cond_1

    return-void

    .line 118
    :cond_1
    const/4 v0, 0x0

    :try_start_0
    iget v2, p0, Lcom/android/server/power/HyosFodTouch$Action;->param:I

    invoke-static {v2}, Lcom/android/server/power/HyosFodTouch;->access$200(I)V

    .line 119
    iget-object v2, p0, Lcom/android/server/power/HyosFodTouch$Action;->owner:Lcom/android/server/power/HyosFodTouch;

    iget v3, p0, Lcom/android/server/power/HyosFodTouch$Action;->param:I

    const/4 v4, 0x2

    if-ne v3, v4, :cond_2

    goto :goto_0

    :cond_2
    move v1, v0

    :goto_0
    invoke-static {v2, v1}, Lcom/android/server/power/HyosFodTouch;->access$102(Lcom/android/server/power/HyosFodTouch;Z)Z
    :try_end_0
    .catch Ljava/lang/Exception; {:try_start_0 .. :try_end_0} :catch_0

    .line 123
    goto :goto_1

    .line 120
    :catch_0
    move-exception v1

    .line 121
    iget-object v2, p0, Lcom/android/server/power/HyosFodTouch$Action;->owner:Lcom/android/server/power/HyosFodTouch;

    invoke-static {v2, v0}, Lcom/android/server/power/HyosFodTouch;->access$102(Lcom/android/server/power/HyosFodTouch;Z)Z

    .line 122
    new-instance v0, Ljava/lang/StringBuilder;

    invoke-direct {v0}, Ljava/lang/StringBuilder;-><init>()V

    const-string v2, "sehRequest(22,"

    invoke-virtual {v0, v2}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v0

    iget v2, p0, Lcom/android/server/power/HyosFodTouch$Action;->param:I

    invoke-virtual {v0, v2}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v0

    const-string v2, ")"

    invoke-virtual {v0, v2}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v0

    invoke-virtual {v0}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v0

    const-string v2, "HyosFodTouch"

    invoke-static {v2, v0, v1}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I

    .line 124
    :goto_1
    return-void
.end method
