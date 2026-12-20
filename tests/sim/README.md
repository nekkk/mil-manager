# Simulador de PC

Compila o código real do app (`app.cpp`, `graphics.cpp`, `installer.cpp`, `http.cpp`…) no PC, trocando a
libnx por um shim (`include/switch.h`, `switch_shim.cpp`) e a plataforma por `platform_host.cpp`.
Serve para testar navegação, telas, download e instalação sem console nem emulador.

- `sdmc:/...` e `romfs:/...` viram as pastas `sdmc:` e `romfs:` do diretório atual.
- Vídeo: o framebuffer 1280×720 é gravado em PNG quando o roteiro pede (`shot`).
- Entrada: roteiro em `MIL_SIM_SCRIPT` (ver comentário no topo de `switch_shim.cpp`).
- Títulos instalados: `MIL_SIM_INSTALLED` (JSON, exemplo em `installed-sample.json`).
- `MIL_SIM_ENV=emulator` simula o ambiente de emulador; `MIL_SIM_LANG=en-US` muda o idioma.
- Não simula: NAND, saves por `fs*` direto, serviços NS/ns reais. Essas chamadas falham de propósito.

```bash
sudo apt-get install libcurl4-openssl-dev libarchive-dev libmbedtls-dev
cmake -S tests -B build-host && cmake --build build-host
tests/sim/run-smoke.sh build-host/mil_sim /tmp/sim-work   # capturas em /tmp/sim-work/screens
```

No GitHub Actions o job `host-tests` roda o mesmo roteiro e publica as capturas como artefato.
