#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Plugin side of the MIUI keyboard bar for Gboard (system_ext/Gboard keyboard bar enables it in
# miui-framework.jar). InputMethodBottomManager (MIUIFrequentPhrase, com.miui.phrase) keeps its own
# copy of the keyboard table, used for the version check, the keyboard switch list and the
# clipboard: Gboard is added there too. Gboard pads its InputView by the navigation bar inset (55 px
# on the M21s), which the bar already covers, so an empty band showed between the keys and the bar:
# HyosGboardBar (smali/, own code) clears that padding while the bar is visible, from
# changeViewForMiuiBottom and from a layout listener when Gboard sets it again. HyOS990 project code.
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

printf -- '- Rebuilding MIUIFrequentPhrase.apk...\n' >&2
apktool b -q -o "$out" "$work" >&2
after=$("$ROOT/scripts/dex_info.sh" "$out" --classes)
(( after == before + 2 )) || fail "Rebuild: expected $((before + 2)) classes, got $after."
mkdir -p -- "$HYOS_OUTPUT_DIR/product/app/MIUIFrequentPhrase"
cp -- "$out" "$HYOS_OUTPUT_DIR/product/app/MIUIFrequentPhrase/MIUIFrequentPhrase.apk"
printf -- '- Gboard keyboard bar: plugin table and Gboard padding.\n' >&2
