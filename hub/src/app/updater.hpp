#pragma once
// Atualização automática do MIL Hub.
//
// O CI publica cada build da branch `next` no release `hub-next` do GitHub
// (mil_hub.nro + latest.json). Ao abrir, o Hub lê o latest.json; se o build for
// mais novo, pergunta ao usuário. A troca segue o mesmo cuidado do sphaira:
// baixa para uma área temporária, confere tamanho/SHA-256/assinatura do NRO,
// guarda cópia do atual, grava por cima e confere de novo; se algo falhar,
// restaura a cópia.

#include <cstdint>
#include <functional>
#include <string>

namespace hub::updater {

struct BuildInfo {
    int build = 0;              // número do build no CI (0 = build local)
    std::string version;        // ex.: 2.0.0
    std::string commit;         // hash curto
};

struct UpdateInfo {
    int build = 0;
    std::string version;
    std::string commit;
    std::string nroUrl;
    std::string sha256;  // hex minúsculo
    std::uint64_t size = 0;
    std::string notes;
};

const BuildInfo& Current();
std::string CurrentLabel();  // "2.0.0 (build 42, abc1234)"

// Caminho do .nro em execução (argv[0]); chamado no main.
void SetExecutablePath(const std::string& argv0);
const std::string& ExecutablePath();

// Consulta em segundo plano; chama onAvailable (thread da interface) só se houver
// build mais novo que o atual e que o usuário não pediu para ignorar.
void CheckAsync(std::function<void(const UpdateInfo&)> onAvailable);
void SkipBuild(int build);

// Baixa e instala (rodar fora da thread da interface). progress(feito, total).
bool Install(const UpdateInfo& info, const std::function<void(std::uint64_t, std::uint64_t)>& progress, std::string& error);

}  // namespace hub::updater
