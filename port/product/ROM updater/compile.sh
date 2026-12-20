#!/usr/bin/env bash
# HyOS990: HyperOS Updater (com.android.updater) as the ROM updater.
#
# Model: unica/mods/fotaagent from ShitStockMod (At30c/ShitStockModOrSomething fork of Salvo
# Giangreco's UN1CA, GPL-3.0-or-later), which does the same with the Samsung FotaAgent. The Java
# code in java/io/hyos/ota adapts the UpdateChecker, PartProxy and RecoveryScript from there.
#
# Edits to the Updater (each one requires a single match, otherwise the build fails):
#  1. y.b(): the miotaV3.php query becomes io.hyos.ota.UpdateQuery.json(), which builds the same
#     JSON response from the ROM manifest; the activeRom query (type 9) returns null.
#  2. Hosts update.miui.com / update.intl.miui.com become *.invalid (RFC 2606): activeRom,
#     stat, carrierChannel and incompatibleAppsList no longer reach Xiaomi.
#  3. R() (local version, ro.mi.os.version.incremental) now prefers ro.hyos.version: after
#     the reboot, the Updater only declares success if R() equals the installed version.
#  4. H$l, K$l... (installation task): writes /cache/recovery/openrecoveryscript for TWRP before
#     RecoverySystem.installPackage, on both routes (direct and password confirmation).
#  5. Application.onCreate: deletes a leftover openrecoveryscript and resumes the proxy.
#  6. network_security_config: allows HTTP on 127.0.0.1 (the DownloadManager applies the
#     Updater policy and would download from the local proxy only over HTTPS).
# The APK is signed with the project key (SIGN=true) and is protected against updates from the
# Xiaomi store by the system/Platform signature module.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies ota-updater check-deps 2>/dev/null || hyos_check_dependencies ota-updater check-deps

src="$HYOS_EXTRACT_HYPEROS/fs/product/app/Updater/Updater.apk"
[[ -f $src ]] || fail "original Updater.apk missing: $src"
work="$HYOS_BUILD_DIR/updater"
java_dir="$HYOS_MODULE_DIR/java"
out="$HYOS_BUILD_DIR/Updater.apk"
mkdir -p -- "$HYOS_BUILD_DIR" "$HYOS_OUTPUT_DIR"
rm -rf -- "$work" "$HYOS_BUILD_DIR/java"

# Own code: javac against stubs, d8 and baksmali (through apktool).
printf -- '- Compiling io.hyos.ota...\n' >&2
j="$HYOS_BUILD_DIR/java"
mkdir -p -- "$j/stubs" "$j/classes" "$j/dex"
mapfile -d '' stubs < <(find "$java_dir/stubs" -name '*.java' -print0)
mapfile -d '' sources < <(find "$java_dir/io" -name '*.java' -print0)
javac -nowarn --release 8 -d "$j/stubs" "${stubs[@]}" >&2
javac -nowarn --release 8 -cp "$j/stubs" -d "$j/classes" "${sources[@]}" >&2
mapfile -d '' classes < <(find "$j/classes" -name '*.class' -print0)
android-d8 --min-api 30 --output "$j/dex" "${classes[@]}" >&2
(cd -- "$j/dex" && zip -q -X ../ota.jar classes.dex)
apktool d -q -f -o "$j/dec" "$j/ota.jar" >&2
new=$(find "$j/dec" -path '*/io/hyos/ota/*.smali' | wc -l)
(( new >= 3 )) || fail "incomplete io.hyos.ota smali ($new files)."

printf -- '- Decompiling Updater.apk...\n' >&2
apktool d -q -f -o "$work" "$src" >&2
before=$("$ROOT/scripts/dex_info.sh" "$src" --classes)
smali_count=$(find "$work" -path "$work/smali*" -name '*.smali' | wc -l)
(( smali_count == before )) || fail "Decompilation lost classes: $before in the dex, $smali_count in smali."
[[ -z $(find "$work" -path '*/io/hyos/ota/*') ]] || fail 'io.hyos.ota already exists in the original Updater.'

# The new classes go into their own dex, so as not to push the 64K limit of the main dex.
[[ -d $work/smali ]] || fail 'smali folder missing in the decompiled Updater.'
n=2
while [[ -d $work/smali_classes$n ]]; do n=$((n + 1)); done
target="$work/smali_classes$n"
mkdir -p -- "$target/io/hyos"
cp -r -- "$j/dec/smali/io/hyos/ota" "$target/io/hyos/"

single() { # single DESCRIPTION FILES... -> prints the single file
    local desc=$1; shift
    [[ $# -eq 1 && -f ${1:-} ]] || fail "$desc: expected 1 file, found $#."
    printf '%s\n' "$1"
}
mapfile -t found < <(grep -rl --include='*.smali' -F '"/updates/miotaV3.php"' "$work"/smali* | \
    xargs -r grep -l '^\.method private b()Lcom/android/updater/UpdateInfo;$' || true)
query=$(single 'query class (y)' "${found[@]}")
mapfile -t found < <(grep -rlx --include='*.smali' -F '    const-string v0, "update.miui.com"' "$work"/smali* || true)
hosts=$(single 'hosts class' "${found[@]}")
mapfile -t found < <(grep -rl --include='*.smali' -F 'ro.mi.os.version.incremental' "$work"/smali* | \
    xargs -r grep -l '^\.method public static R()Ljava/lang/String;$' || true)
version=$(single 'local version class (R)' "${found[@]}")
# The obfuscator renames it between versions (H$l on nezha 4.0.5, K$l on mist 4.0.7): the AsyncTask
# that calls installPackage.
mapfile -t found < <(grep -rl --include='*.smali' -F 'Landroid/os/RecoverySystem;->installPackage(' "$work"/smali*/com/android/updater | \
    xargs -r grep -l '^\.super Landroid/os/AsyncTask;$' || true)
install=$(single 'installation task (H$l)' "${found[@]}")
class_i=$(sed -nE 's/^\.class (.* )?(L[^;]*;)$/\2/p' "$install")
[[ -n $class_i ]] || fail "installation task class name not found."
mapfile -t found < <(find "$work"/smali* -path '*/com/android/updater/Application.smali')
app=$(single 'Application' "${found[@]}")
nsc="$work/res/xml/network_security_config.xml"
[[ -f $nsc ]] || fail 'network_security_config.xml missing.'

# 1. y.b(): new body. y.c is the query type (9 = activeRom), y.a the Context.
class_y=$(sed -n 's/^\.class .* \(L[^;]*;\)$/\1/p' "$query")
CLASS=$class_y perl -0pi -e '
    my $c = $ENV{CLASS};
    my $new = ".method private b()Lcom/android/updater/UpdateInfo;\n"
      . "    .locals 3\n\n"
      . "    iget v0, p0, ${c}->c:I\n\n"
      . "    const/16 v1, 0x9\n\n"
      . "    if-ne v0, v1, :hyos_query\n\n"
      . "    const/4 v0, 0x0\n\n"
      . "    return-object v0\n\n"
      . "    :hyos_query\n"
      . "    iget-object v0, p0, ${c}->a:Landroid/content/Context;\n\n"
      . "    invoke-static {v0}, Lio/hyos/ota/UpdateQuery;->json(Landroid/content/Context;)Ljava/lang/String;\n\n"
      . "    move-result-object v1\n\n"
      . "    new-instance v2, Lcom/android/updater/UpdateInfo;\n\n"
      . "    invoke-direct {v2, v1, v0}, Lcom/android/updater/UpdateInfo;-><init>(Ljava/lang/String;Landroid/content/Context;)V\n\n"
      . "    return-object v2\n"
      . ".end method";
    my $n = s/^\.method private b\(\)Lcom\/android\/updater\/UpdateInfo;\n.*?^\.end method/$new/ms;
    $n == 1 or die "y.b() not replaced\n";
' "$query" || fail 'y.b() edit failed.'
grep -q "^    iget v0, p0, ${class_y//\$/\\$}->c:I$" "$query" && grep -q '^\.field private c:I$' "$query" && \
    grep -q '^\.field private a:Landroid/content/Context;$' "$query" || fail 'fields a/c of y differ from the expected ones.'

# 2. Xiaomi hosts.
perl -0pi -e '
    my $a = s/^    const-string v0, "update\.miui\.com"$/    const-string v0, "update.miui.invalid"/mg;
    my $b = s/^    const-string v0, "update\.intl\.miui\.com"$/    const-string v0, "update.intl.miui.invalid"/mg;
    ($a == 1 && $b == 1) or die "hosts: $a/$b\n";
' "$hosts" || fail 'hosts edit failed.'

# 3. R(): ro.hyos.version first.
perl -0pi -e '
    my $ins = "    const-string v0, \"ro.hyos.version\"\n\n"
      . "    const-string v1, \"\"\n\n"
      . "    invoke-static {v0, v1}, Lmiuix/core/util/SystemProperties;->get(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;\n\n"
      . "    move-result-object v0\n\n"
      . "    invoke-virtual {v0}, Ljava/lang/String;->isEmpty()Z\n\n"
      . "    move-result v1\n\n"
      . "    if-nez v1, :hyos_xiaomi_version\n\n"
      . "    return-object v0\n\n"
      . "    :hyos_xiaomi_version\n";
    my $n = s/^(\.method public static R\(\)Ljava\/lang\/String;\n    \.locals 2\n)/$1\n$ins/m;
    $n == 1 or die "R() not found with .locals 2\n";
' "$version" || fail 'R() edit failed.'

# 4. H$l.a([Void]): openrecoveryscript at the start (H$l.a is the package path).
CLASS=$class_i perl -0pi -e '
    my $ins = "    iget-object v0, p0, $ENV{CLASS}->a:Ljava/lang/String;\n\n"
      . "    invoke-static {v0}, Lio/hyos/ota/RecoveryScript;->prepare(Ljava/lang/String;)V\n";
    my $n = s/^(\.method protected varargs a\(\[Ljava\/lang\/Void;\)Ljava\/lang\/Void;\n    \.locals 7\n)/$1\n$ins/m;
    $n == 1 or die "H\$l.a not found\n";
    s/RecoverySystem;->installPackage/RecoverySystem;->installPackage/g >= 1 or die "installPackage missing\n";
' "$install" || fail 'H$l edit failed.'
grep -q '^\.field final synthetic a:Ljava/lang/String;$' "$install" || fail 'H$l.a is not the package path.'

# 5. Application.onCreate.
perl -0pi -e '
    my $n = s/^(\.method public onCreate\(\)V\n    \.locals \d+\n\n    invoke-super \{p0\}, [^\n]+->onCreate\(\)V\n)/$1\n    invoke-static {p0}, Lio\/hyos\/ota\/RecoveryScript;->onStart(Landroid\/content\/Context;)V\n/m;
    $n == 1 or die "Application.onCreate not found\n";
' "$app" || fail 'Application edit failed.'

# 6. HTTP on 127.0.0.1.
perl -0pi -e '
    my $n = s/(<domain-config cleartextTrafficPermitted="true">\n)/$1        <domain includeSubdomains="false">127.0.0.1<\/domain>\n/;
    $n == 1 or die "domain-config with HTTP not found\n";
' "$nsc" || fail 'network_security_config edit failed.'

{
    printf '== y.b() (%s)\n' "${query#"$work"/}"
    perl -0ne 'print "$1\n" if /(\.method private b\(\)Lcom\/android\/updater\/UpdateInfo;.*?\.end method)/s' "$query"
    printf '== hosts (%s)\n' "${hosts#"$work"/}"; grep -n 'miui\.invalid' "$hosts"
    printf '== R() (%s)\n' "${version#"$work"/}"; grep -n 'ro.hyos.version' "$version"
    printf '== H$l\n'; grep -n 'io/hyos/ota' "$install"
    printf '== Application\n'; grep -n 'io/hyos/ota' "$app"
    printf '== network_security_config\n'; grep -n '127.0.0.1' "$nsc"
} > "$HYOS_BUILD_DIR/edits.log"
cat -- "$HYOS_BUILD_DIR/edits.log" >&2

printf -- '- Rebuilding Updater.apk...\n' >&2
apktool b -q -o "$out" "$work" >&2
after=$("$ROOT/scripts/dex_info.sh" "$out" --classes)
(( after == before + new )) || fail "Rebuild: expected $((before + new)) classes, got $after."

mkdir -p -- "$HYOS_OUTPUT_DIR/product/app/Updater"
cp -- "$out" "$HYOS_OUTPUT_DIR/product/app/Updater/Updater.apk"
printf -- '- ROM updater: %s classes (+%s from io.hyos.ota), Xiaomi servers neutralized.\n' "$after" "$new" >&2
