#!/usr/bin/env bash
source "$(dirname "$0")/common.sh"
if [[ ${1:-} == --skip-backup-check ]]; then
  shift
else
  found=no
  for image in "$root"/backups/atk_esp32s3_box_factory_*.bin; do
    if [[ -f $image && $(bytes "$image") == 16777216 ]]; then found=yes; break; fi
  done
  [[ $found == yes ]] || die "Back up the BOX first with scripts/backup_factory_firmware.sh"
fi
[[ $# -le 1 ]] || die "Usage: $0 [--skip-backup-check] [port]"
upload atk_esp32s3_box "${1:-}"
