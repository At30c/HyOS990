#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Plugin side of the MIUI keyboard bar for Gboard (system_ext/Gboard keyboard bar enables it in
# miui-framework.jar). InputMethodBottomManager (MIUIFrequentPhrase, com.miui.phrase) keeps its own
# copy of the keyboard table, used for the version check, the keyboard switch list and the
# clipboard: Gboard is added there too. Gboard pads its InputView by the navigation bar inset (55 px
# on the M21s), which the bar already covers, so an empty band showed between the keys and the bar:
# HyosGboardBar (smali/, own code) clears that padding while the bar is visible, from
# changeViewForMiuiBottom and before each frame when Gboard sets it again (the frame is cancelled so
# the IME window is measured again without it). HyOS990 project code.
# The clipboard history lives in the plugin app's InputProvider (content://com.miui.phrase.input.provider),
# which answers only the keyboards of a package list and, for inserts, of a certificate SHA-1 list: Gboard
# was refused ("Permission Denied", empty clipboard). Gboard is added to both, with the SHA-1 of its
# original certificate (what GET_SIGNATURES returns for a rotated key) and of the current one.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/app/MIUIFrequentPhrase/MIUIFrequentPhrase.apk"
[[ -f $src ]] || fail "port MIUIFrequentPhrase.apk missing: $src"
work="$HYOS_BUILD_DIR/MIUIFrequentPhrase"
out="$HYOS_BUILD_DIR/MIUIFrequentPhrase.apk"

printf -- '- Decompiling MIUIFrequentPhrase.apk for the keyboard bar...\n' >&2
apktool d -q -r -f -o "$work" "$src" >&2
before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
mgr=$(find "$work" -path '*/com/miui/inputmethod/InputMethodBottomManager.smali')
[[ -n $mgr && $(wc -l <<< "$mgr") == 1 ]] || fail 'InputMethodBottomManager missing or repeated.'
dir=${mgr%/*}
[[ ! -e $dir/HyosGboardBar.smali ]] || fail 'HyosGboardBar already present.'
cp -- "$HYOS_MODULE_DIR"/smali/com/miui/inputmethod/*.smali "$dir/"

perl -0 -e '
    local $/; my $s = <STDIN>;
    # Table: right after com.xiaomi.type, with the same boxed 1 (v9).
    my $n = ($s =~ s{(    const-string v10, "com\.xiaomi\.type"\n\n    invoke-virtual \{v0, v10, v9\}, Ljava/util/HashMap;->put\(Ljava/lang/Object;Ljava/lang/Object;\)Ljava/lang/Object;\n)}{$1\n    # HyOS990: Gboard gets the keyboard bar too.\n    const-string v10, "com.google.android.inputmethod.latin"\n\n    invoke-virtual {v0, v10, v9}, Ljava/util/HashMap;->put(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;\n}g);
    $n == 1 or die "unexpected InputMethodBottomManager.<clinit> ($n)\n";
    # Padding: at the start of changeViewForMiuiBottom(bar, context), once its arguments are in v0/v1.
    $n = ($s =~ s{(\.method private static changeViewForMiuiBottom\(Landroid/view/ViewGroup;Landroid/content/Context;\)V\n    \.locals \d+\n(?:.*\n){0,6}?    move-object/from16 v0, p0\n(?:.*\n){0,3}?    move-object/from16 v1, p1\n)}{$1\n    invoke-static {v0, v1}, Lcom/miui/inputmethod/HyosGboardBar;->fix(Landroid/view/ViewGroup;Landroid/content/Context;)V\n}g);
    $n == 1 or die "unexpected changeViewForMiuiBottom ($n)\n";
    print $s;
' < "$mgr" > "$mgr.new" || fail 'InputMethodBottomManager edit failed.'
mv -- "$mgr.new" "$mgr"

prov=$(find "$work" -path '*/com/miui/provider/InputProvider.smali')
[[ -n $prov && $(wc -l <<< "$prov") == 1 ]] || fail 'InputProvider missing or repeated.'
perl -0 -e '
    local $/; my $s = <STDIN>;
    # Package list (query, update, delete and insert): Gboard as a fifth entry, in the free v4.
    my $n = ($s =~ s{(    const-string v3, "com\.iflytek\.inputmethod\.miui"\n\n)(    filled-new-array \{v2, v3, v0, v1\}, \[Ljava/lang/String;\n)}{$1    # HyOS990: Gboard may read the clipboard history.\n    const-string v4, "com.google.android.inputmethod.latin"\n\n    filled-new-array {v2, v3, v0, v1, v4}, [Ljava/lang/String;\n}g);
    $n == 1 or die "unexpected InputProvider package list ($n)\n";
    # Certificate list (insert): copied into a longer array with the two Gboard certificates.
    $n = ($s =~ s{(    const-string v4, "48b22e70ca7b1711bcd247afee0acdaead10c454"\n\n    filled-new-array \{v2, v3, v4, v0, v1\}, \[Ljava/lang/String;\n\n    move-result-object v0\n)}{$1
    # HyOS990: Gboard certificates, original (returned for its rotated key) and current.
    array-length v1, v0
    add-int/lit8 v2, v1, 0x2
    new-array v2, v2, [Ljava/lang/String;
    const/4 v3, 0x0
    invoke-static {v0, v3, v2, v3, v1}, Ljava/lang/System;->arraycopy(Ljava/lang/Object;ILjava/lang/Object;II)V
    const-string v3, "38918a453d07199354f8b19af05ec6562ced5788"
    aput-object v3, v2, v1
    add-int/lit8 v1, v1, 0x1
    const-string v3, "bd32424203e0fb25f36b57e5aa356f9bdd1da998"
    aput-object v3, v2, v1
    move-object v0, v2
}g);
    $n == 1 or die "unexpected InputProvider certificate list ($n)\n";
    $s =~ /\.method static constructor <clinit>\(\)V\n    \.locals ([5-9]|\d\d)\n/ or die "InputProvider.<clinit> has fewer than 5 registers\n";
    print $s;
' < "$prov" > "$prov.new" || fail 'InputProvider edit failed.'
mv -- "$prov.new" "$prov"

printf -- '- Rebuilding MIUIFrequentPhrase.apk...\n' >&2
apktool b -q -o "$out" "$work" >&2
after=$("$ROOT/scripts/dex_info.sh" "$out" --classes)
(( after == before + 2 )) || fail "Rebuild: expected $((before + 2)) classes, got $after."
mkdir -p -- "$HYOS_OUTPUT_DIR/product/app/MIUIFrequentPhrase"
cp -- "$out" "$HYOS_OUTPUT_DIR/product/app/MIUIFrequentPhrase/MIUIFrequentPhrase.apk"
printf -- '- Gboard keyboard bar: plugin table, Gboard padding and clipboard access.\n' >&2
