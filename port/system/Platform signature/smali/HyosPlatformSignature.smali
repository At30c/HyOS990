# HyOS990: additional platform signature for the PackageManager (services.jar).
# EXPLICIT BASE: "Allow custom platform signature" patch from UN1CA
# (https://github.com/salvogiangri/UN1CA, unica/patches/signature, authors salvogiangri
# and ata-kaner, GPL-3.0-or-later; version from the At30c/ShitStockModOrSomething fork).
# Original logic kept: createSignatures (list of certificates in hexadecimal),
# comparison with PackageManagerServiceUtils.compareSignatureArrays and swap of the
# package SigningDetails for those of the platform package ("android").
# HyOS990 adaptations (2026): everything in its own class, called only by applyPolicy
# (HyperOS 17 keeps private the fields the original reads from InstallPackageHelper);
# the swap happens in the scanPackageNew applyPolicy, after the certificates are collected,
# and only for system apps (isSystemApp), not for regular apps installed by the user.
# @CERTIFICATE@ is replaced by compile.sh with the key DER (scripts/sign_apk.sh cert-hex).
.class public final Lcom/android/server/pm/HyosPlatformSignature;
.super Ljava/lang/Object;
.source "HyosPlatformSignature.java"


# static fields
.field private static sSignatures:[Landroid/content/pm/Signature;

# HyOS990: system packages signed with the project key (filled in by
# setCustomSignatures during the boot scan). They only accept updates with the same key.
.field private static final sProtected:Ljava/util/Set;


# direct methods
.method static constructor <clinit>()V
    .locals 1

    new-instance v0, Ljava/util/HashSet;

    invoke-direct {v0}, Ljava/util/HashSet;-><init>()V

    invoke-static {v0}, Ljava/util/Collections;->synchronizedSet(Ljava/util/Set;)Ljava/util/Set;

    move-result-object v0

    sput-object v0, Lcom/android/server/pm/HyosPlatformSignature;->sProtected:Ljava/util/Set;

    return-void
.end method

.method public static createSignatures([Ljava/lang/String;)[Landroid/content/pm/Signature;
    .locals 5

    array-length v0, p0

    new-array v1, v0, [Landroid/content/pm/Signature;

    const/4 v2, 0x0

    :goto_0
    if-ge v2, v0, :cond_0

    new-instance v3, Landroid/content/pm/Signature;

    aget-object v4, p0, v2

    invoke-direct {v3, v4}, Landroid/content/pm/Signature;-><init>(Ljava/lang/String;)V

    aput-object v3, v1, v2

    add-int/lit8 v2, v2, 0x1

    goto :goto_0

    :cond_0
    return-object v1
.end method

.method public static getSignatures()[Landroid/content/pm/Signature;
    .locals 2

    sget-object v0, Lcom/android/server/pm/HyosPlatformSignature;->sSignatures:[Landroid/content/pm/Signature;

    if-nez v0, :cond_0

    const-string v1, "@CERTIFICATE@"

    filled-new-array {v1}, [Ljava/lang/String;

    move-result-object v1

    invoke-static {v1}, Lcom/android/server/pm/HyosPlatformSignature;->createSignatures([Ljava/lang/String;)[Landroid/content/pm/Signature;

    move-result-object v0

    sput-object v0, Lcom/android/server/pm/HyosPlatformSignature;->sSignatures:[Landroid/content/pm/Signature;

    :cond_0
    return-object v0
.end method

# signedWithCustomSignatures from the original: true if the signatures are exactly those of the
# project key.
.method public static signedWithCustomSignatures([Landroid/content/pm/Signature;)Z
    .locals 1

    if-nez p0, :cond_0

    const/4 v0, 0x0

    return v0

    :cond_0
    invoke-static {}, Lcom/android/server/pm/HyosPlatformSignature;->getSignatures()[Landroid/content/pm/Signature;

    move-result-object v0

    invoke-static {v0, p0}, Lcom/android/server/pm/PackageManagerServiceUtils;->compareSignatureArrays([Landroid/content/pm/Signature;[Landroid/content/pm/Signature;)I

    move-result v0

    if-nez v0, :cond_1

    const/4 v0, 0x1

    return v0

    :cond_1
    const/4 v0, 0x0

    return v0
.end method

# setCustomSignatures from the original: a package signed with the project key receives the
# platform SigningDetails. Returns true when it swapped (applyPolicy then marks it
# as signed with the platform key).
.method public static setCustomSignatures(Lcom/android/internal/pm/parsing/pkg/ParsedPackage;Lcom/android/server/pm/pkg/AndroidPackage;)Z
    .locals 1

    if-eqz p1, :cond_0

    invoke-interface {p0}, Lcom/android/internal/pm/parsing/pkg/ParsedPackage;->getSigningDetails()Landroid/content/pm/SigningDetails;

    move-result-object v0

    if-eqz v0, :cond_0

    invoke-virtual {v0}, Landroid/content/pm/SigningDetails;->getSignatures()[Landroid/content/pm/Signature;

    move-result-object v0

    invoke-static {v0}, Lcom/android/server/pm/HyosPlatformSignature;->signedWithCustomSignatures([Landroid/content/pm/Signature;)Z

    move-result v0

    if-eqz v0, :cond_0

    invoke-interface {p1}, Lcom/android/server/pm/pkg/AndroidPackage;->getSigningDetails()Landroid/content/pm/SigningDetails;

    move-result-object v0

    invoke-interface {p0, v0}, Lcom/android/internal/pm/parsing/pkg/ParsedPackage;->setSigningDetails(Landroid/content/pm/SigningDetails;)Lcom/android/internal/pm/parsing/pkg/ParsedPackage;

    # HyOS990: records the package as protected against updates with another key.
    invoke-interface {p0}, Lcom/android/internal/pm/parsing/pkg/ParsedPackage;->getPackageName()Ljava/lang/String;

    move-result-object v0

    if-eqz v0, :cond_1

    sget-object p1, Lcom/android/server/pm/HyosPlatformSignature;->sProtected:Ljava/util/Set;

    invoke-interface {p1, v0}, Ljava/util/Set;->add(Ljava/lang/Object;)Z

    :cond_1
    const/4 v0, 0x1

    return v0

    :cond_0
    const/4 v0, 0x0

    return v0
.end method

# HyOS990: update blocked? True when the system package was signed with the
# project key (the port modified it, e.g. the Updater) and the new APK does not carry that key.
# Prevents the Xiaomi store from replacing a modified app with the original, even with the
# Xiaomi platform key (which the system package received through setCustomSignatures).
# Called by InstallPackageHelper.preparePackageLI, in the replacement branch.
.method public static updateBlocked(Ljava/lang/String;Lcom/android/internal/pm/parsing/pkg/ParsedPackage;)Z
    .locals 3

    const/4 v0, 0x0

    if-eqz p0, :cond_0

    sget-object v1, Lcom/android/server/pm/HyosPlatformSignature;->sProtected:Ljava/util/Set;

    invoke-interface {v1, p0}, Ljava/util/Set;->contains(Ljava/lang/Object;)Z

    move-result v1

    if-eqz v1, :cond_0

    if-eqz p1, :cond_1

    invoke-interface {p1}, Lcom/android/internal/pm/parsing/pkg/ParsedPackage;->getSigningDetails()Landroid/content/pm/SigningDetails;

    move-result-object v1

    if-eqz v1, :cond_1

    invoke-virtual {v1}, Landroid/content/pm/SigningDetails;->getSignatures()[Landroid/content/pm/Signature;

    move-result-object v1

    invoke-static {v1}, Lcom/android/server/pm/HyosPlatformSignature;->signedWithCustomSignatures([Landroid/content/pm/Signature;)Z

    move-result v1

    if-nez v1, :cond_0

    :cond_1
    const-string v1, "HyOS990"

    new-instance v2, Ljava/lang/StringBuilder;

    invoke-direct {v2}, Ljava/lang/StringBuilder;-><init>()V

    const-string v0, "Update refused: "

    invoke-virtual {v2, v0}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    invoke-virtual {v2, p0}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    const-string v0, " was modified by HyOS990 and only accepts an APK with the project key"

    invoke-virtual {v2, v0}, Ljava/lang/StringBuilder;->append(Ljava/lang/String;)Ljava/lang/StringBuilder;

    invoke-virtual {v2}, Ljava/lang/StringBuilder;->toString()Ljava/lang/String;

    move-result-object v2

    invoke-static {v1, v2}, Landroid/util/Slog;->w(Ljava/lang/String;Ljava/lang/String;)I

    const/4 v0, 0x1

    :cond_0
    return v0
.end method
