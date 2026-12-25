.method public getFingerprintConfiguration(Landroid/content/Context;)[Ljava/lang/String;
    .locals 7

    # HyOS990: only the fingerprint entries (modality 2) of config_biometric_sensors. With any entry (a HIDL face
    # sensor), AuthService gave fingerprint a "defaultHIDL" instance with no sensor, and the AIDL fingerprint then
    # ran a HIDL user client that waited for IBiometricsFingerprint@2.1 forever.
    invoke-virtual {p0, p1}, Lcom/android/server/biometrics/AuthService$Injector;->getConfiguration(Landroid/content/Context;)[Ljava/lang/String;

    move-result-object v0

    if-nez v0, :cond_have

    return-object v0

    :cond_have
    new-instance v1, Ljava/util/ArrayList;

    invoke-direct {v1}, Ljava/util/ArrayList;-><init>()V

    array-length v2, v0

    const/4 v3, 0x0

    :goto_loop
    if-ge v3, v2, :cond_done

    aget-object v4, v0, v3

    new-instance v5, Lcom/android/server/biometrics/SensorConfig;

    invoke-direct {v5, v4}, Lcom/android/server/biometrics/SensorConfig;-><init>(Ljava/lang/String;)V

    iget v5, v5, Lcom/android/server/biometrics/SensorConfig;->modality:I

    const/4 v6, 0x2

    if-ne v5, v6, :cond_next

    invoke-virtual {v1, v4}, Ljava/util/ArrayList;->add(Ljava/lang/Object;)Z

    :cond_next
    add-int/lit8 v3, v3, 0x1

    goto :goto_loop

    :cond_done
    const/4 v2, 0x0

    new-array v2, v2, [Ljava/lang/String;

    invoke-virtual {v1, v2}, Ljava/util/ArrayList;->toArray([Ljava/lang/Object;)[Ljava/lang/Object;

    move-result-object v1

    check-cast v1, [Ljava/lang/String;

    return-object v1
.end method
