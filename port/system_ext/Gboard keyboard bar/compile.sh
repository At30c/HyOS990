#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The MIUI keyboard bar (a strip below the keyboard with the keyboard switch and the clipboard) is
# drawn inside the keyboard process by InputMethodServiceInjector (miui-framework.jar), which only
# loads the bar plugin (com.miui.phrase, product/Gboard keyboard bar) for the packages of its
# sImeMinVersionSupport table: the Xiaomi builds of iFlytek, Sogou and Baidu and com.xiaomi.type.
# Gboard (com.google.android.inputmethod.latin, any version) is added to that table in the class
# initializer. miui-framework.jar is on the boot classpath: the prebuilt boot image no longer
# matches it (ART loads the framework classes without it until odrefresh compiles a new one on
# the device). HyOS990 project code.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps

src="$HYOS_PARTITION_DIR/framework/miui-framework.jar"
[[ -f $src ]] || fail "port miui-framework.jar missing: $src"
work="$HYOS_BUILD_DIR/miui-framework"
out_jar="$HYOS_BUILD_DIR/miui-framework.jar"

printf -- '- Decompiling miui-framework.jar for the keyboard bar...\n' >&2
apktool d -q -r -f -o "$work" "$src" >&2
classes_before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
injector=$(find "$work" -path '*/android/inputmethodservice/InputMethodServiceInjector.smali')
[[ -n $injector && $(wc -l <<< "$injector") == 1 ]] || fail 'InputMethodServiceInjector missing or repeated.'

# In <clinit>, v2 holds the int 1 used next for com.xiaomi.type: box it for Gboard, then restore it.
perl -0 -e '
    local $/; my $s = <STDIN>;
    my $n = ($s =~ s{(    const-string v5, "com\.baidu\.input_mi"\n\n    invoke-virtual \{v0, v5, v1\}, Ljava/util/HashMap;->put\(Ljava/lang/Object;Ljava/lang/Object;\)Ljava/lang/Object;\n)}{$1\n    # HyOS990: the MIUI keyboard bar also for Gboard.\n    sget-object v0, Landroid/inputmethodservice/InputMethodServiceInjector;->sImeMinVersionSupport:Ljava/util/HashMap;\n\n    const-string v1, "com.google.android.inputmethod.latin"\n\n    invoke-static {v2}, Ljava/lang/Integer;->valueOf(I)Ljava/lang/Integer;\n\n    move-result-object v2\n\n    invoke-virtual {v0, v1, v2}, Ljava/util/HashMap;->put(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;\n\n    const/4 v2, 0x1\n}g);
    $n == 1 or die "unexpected InputMethodServiceInjector.<clinit> ($n)\n";
    # v2 must still be the int 1 there: the next entry boxes it for com.xiaomi.type.
    $s =~ m{HyOS990: the MIUI keyboard bar also for Gboard.(?:(?!const-string).)*?const-string v1, "com\.google[^\n]*\n(?:(?!const-string).)*?const/4 v2, 0x1\n(?:(?!const-string).)*?const-string v1, "com\.xiaomi\.type"}s or die "com.xiaomi.type entry not after the insertion\n";
    print $s;
' < "$injector" > "$injector.new" || fail 'InputMethodServiceInjector edit failed.'
mv -- "$injector.new" "$injector"

printf -- '- Rebuilding miui-framework.jar...\n' >&2
apktool b -q --copy-original -o "$out_jar" "$work" >&2
"$HYOS_SIGN_APK" align "$out_jar" 2>/dev/null || fail 'miui-framework.jar alignment failed.'
classes_after=$("$ROOT/scripts/dex_info.sh" "$out_jar" --classes)
(( classes_after == classes_before )) || fail "Rebuild: expected $classes_before classes, got $classes_after."

mkdir -p -- "$HYOS_OUTPUT_DIR/system_ext/framework"
cp -- "$out_jar" "$HYOS_OUTPUT_DIR/system_ext/framework/miui-framework.jar"
printf -- '- Gboard keyboard bar: Gboard added to the MIUI keyboard bar table.\n' >&2
