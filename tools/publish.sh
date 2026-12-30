#!/usr/bin/env bash
# Build firmware for the update server.
#   tools/publish.sh [env] [scp-target]
#   tools/publish.sh tdisplay-s3 user@server:/var/www/traindisplay/
# Writes release/<env>.bin and release/<env>.txt (the version); upload both to the update URL.
set -euo pipefail
cd "$(dirname "$0")/.."
ENV="${1:-tdisplay-s3}"
TARGET="${2:-}"

if [[ -n "$(git status --porcelain)" ]]; then
  echo "Working tree has uncommitted changes – commit first, so the version is unique." >&2
  exit 1
fi
VERSION="$(git describe --tags --always --dirty)"

PIO="$(command -v pio || echo "$HOME/.platformio/penv/bin/pio")"
"$PIO" run -e "$ENV"
mkdir -p release
cp ".pio/build/$ENV/firmware.bin" "release/$ENV.bin"
printf '%s\n' "$VERSION" > "release/$ENV.txt"
echo "Built $ENV $VERSION -> release/$ENV.bin, release/$ENV.txt"

if [[ -n "$TARGET" ]]; then
  # Upload the .bin first, so a device never sees a new version file before the firmware is there.
  scp "release/$ENV.bin" "$TARGET"
  scp "release/$ENV.txt" "$TARGET"
  echo "Uploaded to $TARGET"
fi
