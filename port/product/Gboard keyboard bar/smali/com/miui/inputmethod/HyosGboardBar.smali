.class public final Lcom/miui/inputmethod/HyosGboardBar;
.super Ljava/lang/Object;
.source "HyosGboardBar.java"

# HyOS990 (GPL-3.0-or-later): Gboard pads its InputView by the navigation bar inset (55 px on the M21s),
# which the MIUI keyboard bar below it already covers, leaving an empty band between the keys and the bar.
# While the bar is visible the padding is cleared, and kept cleared when Gboard applies it again.

.field private static sBar:Landroid/view/View;

.field private static final sPad:Lcom/miui/inputmethod/HyosGboardBar$Pad;


.method static constructor <clinit>()V
    .locals 1
    new-instance v0, Lcom/miui/inputmethod/HyosGboardBar$Pad;
    invoke-direct {v0}, Lcom/miui/inputmethod/HyosGboardBar$Pad;-><init>()V
    sput-object v0, Lcom/miui/inputmethod/HyosGboardBar;->sPad:Lcom/miui/inputmethod/HyosGboardBar$Pad;
    return-void
.end method

.method public static fix(Landroid/view/ViewGroup;Landroid/content/Context;)V
    .locals 5

    if-eqz p0, :done
    invoke-virtual {p0}, Landroid/view/View;->getContext()Landroid/content/Context;
    move-result-object v0
    invoke-virtual {v0}, Landroid/content/Context;->getPackageName()Ljava/lang/String;
    move-result-object v0
    const-string v1, "com.google.android.inputmethod.latin"
    invoke-virtual {v1, v0}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z
    move-result v0
    if-eqz v0, :done

    sput-object p0, Lcom/miui/inputmethod/HyosGboardBar;->sBar:Landroid/view/View;

    invoke-virtual {p0}, Landroid/view/View;->getParent()Landroid/view/ViewParent;
    move-result-object v0
    instance-of v1, v0, Landroid/view/View;
    if-eqz v1, :done
    check-cast v0, Landroid/view/View;

    invoke-static {}, Landroid/content/res/Resources;->getSystem()Landroid/content/res/Resources;
    move-result-object v1
    const-string v2, "inputArea"
    const-string v3, "id"
    const-string v4, "android"
    invoke-virtual {v1, v2, v3, v4}, Landroid/content/res/Resources;->getIdentifier(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I
    move-result v2
    if-eqz v2, :done
    invoke-virtual {v0, v2}, Landroid/view/View;->findViewById(I)Landroid/view/View;
    move-result-object v0
    instance-of v1, v0, Landroid/view/ViewGroup;
    if-eqz v1, :done
    check-cast v0, Landroid/view/ViewGroup;
    invoke-virtual {v0}, Landroid/view/ViewGroup;->getChildCount()I
    move-result v1
    if-eqz v1, :done
    const/4 v1, 0x0
    invoke-virtual {v0, v1}, Landroid/view/ViewGroup;->getChildAt(I)Landroid/view/View;
    move-result-object v0
    if-eqz v0, :done

    sget-object v1, Lcom/miui/inputmethod/HyosGboardBar;->sPad:Lcom/miui/inputmethod/HyosGboardBar$Pad;
    invoke-virtual {v0, v1}, Landroid/view/View;->removeOnLayoutChangeListener(Landroid/view/View$OnLayoutChangeListener;)V
    invoke-virtual {v0, v1}, Landroid/view/View;->addOnLayoutChangeListener(Landroid/view/View$OnLayoutChangeListener;)V
    invoke-static {v0}, Lcom/miui/inputmethod/HyosGboardBar;->clear(Landroid/view/View;)V

    :done
    return-void
.end method

.method static clear(Landroid/view/View;)V
    .locals 4

    sget-object v0, Lcom/miui/inputmethod/HyosGboardBar;->sBar:Landroid/view/View;
    if-eqz v0, :ret
    invoke-virtual {v0}, Landroid/view/View;->getVisibility()I
    move-result v0
    if-nez v0, :ret

    invoke-virtual {p0}, Landroid/view/View;->getPaddingBottom()I
    move-result v0
    if-eqz v0, :ret
    invoke-virtual {p0}, Landroid/view/View;->getPaddingLeft()I
    move-result v1
    invoke-virtual {p0}, Landroid/view/View;->getPaddingTop()I
    move-result v2
    invoke-virtual {p0}, Landroid/view/View;->getPaddingRight()I
    move-result v3
    const/4 v0, 0x0
    invoke-virtual {p0, v1, v2, v3, v0}, Landroid/view/View;->setPadding(IIII)V

    :ret
    return-void
.end method
