#!/usr/bin/env bash
source "$(dirname "$0")/common.sh"
[[ $# -le 1 ]] || die "Usage: $0 [port]"
upload esp32s3_zero "${1:-}"
