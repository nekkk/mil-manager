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
# A tradução do 112 Operator precisa ter sido extraída e ter recibo.
ls "sdmc:/atmosphere/contents/0100D82015774000/romfs" >/dev/null 2>&1 || { echo "FALHOU: pacote não instalado"; fail=1; }
ls sdmc:/switch/mil_manager/cache/receipts/* >/dev/null 2>&1 || { echo "FALHOU: recibo não gravado"; fail=1; }
[ "$fail" = 0 ] && echo "smoke: ok"
exit $fail
