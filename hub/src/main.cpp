// MIL Hub — nova interface do Gerenciador M.I.L. (etapa 2, protótipo).
// Mesma base de dados e instalação do app v1; interface em borealis (GPU).

#include <borealis.hpp>
#include <cstdlib>
#include <curl/curl.h>
#include <switch.h>
#include <dirent.h>
#include <sys/stat.h>
#include <cstdio>
#include <string>
#include <vector>

#include "mil/config.hpp"

#include "app/diag.hpp"
#include "app/updater.hpp"

#include "views/main_activity.hpp"
#include "views/theme.hpp"

#if defined(__SWITCH__)
extern "C" void hubRequestExitToHome(void);
#endif

namespace {

bool CopyPlainFile(const std::string& from, const std::string& to) {
    std::FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) {
        return false;
    }
    std::FILE* out = std::fopen(to.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }
    std::vector<char> buffer(64 * 1024);
    std::size_t read = 0;
    bool ok = true;
    while ((read = std::fread(buffer.data(), 1, buffer.size(), in)) > 0) {
        ok = ok && std::fwrite(buffer.data(), 1, read, out) == read;
    }
    std::fclose(in);
    return std::fclose(out) == 0 && ok;
}

bool Exists(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0;
}

// Primeira execução com a pasta própria (sdmc:/switch/mil_hub): traz os recibos
// do que já foi instalado (para o Hub saber o que remover), a configuração e a
// lista de jogos sincronizada do emulador. Só copia; a pasta do app v1 fica intacta.
void MigrateFromLegacyFolder() {
    const std::string legacy = mil::kLegacyDataRootDir;
    if (Exists(mil::kReceiptsDir) || !Exists(legacy)) {
        return;
    }
    mkdir("sdmc:/switch", 0777);
    mkdir(mil::kConfigRootDir, 0777);
    mkdir(mil::kCacheDir, 0777);
    mkdir(mil::kReceiptsDir, 0777);
    int copied = 0;
    if (DIR* dir = opendir((legacy + "/cache/receipts").c_str())) {
        while (dirent* item = readdir(dir)) {
            const std::string name = item->d_name;
            if (name == "." || name == "..") {
                continue;
            }
            copied += CopyPlainFile(legacy + "/cache/receipts/" + name, std::string(mil::kReceiptsDir) + "/" + name) ? 1 : 0;
        }
        closedir(dir);
    }
    if (Exists(legacy + "/settings.ini")) {
        CopyPlainFile(legacy + "/settings.ini", mil::kSettingsPath);
    }
    if (Exists(legacy + "/cache/installed-titles-cache.json")) {
        CopyPlainFile(legacy + "/cache/installed-titles-cache.json", mil::kInstalledTitlesCachePath);
    }
    hub::diag::Step("pasta própria criada; " + std::to_string(copied) + " recibo(s) copiado(s) de mil_manager");
}

}  // namespace

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "-d") {
            brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);
        }
    }

    hub::diag::Start();
    MigrateFromLegacyFolder();
    if (argc > 0 && argv[0]) {
        hub::updater::SetExecutablePath(argv[0]);
    }
    const AppletType appletType = appletGetAppletType();
    const char* modeLabel = (appletType == AppletType_Application || appletType == AppletType_SystemApplication)
                                ? "modo aplicativo"
                                : "modo applet (Álbum)";
    hub::diag::Step("MIL Hub " + hub::updater::CurrentLabel() + " em " + hub::updater::ExecutablePath() + " (" +
                    modeLabel + ")");
    // Inicializa o curl uma única vez, na thread principal, antes de qualquer
    // thread de rede (curl_global_init não é seguro entre threads).
    hub::diag::Step(curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK ? "curl ok" : "curl_global_init falhou");
#if defined(__SWITCH__)
    // ns aberto pelo app inteiro (espaço livre da NAND e consultas de jogos); as
    // demais chamadas a nsInitialize/nsExit só mexem no contador de referências.
    const bool nsReady = R_SUCCEEDED(nsInitialize());
    hub::diag::Step(nsReady ? "ns ok" : "ns indisponível");
#endif

    // Por enquanto a interface é só em português.
    brls::Platform::APP_LOCALE_DEFAULT = brls::LOCALE_PT_BR;

    if (!brls::Application::init()) {
        brls::Logger::error("Não foi possível iniciar o borealis");
        return EXIT_FAILURE;
    }
    hub::diag::Step("borealis ok");
    brls::Application::createWindow("MIL Hub");
    hub::theme::Init();  // segue o tema do console (ou a escolha guardada)
    brls::Application::setGlobalQuit(true);

    brls::Application::pushActivity(new hub::MainActivity());

    hub::diag::Step("interface criada");

#if !defined(__SWITCH__)
    // Testes no PC: fecha sozinho depois de N ms (o teclado do simulador não tem "+").
    if (const char* quitMs = std::getenv("MIL_HUB_TEST_QUIT_MS")) {
        brls::delay(static_cast<long>(std::atol(quitMs)), []() { brls::Application::quit(); });
    }
#endif
    bool firstFrame = true;
    while (brls::Application::mainLoop()) {
        if (firstFrame) {
            firstFrame = false;
            hub::diag::Step("primeiro quadro desenhado");
        }
    }
    hub::diag::Step("saída normal");
    const bool restarting = hub::updater::ApplyPendingAtExit();
#if defined(__SWITCH__)
    // Pelo atalho na tela inicial (forwarder), sair de verdade em vez de voltar
    // ao carregador, que reabriria o app.
    u64 programId = 0;
    if (!restarting && appletType == AppletType_Application &&
        R_SUCCEEDED(svcGetInfo(&programId, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) && (programId & ~0xFFFFULL) == 0x01004D494C480000ULL) {
        hub::diag::Step("saindo para o menu do console");
        hubRequestExitToHome();
    }
#else
    (void)restarting;
#endif
    curl_global_cleanup();
#if defined(__SWITCH__)
    if (nsReady) {
        nsExit();
    }
#endif
    return EXIT_SUCCESS;
}
