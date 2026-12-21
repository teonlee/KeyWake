#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
die() { echo "$*" >&2; exit 1; }
bytes() {
  if [[ $(uname) == Darwin ]]; then stat -f%z "$1"; else stat -c%s "$1"; fi
}
select_device() {
  port=${1:-}
  if [[ -z $port ]]; then
    shopt -s nullglob
    ports=(/dev/cu.usbmodem* /dev/cu.usbserial* /dev/cu.wchusbserial*)
    case ${#ports[@]} in
      0) die "No Mac serial device found. Specify a port." ;;
      1) port=${ports[0]} ;;
      *) select port in "${ports[@]}"; do [[ -n $port ]] && break; done
         [[ -n $port ]] || die "No port selected" ;;
    esac
  fi
  bundled="$HOME/.platformio/packages/tool-esptool/esptool"
  if [[ -x "$root/.venv/bin/esptool" ]]; then tool=("$root/.venv/bin/esptool")
  elif [[ -x "$root/.venv/bin/esptool.py" ]]; then tool=("$root/.venv/bin/esptool.py")
  elif command -v esptool >/dev/null; then tool=(esptool)
  elif command -v esptool.py >/dev/null; then tool=(esptool.py)
  elif [[ -x $bundled ]]; then tool=("$bundled")
  elif python3 -c 'import esptool' 2>/dev/null; then tool=(python3 -m esptool)
  else tool=(python -m esptool); fi
  # esptool v5 uses hyphenated commands; v4 uses underscores.
  if "${tool[@]}" read-flash --help >/dev/null 2>&1 && ! "${tool[@]}" read-flash --help 2>&1 | grep -q 'invalid choice'; then
    cmd_flash_id=flash-id; cmd_read_flash=read-flash; cmd_write_flash=write-flash; cmd_verify_flash=verify-flash
  else
    cmd_flash_id=flash_id; cmd_read_flash=read_flash; cmd_write_flash=write_flash; cmd_verify_flash=verify_flash
  fi
  # The ALIENTEK BOX CH343 UART link fails stub upload ("Failed to write to target RAM"),
  # so talk to the ROM loader directly. Override with ESPTOOL_EXTRA_ARGS="" to use the stub.
  extra=(--no-stub)
  if [[ -n ${ESPTOOL_EXTRA_ARGS+x} ]]; then extra=($ESPTOOL_EXTRA_ARGS); fi
  info=$("${tool[@]}" "${extra[@]}" --port "$port" "$cmd_flash_id" 2>&1) || die "$info"
  echo "$info"
  grep -Eiq 'ESP32-S3' <<<"$info" || die "Expected an ESP32-S3"
  if grep -Eiq 'flash size: *16 *MB' <<<"$info"; then
    size=16777216; board=atk_esp32s3_box
  elif grep -Eiq 'flash size: *4 *MB' <<<"$info"; then
    size=4194304; board=esp32s3_zero
  else die "Expected 4 or 16 MB flash"; fi
}
upload() {
  [[ -f "$root/include/config.h" ]] || die "Copy include/config.example.h to include/config.h and configure it first."
  cd "$root"
  args=(run -e "$1" -t upload)
  if [[ -n ${2:-} ]]; then args+=(--upload-port "$2"); fi
  pio "${args[@]}"
}
