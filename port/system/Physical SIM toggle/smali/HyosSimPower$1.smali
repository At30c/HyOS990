.class Lcom/android/internal/telephony/HyosSimPower$1;
.super Landroid/os/Handler;
.source "HyosSimPower.java"


# annotations
.annotation system Ldalvik/annotation/EnclosingMethod;
    value = Lcom/android/internal/telephony/HyosSimPower;->enable(Lcom/android/internal/telephony/RIL;ZLandroid/os/Message;)V
.end annotation

.annotation system Ldalvik/annotation/InnerClass;
    accessFlags = 0x0
    name = null
.end annotation


# instance fields
.field final synthetic val$enable:Z

.field final synthetic val$phone:I

.field final synthetic val$result:Landroid/os/Message;

.field final synthetic val$ril:Lcom/android/internal/telephony/RIL;


# direct methods
.method constructor <init>(Landroid/os/Looper;IZLcom/android/internal/telephony/RIL;Landroid/os/Message;)V
    .locals 0

    .line 59
    iput p2, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$phone:I

    iput-boolean p3, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$enable:Z

    iput-object p4, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$ril:Lcom/android/internal/telephony/RIL;

    iput-object p5, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$result:Landroid/os/Message;

    invoke-direct {p0, p1}, Landroid/os/Handler;-><init>(Landroid/os/Looper;)V

    return-void
.end method


# virtual methods
.method public handleMessage(Landroid/os/Message;)V
    .locals 7

    .line 62
    iget-object p1, p1, Landroid/os/Message;->obj:Ljava/lang/Object;

    check-cast p1, Landroid/os/AsyncResult;

    .line 63
    const/4 v0, 0x0

    if-nez p1, :cond_0

    move-object p1, v0

    goto :goto_0

    :cond_0
    iget-object p1, p1, Landroid/os/AsyncResult;->exception:Ljava/lang/Throwable;

    .line 64
    :goto_0
    const-string v1, ""

    const-string v2, "persist.radio.hyos.simoff."

    if-nez p1, :cond_2

    .line 65
    invoke-static {}, Lcom/android/internal/telephony/HyosSimPower;->access$000()[Z

    move-result-object v3

    iget v4, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$phone:I

    iget-boolean v5, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$enable:Z

    xor-int/lit8 v6, v5, 0x1

    aput-boolean v6, v3, v4

    .line 66
    if-eqz v5, :cond_1

    new-instance v3, Ljava/lang/StringBuilder;

    invoke-direct {v3}, Ljava/lang/StringBuilder;-><init>()V

    invoke-virtual {v3, v2}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v2

    iget v3, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$phone:I

    invoke-virtual {v2, v3}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v2

    invoke-virtual {v2}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v2

    invoke-static {v2, v1}, Landroid/os/SystemProperties;->set(Ljava/lang/String;Ljava/lang/String;)V

    .line 67
    :cond_1
    iget-object v1, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$ril:Lcom/android/internal/telephony/RIL;

    iget-object v1, v1, Lcom/android/internal/telephony/RIL;->mUiccApplicationsEnablementRegistrants:Lcom/android/internal/telephony/RegistrantList;

    new-instance v2, Landroid/os/AsyncResult;

    iget-boolean v3, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$enable:Z

    .line 68
    invoke-static {v3}, Ljava/lang/Boolean;->valueOf(Z)Ljava/lang/Boolean;

    move-result-object v3

    invoke-direct {v2, v0, v3, v0}, Landroid/os/AsyncResult;-><init>(Ljava/lang/Object;Ljava/lang/Object;Ljava/lang/Throwable;)V

    .line 67
    invoke-virtual {v1, v2}, Lcom/android/internal/telephony/RegistrantList;->notifyRegistrants(Landroid/os/AsyncResult;)V

    goto :goto_1

    .line 70
    :cond_2
    iget-object v3, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$ril:Lcom/android/internal/telephony/RIL;

    new-instance v4, Ljava/lang/StringBuilder;

    invoke-direct {v4}, Ljava/lang/StringBuilder;-><init>()V

    const-string v5, "HyosSimPower: setSimCardPower failed: "

    invoke-virtual {v4, v5}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v4

    invoke-virtual {v4, p1}, Ljava/lang/StringBuilder;->append(Ljava/lang/Object;)Ljava/lang/StringBuilder;

    move-result-object v4

    invoke-virtual {v4}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v4

    invoke-virtual {v3, v4}, Lcom/android/internal/telephony/RIL;->riljLog(Ljava/lang/String;)V

    .line 71
    iget-boolean v3, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$enable:Z

    if-nez v3, :cond_3

    new-instance v3, Ljava/lang/StringBuilder;

    invoke-direct {v3}, Ljava/lang/StringBuilder;-><init>()V

    invoke-virtual {v3, v2}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v2

    iget v3, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$phone:I

    invoke-virtual {v2, v3}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v2

    invoke-virtual {v2}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v2

    invoke-static {v2, v1}, Landroid/os/SystemProperties;->set(Ljava/lang/String;Ljava/lang/String;)V

    .line 73
    :cond_3
    :goto_1
    iget-object v1, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$result:Landroid/os/Message;

    if-eqz v1, :cond_4

    .line 74
    invoke-static {v1, v0, p1}, Landroid/os/AsyncResult;->forMessage(Landroid/os/Message;Ljava/lang/Object;Ljava/lang/Throwable;)Landroid/os/AsyncResult;

    .line 75
    iget-object p1, p0, Lcom/android/internal/telephony/HyosSimPower$1;->val$result:Landroid/os/Message;

    invoke-virtual {p1}, Landroid/os/Message;->sendToTarget()V

    .line 77
    :cond_4
    return-void
.end method
