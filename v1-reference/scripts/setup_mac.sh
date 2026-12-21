#!/usr/bin/env bash
set -eu
if ! command -v pio >/dev/null; then
  if command -v pipx >/dev/null; then pipx install platformio; pipx ensurepath
  elif command -v brew >/dev/null; then brew install platformio
  else python3 -m pip install --user platformio; fi
fi
command -v pio >/dev/null && pio --version || echo "Add the installation bin directory to PATH and restart Terminal."
