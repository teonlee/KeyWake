#!/usr/bin/env bash
source "$(dirname "$0")/common.sh"
[[ $# -le 2 ]] || die "Usage: $0 [port] [4MB|16MB]"
select_device "${1:-}"
case "$size/${2:-}" in
  */|4194304/4MB|4194304/4194304|4194304/0x400000|16777216/16MB|16777216/16777216|16777216/0x1000000) ;;
  *) die "Requested size does not match detected flash" ;;
esac
mkdir -p "$root/backups"
cd "$root/backups"
name="${board}_factory_$(date +%Y%m%d_%H%M%S).bin"
[[ ! -e $name ]] || die "Backup already exists"
tmp=$(mktemp .factory.XXXXXXXX)
trap 'rm -f "$tmp"' EXIT
"${tool[@]}" "${extra[@]}" --port "$port" "$cmd_read_flash" 0 "$(printf '0x%x' "$size")" "$tmp"
[[ $(bytes "$tmp") == "$size" ]] || die "Incomplete backup"
mv "$tmp" "$name"
shasum -a 256 "$name" | tee "$name.sha256"
