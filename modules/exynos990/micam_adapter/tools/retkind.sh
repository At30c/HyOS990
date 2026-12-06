#!/usr/bin/env bash
# Guess the return convention of ARM64 functions; follows tail calls (also through the
# PLT when the target is defined in the same library).
# Usage: retkind.sh LIB ADDR...   prints: ADDR KIND
#   KIND: sret (writes through x8 first), w0, x0, void, ? ; "+" joins kinds of several returns
set -euo pipefail
lib=$1; shift
here=$(cd "$(dirname "$0")" && pwd)
bin=${HYOS_LLVM_BIN:-$here/../../../../out/tools/audio/ndk-r25c/toolchains/llvm/prebuilt/linux-x86_64/bin}
syms=$(mktemp); trap 'rm -f "$syms"' EXIT
"$bin/llvm-nm" -D --defined-only "$lib" | awk '{print $1, $3}' > "$syms"
body() {
  "$bin/llvm-objdump" -d --no-show-raw-insn --start-address=$(($1)) --stop-address=$(($1+0x800)) "$lib" |
  awk '/^[[:space:]]+[0-9a-f]+:/ {sub(/^[[:space:]]+[0-9a-f]+:[[:space:]]+/,""); print}' |
  awk '{l[NR]=$0} END{for(i=1;i<=NR;i++){print l[i]; if (l[i] ~ /^(ret|b[[:space:]]+0x|udf)/ ){n=l[i+1]; if (i==NR || n ~ /^(nop|udf|hint|paciasp|sub[[:space:]]+sp, sp|stp[[:space:]]+x[0-9]+, x[0-9]+, \[sp, #-[0-9]+\]!|str[[:space:]]+x[0-9]+, \[sp, #-[0-9]+\]!)/) exit}}}'
}
classify() { # addr depth
  local a=$1 d=$2 b sret=no kinds t name ta
  b=$(body "$a")
  if printf '%s\n' "$b" | grep -E '(x8|w8)' | head -1 | grep -qE '^(mov[[:space:]]+x[0-9]+, x8$|st[rpu]\S*[[:space:]].*\[x8)'; then sret=yes; fi
  kinds=$(printf '%s\n' "$b" | awk '
    {line[NR]=$0}
    /^ret/ { k="void"; for(i=NR-1;i>NR-10 && i>0;i--){ l=line[i];
        if (l ~ /^(ldp|ldr)[[:space:]]+x(29|19|2[0-9]),/ || l ~ /^add[[:space:]]+sp/ || l ~ /^hint/ || l ~ /^ldp[[:space:]]+d[0-9]/) continue;
        if (l ~ /^b(l)?[[:space:]]/) {k="call"; break}
        if (l ~ /^[a-z]+[[:space:]]+w0,/) {k="w0"; break}
        if (l ~ /^[a-z]+[[:space:]]+x0,/) {k="x0"; break}
        if (l ~ /^(ldp|ldr)[[:space:]]+x0, x1/ || l ~ /^stp?[[:space:]]+/ ) {continue}
        }
      print k }' | sort -u | paste -sd+)
  t=$(printf '%s\n' "$b" | grep -E '^b[[:space:]]+0x' | tail -1 || true)
  if [[ -n $t && $d -lt 3 ]]; then
    name=$(sed -nE 's/.*<([^>@+]+)(@plt)?>.*/\1/p' <<<"$t")
    ta=$(awk -v n="$name" '$2==n {print "0x"$1; exit}' "$syms")
    [[ -z $ta ]] && ta=$(sed -nE 's/^b[[:space:]]+(0x[0-9a-f]+).*/\1/p' <<<"$t")
    if [[ -n $name && -n $(awk -v n="$name" '$2==n' "$syms") || $t != *@plt* ]]; then
      kinds="${kinds:+$kinds+}tail:$(classify "$ta" $((d+1)))"
    else
      kinds="${kinds:+$kinds+}tail:ext($name)"
    fi
  fi
  [[ $sret == yes ]] && kinds="sret${kinds:+ ($kinds)}"
  printf '%s' "${kinds:-?}"
}
for a in "$@"; do printf '0x%x %s\n' "$(($a))" "$(classify "$a" 0)"; done
