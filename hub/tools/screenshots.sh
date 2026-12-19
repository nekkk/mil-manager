#!/usr/bin/env bash
# Abre o MIL Hub no PC (Xvfb), navega com o teclado e grava capturas.
#   hub/tools/screenshots.sh <pasta do build desktop> <pasta de saída>
# Requer: xvfb, xdotool, imagemagick, dbus. Usa a rede (catálogo e capas reais).
set -uo pipefail
BUILD=$(realpath "$1")
OUT=$(realpath -m "$2")
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$OUT"
export DISPLAY=${DISPLAY:-:99}
if ! xdpyinfo >/dev/null 2>&1; then
  Xvfb "$DISPLAY" -screen 0 1280x720x24 >/dev/null 2>&1 &
  sleep 2
fi
cd "$BUILD"
mkdir -p "sdmc:/switch/mil_manager"
ln -sfn "$ROOT/romfs" "romfs:"
MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" dbus-run-session -- ./mil_hub > "$OUT/hub.log" 2>&1 &
APP=$!
sleep 4
WID=$(xdotool search --name "Gerenciador" | head -1)
key() { xdotool windowfocus "$WID" 2>/dev/null; xdotool keydown "$1"; sleep 0.12; xdotool keyup "$1"; sleep 0.4; }
shot() { import -window root "$OUT/$1.png"; }
sleep 14; shot 01-inicio
key Down; key Down; sleep 4; shot 02-linhas
key Up; key Up; key Up; key Return; sleep 4; shot 03-detalhes
key Return; sleep 5; shot 04-baixando
key Escape; sleep 1
kill $APP 2>/dev/null; wait $APP 2>/dev/null
ls "$OUT"
for f in 01-inicio 02-linhas 03-detalhes 04-baixando; do [ -s "$OUT/$f.png" ] || { echo "FALTOU $f"; exit 1; }; done
echo "hub screenshots: ok"
