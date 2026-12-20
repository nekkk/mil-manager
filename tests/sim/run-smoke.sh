#!/usr/bin/env bash
# Roda o roteiro de fumaça do simulador e confere o resultado.
#   tests/sim/run-smoke.sh <binário mil_sim> <pasta de trabalho>
# Usa a rede para baixar catálogo e pacote reais do delivery.
set -euo pipefail
SIM_BIN=$(realpath "$1")
WORK=$(realpath -m "$2")
ROOT=$(cd "$(dirname "$0")/../.." && pwd)

rm -rf "$WORK" && mkdir -p "$WORK/sdmc:/switch/mil_manager"
ln -s "$ROOT/romfs" "$WORK/romfs:"
cd "$WORK"

MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" \
MIL_SIM_SCRIPT="$ROOT/tests/sim/scripts/smoke.txt" \
MIL_SIM_OUT="$WORK/screens" \
  timeout 600 "$SIM_BIN" | tee sim.log

fail=0
for shot in 01-traducoes 03-trapacas 04-saves 07-busca 08-confirmacao 09-apos-instalar; do
  [ -s "screens/$shot.png" ] || { echo "FALTOU captura $shot"; fail=1; }
done
# A tradução de Police Stories (pacote pequeno, ~22 KB) precisa ter sido extraída e ter recibo.
ls "sdmc:/atmosphere/contents/0100E5000DDD2000" >/dev/null 2>&1 || { echo "FALHOU: pacote não instalado"; fail=1; }
ls sdmc:/switch/mil_manager/cache/receipts/* >/dev/null 2>&1 || { echo "FALHOU: recibo não gravado"; fail=1; }
# Cenário 2: download lento cancelado com B não deve deixar pacote, recibo nem arquivo parcial.
CANCEL="$WORK/cancel"
mkdir -p "$CANCEL/sdmc:/switch/mil_manager"
ln -s "$ROOT/romfs" "$CANCEL/romfs:"
(cd "$CANCEL" && MIL_SIM_MAX_RECV_BPS=2000 \
  MIL_SIM_INSTALLED="$ROOT/tests/sim/installed-sample.json" \
  MIL_SIM_SCRIPT="$ROOT/tests/sim/scripts/cancel.txt" \
  MIL_SIM_OUT="$WORK/screens/cancel" \
  timeout 600 "$SIM_BIN" > sim.log)
[ -s "$WORK/screens/cancel/03-depois-de-cancelar.png" ] || { echo "FALTOU captura do cancelamento"; fail=1; }
if ls "$CANCEL/sdmc:/atmosphere/contents/0100E5000DDD2000" >/dev/null 2>&1; then echo "FALHOU: pacote instalado apesar do cancelamento"; fail=1; fi
if ls "$CANCEL"/sdmc:/switch/mil_manager/cache/receipts/* >/dev/null 2>&1; then echo "FALHOU: recibo gravado apesar do cancelamento"; fail=1; fi
leftover=$(find "$CANCEL/sdmc:" -type f \( -name '*.zip' -o -name '*.part' -o -name '*.tmp' \) | head -1)
[ -z "$leftover" ] || { echo "FALHOU: arquivo parcial deixado: $leftover"; fail=1; }

[ "$fail" = 0 ] && echo "smoke: ok"
exit $fail
