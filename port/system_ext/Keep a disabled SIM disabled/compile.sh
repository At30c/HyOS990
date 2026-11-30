#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: a physical SIM disabled by the user stays disabled after a reboot (30/11/2026).
#
# The SIM toggle itself works (the LineageOS AIDL radio HAL accepts ENABLE_UICC_APPLICATIONS false
# and the subscription database keeps uicc_applications_enabled=0 across the reboot). But early at
# boot miui.telephony.DefaultSimManager.onInitDefaultSlot() sees a single available subscription
# (the eSIM of slot 2 only gets its slot index a few seconds later) and, since that only
# subscription is deactivated, starts DefaultSimManager$3: "single sim card,and the card is
# deactivated,so activate this card" -> IccCardActivateHelper.setIccCardActivate(slot, true).
# Log of 30/11/2026 05:38:15 (out/diagnostics/live-20261130/boot3.txt): cardCount=2,
# subinfoSize=1, then setUiccApplicationsEnabled(true) for the physical SIM.
#
# DefaultSimManager$3.run() now first waits up to 30 s (15 x 2 s) and returns without activating
# when more than one subscription becomes available; with a real single SIM (no eSIM) the
# Xiaomi behavior (never leave the only SIM disabled) is kept. HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps
src="$HYOS_PARTITION_DIR/framework/miui-telephony-common.jar"
[[ -f $src ]] || fail "port miui-telephony-common.jar missing: $src"
work="$HYOS_BUILD_DIR/miui-telephony-common"
out_jar="$HYOS_BUILD_DIR/miui-telephony-common.jar"
printf -- '- Decompiling miui-telephony-common.jar...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
cls=$(find "$work" -path '*/miui/telephony/DefaultSimManager$3.smali')
[[ -n $cls && $(wc -l <<< "$cls") == 1 ]] || fail 'DefaultSimManager$3 missing or repeated.'
grep -q 'so activate this card' "$cls" || fail 'DefaultSimManager$3 is not the SIM reactivation thread.'
perl -0 -e '
    local $/; my $s = <STDIN>;
    my $wait = join "", map { "    $_\n" } (
        "# HyOS990: wait up to 30 s for a second subscription (the eSIM gets its slot later).",
        "const/16 v2, 0xf",
        ":hyos_wait",
        "const-wide/16 v0, 0x7d0",
        ":hyos_try_start",
        "invoke-static {v0, v1}, Ljava/lang/Thread;->sleep(J)V",
        ":hyos_try_end",
        ".catch Ljava/lang/InterruptedException; {:hyos_try_start .. :hyos_try_end} :hyos_check",
        ":hyos_check",
        "invoke-static {}, Lmiui/telephony/SubscriptionManager;->getDefault()Lmiui/telephony/SubscriptionManager;",
        "move-result-object v0",
        "invoke-virtual {v0}, Lmiui/telephony/SubscriptionManager;->getAvailableSubscriptionInfoList()Ljava/util/List;",
        "move-result-object v0",
        "if-eqz v0, :hyos_next",
        "invoke-interface {v0}, Ljava/util/List;->size()I",
        "move-result v0",
        "const/4 v1, 0x1",
        "if-le v0, v1, :hyos_next",
        "return-void",
        ":hyos_next",
        "add-int/lit8 v2, v2, -0x1",
        "if-gtz v2, :hyos_wait",
    );
    my $n = ($s =~ s{(\.method public (?:[a-z-]+ )*run\(\)V\n    \.locals 3\n)}{$1\n$wait}s);
    $n == 1 or die "unexpected DefaultSimManager\$3.run ($n)\n";
    print $s;
' < "$cls" > "$cls.new" || fail 'DefaultSimManager$3 edit failed.'
mv -- "$cls.new" "$cls"
printf -- '- Rebuilding miui-telephony-common.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'miui-telephony-common.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || fail "Rebuild: expected $classes_before classes, got $classes_after."
mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system_ext/framework/miui-telephony-common.jar"
printf -- '- DefaultSimManager: disabled SIM no longer re-enabled while the eSIM is not listed yet.\n' >&2
