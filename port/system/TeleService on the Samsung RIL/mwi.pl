# HyOS990: NotificationMgr.updateMwi(subId, visible, isRefresh) of TeleService no longer re-posts
# the voicemail notification on a refresh when it is already visible for that subscription.
# updatePhoneStateListeners(isRefresh=true) runs on every subscription change (on the S20+ a SIM
# whose registration is denied changes its carrier name every ~2 minutes), and each re-post woke
# the HyperOS AOD notification effect ("phantom" edge glow). stdin -> stdout. GPL-3.0-or-later.
local $/; my $s = <STDIN>;
my $hook = <<'SMALI';

    move-object/from16 v1, p0

    move/from16 v2, p1

    move/from16 v3, p2

    move/from16 v4, p3

    if-eqz v4, :hyos_mwi_post

    if-eqz v3, :hyos_mwi_post

    iget-object v0, v1, Lcom/android/phone/NotificationMgr;->mMwiVisible:Landroid/util/ArrayMap;

    invoke-static {v2}, Ljava/lang/Integer;->valueOf(I)Ljava/lang/Integer;

    move-result-object v5

    invoke-virtual {v0, v5}, Landroid/util/ArrayMap;->get(Ljava/lang/Object;)Ljava/lang/Object;

    move-result-object v0

    sget-object v5, Ljava/lang/Boolean;->TRUE:Ljava/lang/Boolean;

    invoke-virtual {v5, v0}, Ljava/lang/Boolean;->equals(Ljava/lang/Object;)Z

    move-result v0

    if-eqz v0, :hyos_mwi_post

    return-void

    :hyos_mwi_post
SMALI
my $n = ($s =~ s/(^\.method updateMwi\(IZZ\)V\n    \.locals (\d+)\n)/$2 >= 6 ? "$1$hook" : die "too few locals\n"/me);
$n == 1 or die "unexpected NotificationMgr.updateMwi(IZZ)V ($n)\n";
print $s;
