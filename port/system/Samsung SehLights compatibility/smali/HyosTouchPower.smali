.class public final Lcom/android/server/power/HyosTouchPower;
.super Ljava/lang/Object;

.field private static lastAod:I
.field private static lastAot:I

.field private static lastScreen:I


# PowerManagerService global wakefulness state: 1 awake and 2 dreaming keep the
# touch active ("2"); 0 asleep and 3 doze close the touch device ("1"). That close
# is what puts sec_ts into low power, where the firmware recognizes double tap
# (aot) and taps on AOD and emits KEY_WAKEUP. On stock, Samsung's sysinput HAL
# does this write on every screen change.
# Before closing the touch device, it turns on the firmware low-power sensitivity
# (set_low_power_sensitivity,1). Without it, double tap failed most of the time;
# with it, it went from ~3/9 to 10/12 in the live test. The driver does not reapply
# the value after a chip reset, so it is resent on every screen-off.
# When reopening the touch device, it reapplies the fingerprint reader mode
# (HyosFodTouch.screenOn).
.method public static wakefulness(I)V
    .locals 4

    const/4 v0, 0x1
    if-eq p0, v0, :on
    const/4 v0, 0x2
    if-eq p0, v0, :on
    const/4 v0, 0x1
    const-string v1, "1"
    goto :store
    :on
    const/4 v0, 0x2
    const-string v1, "2"
    :store
    sget v2, Lcom/android/server/power/HyosTouchPower;->lastScreen:I
    if-eq v0, v2, :done
    const/4 v2, 0x1
    if-ne v0, v2, :enable
    const-string v2, "/sys/class/sec/tsp/cmd"
    const-string v3, "set_low_power_sensitivity,1"
    invoke-static {v2, v3}, Lcom/android/server/power/HyosTouchPower;->write(Ljava/lang/String;Ljava/lang/String;)Z
    :enable
    const-string v2, "/sys/class/sec/tsp/enabled"
    invoke-static {v2, v1}, Lcom/android/server/power/HyosTouchPower;->write(Ljava/lang/String;Ljava/lang/String;)Z
    move-result v2
    if-eqz v2, :done
    sput v0, Lcom/android/server/power/HyosTouchPower;->lastScreen:I
    const/4 v2, 0x2
    if-ne v0, v2, :log
    invoke-static {}, Lcom/android/server/power/HyosFodTouch;->screenOn()V
    :log
    const-string v2, "tsp enabled "
    invoke-virtual {v2, v1}, Ljava/lang/String;->concat(Ljava/lang/String;)Ljava/lang/String;
    move-result-object v1
    const-string v2, "HyosTouchPower"
    invoke-static {v2, v1}, Landroid/util/Slog;->i(Ljava/lang/String;Ljava/lang/String;)I
    :done
    return-void
.end method

.method public static update(Landroid/content/ContentResolver;IZ)V
    .locals 4

    invoke-static {}, Lcom/android/server/power/HyosFodTouch;->start()V

    if-eqz p2, :aod_off
    const/4 v0, 0x2
    const-string v1, "aod_enable,1"
    goto :aod
    :aod_off
    const/4 v0, 0x1
    const-string v1, "aod_enable,0"
    :aod
    sget v2, Lcom/android/server/power/HyosTouchPower;->lastAod:I
    if-eq v0, v2, :read_aot
    const-string v2, "/sys/class/sec/tsp/cmd"
    invoke-static {v2, v1}, Lcom/android/server/power/HyosTouchPower;->write(Ljava/lang/String;Ljava/lang/String;)Z
    move-result v3
    if-eqz v3, :read_aot
    sput v0, Lcom/android/server/power/HyosTouchPower;->lastAod:I

    :read_aot
    const-string v1, "double_tap_to_wake"
    const/4 v2, 0x0
    invoke-static {p0, v1, v2, p1}, Landroid/provider/Settings$Secure;->getIntForUser(Landroid/content/ContentResolver;Ljava/lang/String;II)I
    move-result v0
    if-eqz v0, :aot_off
    const/4 v0, 0x2
    const-string v1, "aot_enable,1"
    goto :aot
    :aot_off
    const/4 v0, 0x1
    const-string v1, "aot_enable,0"
    :aot
    sget v2, Lcom/android/server/power/HyosTouchPower;->lastAot:I
    if-eq v0, v2, :done
    const-string v2, "/sys/class/sec/tsp/cmd"
    invoke-static {v2, v1}, Lcom/android/server/power/HyosTouchPower;->write(Ljava/lang/String;Ljava/lang/String;)Z
    move-result v3
    if-eqz v3, :done
    const-string v2, "HyosTouchPower"
    invoke-static {v2, v1}, Landroid/util/Slog;->i(Ljava/lang/String;Ljava/lang/String;)I
    sput v0, Lcom/android/server/power/HyosTouchPower;->lastAot:I
    :done
    return-void
.end method

.method private static write(Ljava/lang/String;Ljava/lang/String;)Z
    .locals 2
    :try_start
    invoke-static {p0, p1}, Landroid/os/FileUtils;->stringToFile(Ljava/lang/String;Ljava/lang/String;)V
    :try_end
    .catch Ljava/io/IOException; {:try_start .. :try_end} :error
    .catch Ljava/lang/SecurityException; {:try_start .. :try_end} :error
    const/4 v0, 0x1
    return v0
    :error
    move-exception v0
    const-string v1, "HyosTouchPower"
    invoke-static {v1, p0, v0}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I
    const/4 v0, 0x0
    return v0
.end method
