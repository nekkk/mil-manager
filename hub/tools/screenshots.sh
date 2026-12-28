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
# Tema fixo e barra inferior completa (rede e bateria de exemplo) nas capturas.
export BOREALIS_THEME=DARK MIL_HUB_FAKE_STATUS=1
MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" dbus-run-session -- ./mil_hub > "$OUT/hub.log" 2>&1 &
APP=$!
sleep 4
WID=$(xdotool search --name "MIL Hub|Gerenciador" | head -1)
key() { xdotool windowfocus "$WID" 2>/dev/null; xdotool keydown "$1"; sleep 0.12; xdotool keyup "$1"; sleep 0.4; }
shot() { import -window root "$OUT/$1.png"; }
# dbus-run-session não repassa o sinal ao app: encerra o mil_hub iniciado por este script.
stop_app() { pkill -P "$APP" -x mil_hub 2>/dev/null; pkill -x mil_hub 2>/dev/null; kill "$APP" 2>/dev/null; wait "$APP" 2>/dev/null; sleep 1; }
sleep 14; shot 01-inicio
key Right; sleep 4; shot 02-linhas
key Return; sleep 4; shot 03-detalhes
key Return; sleep 5; shot 04-baixando
key Escape; sleep 1
stop_app

# Trapaças e saves (abre direto na aba; índices grandes demoram um pouco).
for page in cheats saves; do
  MIL_HUB_START_PAGE=$page MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" dbus-run-session -- ./mil_hub >> "$OUT/hub.log" 2>&1 &
  APP=$!
  sleep 4
  WID=$(xdotool search --name "MIL Hub|Gerenciador" | head -1)
  sleep 22; shot "05-$page"
  key Left; key Return; sleep 4; shot "06-$page-detalhes"
  key Down; key Down; key Down; sleep 2; shot "07-$page-opcoes"
  if [ "$page" = cheats ]; then
    # Instala o build sugerido e confere o arquivo gerado.
    key Up; key Up; key Up; key Up; key Return; sleep 6; shot "08-cheats-instalado"
  fi
  stop_app
done

# Sem jogos instalados: a lista completa, com os ícones vindos da rede.
MIL_HUB_START_PAGE=cheats dbus-run-session -- ./mil_hub > "$OUT/hub-todos.log" 2>&1 &
APP=$!
sleep 4
WID=$(xdotool search --name "MIL Hub|Gerenciador" | head -1)
sleep 18; shot "11-cheats-todos"
for i in 1 2 3 4 5 6; do key Down; sleep 2.5; shot "11-cheats-todos-$i"; done
stop_app
echo "Imagens da lista completa:"; cp "sdmc:/switch/mil_hub/hub.log" "$OUT/hub-todos.log"; grep "imagem " "$OUT/hub-todos.log"

# Aba Sobre (inclui o bloco do instalador embutido do atalho com backend fake).
MIL_HUB_START_PAGE=about MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" dbus-run-session -- ./mil_hub >> "$OUT/hub.log" 2>&1 &
APP=$!
sleep 4
WID=$(xdotool search --name "MIL Hub|Gerenciador" | head -1)
sleep 14; shot "09-about"
stop_app

# Lista e downloads, no tema claro.
export BOREALIS_THEME=LIGHT
for page in translations downloads; do
  MIL_HUB_START_PAGE=$page MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" dbus-run-session -- ./mil_hub >> "$OUT/hub.log" 2>&1 &
  APP=$!
  sleep 4
  WID=$(xdotool search --name "MIL Hub|Gerenciador" | head -1)
  sleep 12; key Down; key Down; sleep 4; shot "10-$page-claro"
  stop_app
done

ls "$OUT"
for f in 01-inicio 02-linhas 03-detalhes 04-baixando 05-cheats 05-saves 09-about 10-translations-claro 10-downloads-claro; do [ -s "$OUT/$f.png" ] || { echo "FALTOU $f"; exit 1; }; done
echo "hub screenshots: ok"
