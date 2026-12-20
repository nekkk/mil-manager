#pragma once
// Atualização automática do MIL Hub.
//
// O CI publica cada build da branch `next` no release `hub-next` do GitHub
// (mil_hub.nro + latest.json). Ao abrir, o Hub lê o latest.json; se o build for
// mais novo, pergunta ao usuário. O download vai para a fila de Downloads e só
// baixa e confere (tamanho/SHA-256/assinatura do NRO) numa área temporária.
//
// A troca do .nro é feita na SAÍDA do app (ApplyPendingAtExit): enquanto o app
// roda, o romfs mantém o próprio .nro aberto e o sistema de arquivos do console
// recusa gravar por cima dele (o emulador não reclama). Na saída: romfsExit,
// cópia de segurança, grava, confere; se falhar, restaura. Com "Reiniciar",
// pede ao hbloader para abrir o .nro de novo (envSetNextLoad).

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
// build mais novo que o atual.
void CheckAsync(std::function<void(const UpdateInfo&)> onAvailable);

// Baixa e confere a atualização na área temporária (fora da thread da interface).
// Deixa-a pendente para ser aplicada na saída do app.
bool Download(const UpdateInfo& info, const std::function<void(std::uint64_t, std::uint64_t)>& progress, std::string& error);

// Build já baixado e conferido aguardando a saída do app (0 = nenhum).
int PendingBuild();

// Fecha o app; a atualização pendente é aplicada e o MIL Hub é aberto de novo.
void RestartToApply();

// Chamado no main depois do laço da interface: aplica a atualização pendente
// (se houver) e, se pedido, agenda a reabertura do app.
// Retorna true se o app vai ser reaberto (reinício pedido).
bool ApplyPendingAtExit();

}  // namespace hub::updater
