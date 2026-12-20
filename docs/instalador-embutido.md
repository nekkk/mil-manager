# MIL Hub — instalador embutido do atalho (forwarder): guia de integração

Este documento descreve **como encaixar** um instalador de atalho (forwarder) no
MIL Hub: onde ficam os arquivos, como a interface conversa com o instalador, quais
threads usar, como detectar/remover o atalho, como testar e como publicar.

**Fora do escopo:** gerar o NSP do forwarder e o código que o instala no sistema.
As duas coisas dependem das chaves de criptografia do console e de sigpatches.
Este guia trata esse trecho como uma "caixa-preta" com uma interface definida
(seção 4). Use ali a ferramenta ou biblioteca de sua escolha, respeitando a licença
dela (sphaira e LiteFoil são GPLv3: copiar código deles obriga o MIL Hub a ser
GPLv3 também).

---

## 1. Visão geral

```
mil_hub.nro
 ├─ código do Hub
 └─ romfs:/forwarder/
      ├─ mil_hub_forwarder.nsp   (gerado fora do CI, versionado como binário)
      └─ forwarder.json          (versão, Title ID, SHA-256 do NSP)

Fluxo no console:
 Sobre → "Instalar atalho na tela inicial"
   → confere pré-requisitos (seção 6)
   → copia o NSP do romfs para o SD (temporário)
   → confere o SHA-256
   → chama o backend de instalação (caixa-preta, seção 4)
   → apaga o temporário e mostra o resultado
```

O forwarder só guarda o caminho do `.nro` (ex.: `sdmc:/switch/mil_hub/mil_hub.nro`).
Por isso ele **não precisa mudar quando o Hub atualiza** (a atualização automática
troca só o `.nro`). Reinstalar o forwarder só é necessário quando o próprio NSP
muda (ícone, nome, caminho).

## 2. Identidade

| Item | Valor | Observação |
|---|---|---|
| Title ID do `.nro` | `01004D494C480000` | definido em `hub/CMakeLists.txt` (`MIL_HUB_TITLE_ID`) |
| Title ID do forwarder | `01004D494C481000` | reservado para o atalho do MIL Hub (não colide com o `.nro` nem com o forwarder v1 `017FEC31D66E0000`) |
| Nome exibido | `MIL Hub` | igual ao NACP do `.nro` (`display_version` = `forwarderVersion`) |
| Caminho apontado | `sdmc:/switch/mil_hub/mil_hub.nro` | o Hub já sabe o próprio caminho: `updater::ExecutablePath()` |

Se o usuário guardar o `.nro` em outra pasta, o atalho antigo para de funcionar.
Na seção 6 está como avisar isso.

## 3. Arquivos no repositório

```
hub/resources/forwarder/mil_hub_forwarder.nsp   # binário gerado por hub/tools/build-forwarder.py
hub/resources/forwarder/forwarder.json
hub/tools/build-forwarder.py                    # gerador local fora do CI (usa hacbrewpack + prod.keys)
hub/tools/forwarder_assets/                     # nx-hbloader (ISC), main.npdm e logos sem chaves
hub/src/app/forwarder.hpp / forwarder.cpp       # orquestração (seção 5)
hub/src/app/forwarder_backend.hpp               # interface da caixa-preta (seção 4)
hub/src/app/forwarder_backend_ncm.cpp           # implementação real para o Switch (NCM/NS da libnx)
hub/src/app/forwarder_backend_fake.cpp          # implementação simulada para PC/testes
hub/src/platform/ns_app_record.h / .c           # IPC ns:am (Push/DeleteApplicationRecord)
tests/forwarder_tests.cpp                       # testes automatizados de host
```

Tudo o que estiver em `hub/resources/` já entra no romfs (`--romfsdir` no
`hub/CMakeLists.txt`), então o NSP fica disponível em
`romfs:/forwarder/mil_hub_forwarder.nsp` sem mudar o CMake.

**Tamanho:** o romfs vai inteiro dentro do `.nro`, e a atualização automática baixa
o `.nro` completo. Mantenha o NSP pequeno (forwarders costumam ter centenas de KB,
quase tudo do ícone).

`forwarder.json`:

```json
{
  "forwarderVersion": 1,
  "titleId": "01004D494C481000",
  "nroPath": "sdmc:/switch/mil_hub/mil_hub.nro",
  "sha256": "<sha-256 do NSP>",
  "size": 123456
}
```

Para não embutir um NSP errado, adicione um passo ao job `hub-switch` em
`.github/workflows/build.yml` que confira o SHA-256 do arquivo contra o
`forwarder.json`.

## 4. Interface da caixa-preta (backend)

O Hub só depende desta interface. Mantenha cada implementação num `.cpp` próprio e
escolha qual compilar pelo CMake (ex.: opção `MIL_HUB_FORWARDER_BACKEND`). Sem
backend, o botão fica oculto.

```cpp
// hub/src/app/forwarder_backend.hpp
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace hub::forwarder {

struct BackendResult {
    bool ok = false;
    std::string message;  // texto para o usuário, em pt-BR
};

using Progress = std::function<void(std::uint64_t done, std::uint64_t total)>;

class Backend {
public:
    virtual ~Backend() = default;
    // Nome mostrado nos logs.
    virtual const char* name() const = 0;
    // Pode instalar neste console agora? (ex.: pré-requisitos do seu método)
    // Se não puder, preencha `reason` com a explicação para o usuário.
    virtual bool available(std::string& reason) = 0;
    // Instala o NSP já copiado e conferido em `nspPath`.
    virtual BackendResult install(const std::string& nspPath, const Progress& progress) = 0;
};

// Retorna nullptr quando o build não tem backend.
Backend* GetBackend();

}  // namespace hub::forwarder
```

Regras para a implementação:

- **Roda fora da thread da interface**, sempre via `hub::RunHeavy(...)`
  (`hub/src/app/threads.hpp`), que tem pilha de 1 MB. **Não** use `std::thread`
  nem `brls::async`, que têm 128 KB de pilha no Switch e já derrubaram o app várias
  vezes.
- **Nunca** chame `std::thread::detach()`: a libnx não implementa `pthread_detach`
  e o app termina na hora. O CI já reprova esse uso.
- Buffers grandes vão no heap (`std::vector`), nunca na pilha. Foi assim que
  surgiu o primeiro crash (struct de 144 KB na pilha).
- Use `diag::Step("forwarder: ...")` em cada etapa. Assim, se algo falhar no
  console, o `hub.log` (e o `hub.prev.log`, se o app foi reaberto) mostra onde.
- Chame `progress` com frequência moderada; a interface limita os redesenhos
  sozinha.

## 5. Orquestração no Hub (`forwarder.cpp`)

Esta parte não depende de chaves e pode ser escrita e testada já.

```cpp
namespace hub::forwarder {

struct Status {
    bool backendPresent = false;
    bool installed = false;          // já existe um título com o Title ID do forwarder
    int installedVersion = 0;        // se você gravar a versão no NACP do forwarder
    int bundledVersion = 0;          // do forwarder.json embutido
    std::string unavailableReason;
};

Status Query();                                    // rápido; pode rodar na thread da interface
void InstallAsync(std::function<void(const BackendResult&)> done,
                  Progress progress);              // usa RunHeavy; done volta via brls::sync
void UninstallAsync(std::function<void(const BackendResult&)> done);

}  // namespace hub::forwarder
```

### 5.1 `Query()`

1. `GetBackend()`: sem backend, retorna `backendPresent = false` e o botão não
   aparece.
2. Lê `romfs:/forwarder/forwarder.json` (picojson, já usado no projeto).
3. Detecta se o atalho está instalado com o serviço `ns` (API pública da libnx,
   também usada pelo MIL Manager para listar jogos):
   - `nsInitialize()` → `nsGetApplicationControlData(NsApplicationControlSource_Storage, titleId, ...)`.
     Se retornar sucesso, o título existe.
   - **Aloque `NsApplicationControlData` no heap** (`std::make_unique`), porque ela
     tem ~144 KB.
   - `nsExit()` ao final.
4. Opcional: compare a versão do NACP instalado com `forwarderVersion` para
   oferecer "Atualizar atalho".

### 5.2 `InstallAsync()`

Na thread pesada (`RunHeavy`):

1. Confere espaço livre no SD (`statvfs`) e na NAND (`nsGetFreeSpaceSize`; o Hub já
   mostra os dois na barra de cima).
2. Copia `romfs:/forwarder/mil_hub_forwarder.nsp` para
   `sdmc:/switch/mil_hub/update/forwarder.nsp` em blocos de 256 KB no heap. O
   `updater.cpp` já tem um `CopyFile` igual.
3. Calcula o SHA-256 da cópia (`FileSha256` em `updater.cpp`, mbedtls) e compara
   com o `forwarder.json`. Se divergir, aborta.
4. `backend->install(path, progress)`.
5. Apaga o temporário, sempre (inclusive em erro).
6. `brls::sync([=]{ done(result); })`.

### 5.3 `UninstallAsync()`

Para remover um título instalado, a libnx tem a API pública
`nsDeleteApplicationCompletely(titleId)`, que não depende do método de
instalação. Peça confirmação antes: a remoção não pode ser desfeita.

## 6. Interface (aba "Sobre")

Bloco sugerido em `MainActivity::buildAbout()` (`hub/src/views/main_activity.cpp`):

| Situação (`Query()`) | O que mostrar |
|---|---|
| sem backend | nada (bloco oculto) |
| `unavailableReason` preenchido | texto explicativo, sem botão |
| não instalado | botão **"Instalar atalho na tela inicial"** |
| instalado, versão igual | "Atalho instalado" + botão **"Remover atalho"** |
| instalado, versão menor | botão **"Atualizar atalho"** |
| `.nro` fora de `nroPath` | aviso: "O atalho abre `sdmc:/switch/mil_hub/mil_hub.nro`; mova o MIL Hub para lá." |

Diálogos: use `brls::Dialog` como em `OfferUpdate()` (mesmo arquivo).
- Antes de instalar: explique o que vai acontecer e que o app pode precisar ser
  reaberto.
- Durante a instalação: diálogo não cancelável (`setCancelable(false)`).
- Ao final: sucesso ou a mensagem de erro do backend.

O `refreshAction`/listener de downloads não se aplica aqui; basta reconstruir a
aba depois do `done` (`showPage(Page::About)`).

## 7. Testes

**No PC (simulador, `hub/tools/screenshots.sh` e `MIL_HUB_START_PAGE=about`):**
- Crie um backend falso (`forwarder_backend_fake.cpp`, só no build de desktop) que
  simula sucesso, falha e progresso lento. Isso cobre toda a interface e a
  orquestração sem console.
- Teste: SHA-256 divergente aborta; falta de espaço aborta; o temporário é apagado
  em todos os caminhos.

**No console:**
1. Instalar; conferir o ícone na tela inicial; abrir pelo atalho. O `hub.log` deve
   mostrar `em sdmc:/switch/mil_hub/mil_hub.nro` e o modo aplicativo (mais memória
   que o Álbum).
2. Atualizar o Hub pela atualização automática e abrir de novo pelo atalho: deve
   abrir o build novo sem reinstalar o atalho.
3. Remover o atalho pela aba "Sobre".
4. Repetir no Eden e no Ryujinx, se o backend suportar emuladores. Se não
   suportar, `available()` deve dizer isso.

## 8. Publicação

- O NSP entra no repositório; o CI só o empacota no romfs e confere o SHA-256.
- Incremente `forwarderVersion` sempre que o NSP mudar; o Hub oferece "Atualizar
  atalho" para quem já tem.
- A atualização automática não muda nada: ela troca o `.nro` inteiro, e o NSP vai
  junto.

## 9. Checklist

- [x] Reservar o Title ID do forwarder (`01004D494C481000`) e registrar na seção 2
- [x] Gerar o NSP (fora do CI, via `hub/tools/build-forwarder.py`) e criar `hub/resources/forwarder/`
- [x] Passo de SHA-256 no CI (`hub-switch` em `.github/workflows/build.yml`)
- [x] `forwarder_backend.hpp` + backend falso para desktop (`forwarder_backend_fake.cpp`)
- [x] `forwarder.cpp` (`Query`/`InstallAsync`/`UninstallAsync`)
- [x] Bloco na aba "Sobre" (`MainActivity::buildAbout()`)
- [x] Backend real (`forwarder_backend_ncm.cpp` + `ns_app_record.c`)
- [x] Testes da seção 7 no PC (`tests/forwarder_tests.cpp` e `hub/tools/screenshots.sh`); pronto para validação em hardware no console
