#!/usr/bin/env bash
source "$(dirname "$0")/common.sh"
[[ $# -ge 1 && $# -le 2 ]] || die "Usage: $0 backup.bin [port]"
[[ -f $1 ]] || die "Missing backup"
file=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
if [[ -f "$file.sha256" ]]; then
  expected=$(awk 'NR==1 {print $1}' "$file.sha256")
  actual=$(shasum -a 256 "$file" | awk '{print $1}')
  [[ $expected == "$actual" ]] || die "Checksum mismatch"
else echo "Warning: no checksum file" >&2; fi
select_device "${2:-}"
[[ $(bytes "$file") == "$size" ]] || die "Backup size mismatch"
read -r -p "Overwrite all flash on $port with $file? Type RESTORE: " answer
[[ $answer == RESTORE ]] || die "Cancelled"
"${tool[@]}" "${extra[@]}" --port "$port" "$cmd_write_flash" 0x0 "$file"
if "${tool[@]}" "$cmd_verify_flash" --help >/dev/null 2>&1; then
  "${tool[@]}" "${extra[@]}" --port "$port" "$cmd_verify_flash" 0x0 "$file"
else echo "Separate verify-flash unavailable" >&2; fi
