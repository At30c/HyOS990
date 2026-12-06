#!/usr/bin/env bash
# Dump the C++ vtables of an ARM64 ELF that exports its vtable symbols.
# Slots are read from the file (RELR keeps relative targets in place);
# symbolic slots come from the ABS64 relocations.
# Usage: vtables.sh LIB.so [CLASS-REGEX]
set -euo pipefail
lib=$1; filter=${2:-.}
here=$(cd "$(dirname "$0")" && pwd)
bin=${HYOS_LLVM_BIN:-$here/../../../../out/tools/audio/ndk-r25c/toolchains/llvm/prebuilt/linux-x86_64/bin}
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"$bin/llvm-nm" -D --defined-only "$lib" | awk '{print $1, $3}' | sort -u > "$tmp/syms"
"$bin/llvm-readelf" -r --wide "$lib" | awk '/R_AARCH64_(ABS64|GLOB_DAT)/ {print $1, $5}' > "$tmp/rel"
# program headers: vaddr offset filesz for LOAD segments
"$bin/llvm-readelf" -l --wide "$lib" | awk '$1=="LOAD" {print $3, $2, $5}' > "$tmp/load"
v2o() { local v=$((16#$1)); while read -r va off sz; do va=$((va)); off=$((off)); sz=$((sz));
  if (( v >= va && v < va + sz )); then echo $((v - va + off)); return; fi; done < "$tmp/load"; echo -1; }
dem() { "$bin/llvm-cxxfilt" "$1" | sed -E 's/std::__1:://g; s/basic_string<char, char_traits<char>, allocator<char> >/string/g; s/, allocator<[^<>]*(<[^<>]*>)?[^<>]*>//g'; }
"$bin/llvm-nm" -D --defined-only -S "$lib" | awk '$4 ~ /^_ZTV/ {print $1, $2, $4}' |
while read -r addr size sym; do
  name=$(dem "$sym"); [[ $name =~ $filter ]] || continue
  echo "== $name (size 0x$size)"
  off=$(v2o "$addr"); n=$((16#$size / 8))
  mapfile -t words < <(od -An -t x8 -v -j "$off" -N $((n*8)) "$lib" | tr -s ' ' '\n' | grep .)
  for ((i=0;i<n;i++)); do
    slot=$(printf '%016x' $((16#$addr + i*8)))
    r=$(awk -v s="$slot" '$1==s {print $2; exit}' "$tmp/rel")
    if [[ -n $r ]]; then a=$(awk -v n="$r" '$2==n {print $1; exit}' "$tmp/syms"); echo "  [$i] ext $(dem "$r")${a:+ @0x$a}"; continue; fi
    w=${words[$i]}
    if [[ $w == 0000000000000000 ]]; then echo "  [$i] 0"; continue; fi
    s=$(awk -v a="$w" '$1==a {print $2; exit}' "$tmp/syms")
    if [[ -n $s ]]; then echo "  [$i] $(dem "$s") @0x$w"; else echo "  [$i] 0x$w"; fi
  done
done
