.class public final Lcom/android/internal/telephony/HyosSimPower;
.super Ljava/lang/Object;
.source "HyosSimPower.java"


# static fields
.field private static final MAX_PHONES:I = 0x8

.field private static final POWER_DOWN:I = 0x0

.field private static final POWER_UP:I = 0x1

.field private static final PROP:Ljava/lang/String; = "persist.radio.hyos.simoff."

.field private static final SIM_SERVICE:I = 0x5

.field private static final sIccId:[Ljava/lang/String;

.field private static final sPoweredDown:[Z


# direct methods
.method static constructor <clinit>()V
    .locals 2

    .line 35
    const/16 v0, 0x8

    new-array v1, v0, [Z

    sput-object v1, Lcom/android/internal/telephony/HyosSimPower;->sPoweredDown:[Z

    .line 36
    new-array v0, v0, [Ljava/lang/String;

    sput-object v0, Lcom/android/internal/telephony/HyosSimPower;->sIccId:[Ljava/lang/String;

    return-void
.end method

.method private constructor <init>()V
    .locals 0

    .line 38
    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    return-void
.end method

.method static synthetic access$000()[Z
    .locals 1

    .line 28
    sget-object v0, Lcom/android/internal/telephony/HyosSimPower;->sPoweredDown:[Z

    return-object v0
.end method

.method public static adjust(Lcom/android/internal/telephony/RIL;Lcom/android/internal/telephony/uicc/IccCardStatus;)V
    .locals 5

    .line 92
    if-eqz p1, :cond_6

    invoke-static {p0}, Lcom/android/internal/telephony/HyosSimPower;->handles(Lcom/android/internal/telephony/RIL;)Z

    move-result v0

    if-nez v0, :cond_0

    goto :goto_1

    .line 93
    :cond_0
    invoke-static {p0}, Lcom/android/internal/telephony/HyosSimPower;->phone(Lcom/android/internal/telephony/RIL;)I

    move-result v0

    .line 94
    new-instance v1, Ljava/lang/StringBuilder;

    invoke-direct {v1}, Ljava/lang/StringBuilder;-><init>()V

    const-string v2, "persist.radio.hyos.simoff."

    invoke-virtual {v1, v2}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v1

    invoke-virtual {v1, v0}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v1

    invoke-virtual {v1}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v1

    const-string v2, ""

    invoke-static {v1, v2}, Landroid/os/SystemProperties;->get(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;

    move-result-object v1

    .line 95
    iget-object v2, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mCardState:Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;

    sget-object v3, Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;->CARDSTATE_PRESENT:Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;

    const/4 v4, 0x0

    if-ne v2, v3, :cond_2

    .line 96
    iget-object p0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->iccid:Ljava/lang/String;

    if-eqz p0, :cond_1

    iget-object p0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->iccid:Ljava/lang/String;

    invoke-virtual {p0}, Ljava/lang/String;->isEmpty()Z

    move-result p0

    if-nez p0, :cond_1

    sget-object p0, Lcom/android/internal/telephony/HyosSimPower;->sIccId:[Ljava/lang/String;

    iget-object p1, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->iccid:Ljava/lang/String;

    aput-object p1, p0, v0

    .line 97
    :cond_1
    sget-object p0, Lcom/android/internal/telephony/HyosSimPower;->sPoweredDown:[Z

    aput-boolean v4, p0, v0

    .line 98
    return-void

    .line 100
    :cond_2
    iget-object v2, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mCardState:Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;

    sget-object v3, Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;->CARDSTATE_ABSENT:Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;

    if-ne v2, v3, :cond_5

    invoke-virtual {v1}, Ljava/lang/String;->isEmpty()Z

    move-result v2

    if-eqz v2, :cond_3

    goto :goto_0

    .line 102
    :cond_3
    sget-object v2, Lcom/android/internal/telephony/HyosSimPower;->sPoweredDown:[Z

    const/4 v3, 0x1

    aput-boolean v3, v2, v0

    .line 103
    sget-object v0, Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;->CARDSTATE_PRESENT:Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;

    iput-object v0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mCardState:Lcom/android/internal/telephony/uicc/IccCardStatus$CardState;

    .line 104
    const-string v0, "unknown"

    invoke-virtual {v0, v1}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z

    move-result v0

    if-nez v0, :cond_4

    iput-object v1, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->iccid:Ljava/lang/String;

    .line 105
    :cond_4
    new-array v0, v4, [Lcom/android/internal/telephony/uicc/IccCardApplicationStatus;

    iput-object v0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mApplications:[Lcom/android/internal/telephony/uicc/IccCardApplicationStatus;

    .line 106
    const/4 v0, -0x1

    iput v0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mGsmUmtsSubscriptionAppIndex:I

    .line 107
    iput v0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mCdmaSubscriptionAppIndex:I

    .line 108
    iput v0, p1, Lcom/android/internal/telephony/uicc/IccCardStatus;->mImsSubscriptionAppIndex:I

    .line 109
    const-string p1, "HyosSimPower: card powered down by the user; reported with UICC applications disabled"

    invoke-virtual {p0, p1}, Lcom/android/internal/telephony/RIL;->riljLog(Ljava/lang/String;)V

    .line 110
    return-void

    .line 100
    :cond_5
    :goto_0
    return-void

    .line 92
    :cond_6
    :goto_1
    return-void
.end method

.method public static areEnabled(Lcom/android/internal/telephony/RIL;Landroid/os/Message;)V
    .locals 1

    .line 85
    if-nez p1, :cond_0

    return-void

    .line 86
    :cond_0
    sget-object v0, Lcom/android/internal/telephony/HyosSimPower;->sPoweredDown:[Z

    invoke-static {p0}, Lcom/android/internal/telephony/HyosSimPower;->phone(Lcom/android/internal/telephony/RIL;)I

    move-result p0

    aget-boolean p0, v0, p0

    xor-int/lit8 p0, p0, 0x1

    invoke-static {p0}, Ljava/lang/Boolean;->valueOf(Z)Ljava/lang/Boolean;

    move-result-object p0

    const/4 v0, 0x0

    invoke-static {p1, p0, v0}, Landroid/os/AsyncResult;->forMessage(Landroid/os/Message;Ljava/lang/Object;Ljava/lang/Throwable;)Landroid/os/AsyncResult;

    .line 87
    invoke-virtual {p1}, Landroid/os/Message;->sendToTarget()V

    .line 88
    return-void
.end method

.method public static enable(Lcom/android/internal/telephony/RIL;ZLandroid/os/Message;)V
    .locals 7

    .line 53
    invoke-static {p0}, Lcom/android/internal/telephony/HyosSimPower;->phone(Lcom/android/internal/telephony/RIL;)I

    move-result v2

    .line 54
    if-nez p1, :cond_2

    .line 55
    sget-object v0, Lcom/android/internal/telephony/HyosSimPower;->sIccId:[Ljava/lang/String;

    aget-object v0, v0, v2

    .line 56
    new-instance v1, Ljava/lang/StringBuilder;

    invoke-direct {v1}, Ljava/lang/StringBuilder;-><init>()V

    const-string v3, "persist.radio.hyos.simoff."

    invoke-virtual {v1, v3}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v1

    invoke-virtual {v1, v2}, Ljava/lang/StringBuilder;->append(I)Ljava/lang/StringBuilder;

    move-result-object v1

    invoke-virtual {v1}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v1

    if-eqz v0, :cond_0

    invoke-virtual {v0}, Ljava/lang/String;->isEmpty()Z

    move-result v3

    if-eqz v3, :cond_1

    :cond_0
    const-string v0, "unknown"

    :cond_1
    invoke-static {v1, v0}, Landroid/os/SystemProperties;->set(Ljava/lang/String;Ljava/lang/String;)V

    .line 58
    :cond_2
    new-instance v0, Ljava/lang/StringBuilder;

    invoke-direct {v0}, Ljava/lang/StringBuilder;-><init>()V

    const-string v1, "HyosSimPower: "

    invoke-virtual {v0, v1}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v0

    if-eqz p1, :cond_3

    const-string v1, "powering up"

    goto :goto_0

    :cond_3
    const-string v1, "powering down"

    :goto_0
    invoke-virtual {v0, v1}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v0

    const-string v1, " the SIM card"

    invoke-virtual {v0, v1}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    move-result-object v0

    invoke-virtual {v0}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v0

    invoke-virtual {p0, v0}, Lcom/android/internal/telephony/RIL;->riljLog(Ljava/lang/String;)V

    .line 59
    new-instance v6, Lcom/android/internal/telephony/HyosSimPower$1;

    invoke-static {}, Landroid/os/Looper;->getMainLooper()Landroid/os/Looper;

    move-result-object v1

    move-object v0, v6

    move v3, p1

    move-object v4, p0

    move-object v5, p2

    invoke-direct/range {v0 .. v5}, Lcom/android/internal/telephony/HyosSimPower$1;-><init>(Landroid/os/Looper;IZLcom/android/internal/telephony/RIL;Landroid/os/Message;)V

    .line 79
    invoke-virtual {v6}, Landroid/os/Handler;->obtainMessage()Landroid/os/Message;

    move-result-object p2

    iget-object v0, p0, Lcom/android/internal/telephony/RIL;->mRILDefaultWorkSource:Landroid/os/WorkSource;

    invoke-virtual {p0, p1, p2, v0}, Lcom/android/internal/telephony/RIL;->setSimCardPower(ILandroid/os/Message;Landroid/os/WorkSource;)V

    .line 81
    return-void
.end method

.method public static handles(Lcom/android/internal/telephony/RIL;)Z
    .locals 1

    .line 47
    const/4 v0, 0x5

    invoke-virtual {p0, v0}, Lcom/android/internal/telephony/RIL;->getHalVersion(I)Lcom/android/internal/telephony/HalVersion;

    move-result-object p0

    .line 48
    if-eqz p0, :cond_0

    sget-object v0, Lcom/android/internal/telephony/RIL;->RADIO_HAL_VERSION_1_5:Lcom/android/internal/telephony/HalVersion;

    invoke-virtual {p0, v0}, Lcom/android/internal/telephony/HalVersion;->less(Lcom/android/internal/telephony/HalVersion;)Z

    move-result p0

    if-eqz p0, :cond_0

    const/4 p0, 0x1

    goto :goto_0

    :cond_0
    const/4 p0, 0x0

    :goto_0
    return p0
.end method

.method private static phone(Lcom/android/internal/telephony/RIL;)I
    .locals 2

    .line 41
    iget-object p0, p0, Lcom/android/internal/telephony/RIL;->mPhoneId:Ljava/lang/Integer;

    .line 42
    if-eqz p0, :cond_1

    invoke-virtual {p0}, Ljava/lang/Integer;->intValue()I

    move-result v0

    if-ltz v0, :cond_1

    invoke-virtual {p0}, Ljava/lang/Integer;->intValue()I

    move-result v0

    const/16 v1, 0x8

    if-lt v0, v1, :cond_0

    goto :goto_0

    :cond_0
    invoke-virtual {p0}, Ljava/lang/Integer;->intValue()I

    move-result p0

    goto :goto_1

    :cond_1
    :goto_0
    const/4 p0, 0x0

    :goto_1
    return p0
.end method
