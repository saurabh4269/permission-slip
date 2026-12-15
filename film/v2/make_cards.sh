#!/usr/bin/env bash
# Render the film's title cards and real-run backgrounds (film/v2/card.html) to film/v2/cards/*.png.
set -euo pipefail
cd "$(dirname "$0")"
CHROME="${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}"
mkdir -p cards
for c in open sticker close liveA liveR liveC liveB; do
  "$CHROME" --headless=new --disable-gpu --hide-scrollbars --force-device-scale-factor=1 --window-size=1920,1080 \
    --allow-file-access-from-files --virtual-time-budget=3000 --screenshot="$PWD/cards/$c.png" "file://$PWD/card.html?c=$c" >/dev/null 2>&1
  echo "cards/$c.png"
done
