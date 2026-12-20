#include "app/updater.hpp"

#include <borealis.hpp>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sys/stat.h>
#include <vector>

#if defined(__SWITCH__)
#include <switch.h>
#endif

#include "app/diag.hpp"
#include "app/threads.hpp"
#include "mil/http.hpp"
#include "picojson.h"

#if MBEDTLS_VERSION_MAJOR >= 3
#define mbedtls_sha256_starts_ret mbedtls_sha256_starts
#define mbedtls_sha256_update_ret mbedtls_sha256_update
#define mbedtls_sha256_finish_ret mbedtls_sha256_finish
#endif

#ifndef MIL_HUB_BUILD
#define MIL_HUB_BUILD 0
#endif
#ifndef MIL_HUB_COMMIT
#define MIL_HUB_COMMIT "local"
#endif
#ifndef MIL_HUB_VERSION
#define MIL_HUB_VERSION "0.0.0"
#endif

namespace hub::updater {
namespace {

constexpr const char* kLatestUrl = "https://github.com/nekkk/mil-manager/releases/download/hub-next/latest.json";
constexpr const char* kDefaultExePath = "sdmc:/switch/mil_hub/mil_hub.nro";
constexpr const char* kWorkDir = "sdmc:/switch/mil_hub/update";
constexpr const char* kStagedPath = "sdmc:/switch/mil_hub/update/mil_hub.nro.new";
constexpr const char* kBackupPath = "sdmc:/switch/mil_hub/update/mil_hub.nro.bak";
constexpr const char* kSkipPath = "sdmc:/switch/mil_hub/update/skip-build.txt";  // legado, apagado
constexpr const char* kPendingPath = "sdmc:/switch/mil_hub/update/pending.txt";  // "build sha256 size"

bool g_restartRequested = false;

std::string g_exePath = kDefaultExePath;

std::string FileSha256(const std::string& path, std::uint64_t* size) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) {
        return {};
    }
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    mbedtls_sha256_starts_ret(&context, 0);
    std::vector<unsigned char> buffer(64 * 1024);  // heap: threads têm pilha pequena
    std::uint64_t total = 0;
    std::size_t read = 0;
    while ((read = std::fread(buffer.data(), 1, buffer.size(), file)) > 0) {
        mbedtls_sha256_update_ret(&context, buffer.data(), read);
        total += read;
    }
    std::fclose(file);
    unsigned char digest[32] = {};
    mbedtls_sha256_finish_ret(&context, digest);
    mbedtls_sha256_free(&context);
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    for (unsigned char byte : digest) {
        hex.push_back(kHex[byte >> 4]);
        hex.push_back(kHex[byte & 0x0F]);
    }
    if (size) {
        *size = total;
    }
    return hex;
}

// Confere que é um NRO e que o NACP embutido é do MIL Hub.
bool LooksLikeMilHub(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) {
        return false;
    }
    std::vector<unsigned char> header(0x80);
    bool ok = std::fread(header.data(), 1, header.size(), file) == header.size() &&
              std::memcmp(header.data() + 0x10, "NRO0", 4) == 0;
    if (ok) {
        std::uint32_t nroSize = 0;
        std::memcpy(&nroSize, header.data() + 0x18, 4);
        unsigned char asset[0x38] = {};
        ok = std::fseek(file, static_cast<long>(nroSize), SEEK_SET) == 0 && std::fread(asset, 1, sizeof(asset), file) == sizeof(asset) &&
             std::memcmp(asset, "ASET", 4) == 0;
        if (ok) {
            std::uint64_t nacpOffset = 0;
            std::memcpy(&nacpOffset, asset + 0x18, 8);
            char name[0x200] = {};
            ok = std::fseek(file, static_cast<long>(nroSize + nacpOffset), SEEK_SET) == 0 &&
                 std::fread(name, 1, sizeof(name), file) == sizeof(name) && std::strncmp(name, "MIL Hub", 7) == 0;
        }
    }
    std::fclose(file);
    return ok;
}

bool CopyFile(const std::string& from, const std::string& to) {
    std::FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) {
        return false;
    }
    std::FILE* out = std::fopen(to.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }
    std::vector<unsigned char> buffer(256 * 1024);
    bool ok = true;
    std::size_t read = 0;
    while ((read = std::fread(buffer.data(), 1, buffer.size(), in)) > 0) {
        if (std::fwrite(buffer.data(), 1, read, out) != read) {
            ok = false;
            break;
        }
    }
    std::fclose(in);
    ok = (std::fclose(out) == 0) && ok;
    return ok;
}

struct Pending {
    int build = 0;
    std::string sha256;
    std::uint64_t size = 0;
};

Pending ReadPending() {
    Pending pending;
    if (std::FILE* file = std::fopen(kPendingPath, "r")) {
        char sha[65] = {};
        unsigned long long size = 0;
        if (std::fscanf(file, "%d %64s %llu", &pending.build, sha, &size) == 3) {
            pending.sha256 = sha;
            pending.size = size;
        } else {
            pending = {};
        }
        std::fclose(file);
    }
    return pending;
}

void ClearPending() {
    std::remove(kPendingPath);
    std::remove(kStagedPath);
}

}  // namespace

const BuildInfo& Current() {
    static const BuildInfo info{MIL_HUB_BUILD, MIL_HUB_VERSION, MIL_HUB_COMMIT};
    return info;
}

std::string CurrentLabel() {
    const BuildInfo& info = Current();
    if (info.build <= 0) {
        return info.version + " (build local)";
    }
    return info.version + " (build " + std::to_string(info.build) + ", " + info.commit + ")";
}

void SetExecutablePath(const std::string& argv0) {
    if (argv0.rfind("sdmc:/", 0) == 0 && argv0.size() > 4 && argv0.compare(argv0.size() - 4, 4, ".nro") == 0) {
        g_exePath = argv0;
    }
}

const std::string& ExecutablePath() { return g_exePath; }

void CheckAsync(std::function<void(const UpdateInfo&)> onAvailable) {
    std::remove(kSkipPath);  // "Ignorar esta versão" foi removido
    if (Current().build <= 0) {
        diag::Step("atualização: build local, sem verificação");
        return;
    }
    const Pending pending = ReadPending();
    if (pending.build > 0 && pending.build <= Current().build) {
        ClearPending();  // já está nesta versão (ou mais nova)
    }
    RunHeavy([onAvailable]() {
        mil::HttpResponse response;
        std::string error;
        // MIL_HUB_UPDATE_URL: só para testes no PC (aponta para um latest.json local).
        const char* overrideUrl = std::getenv("MIL_HUB_UPDATE_URL");
        if (!mil::HttpGetToString(overrideUrl ? overrideUrl : kLatestUrl, response, error)) {
            diag::Step("atualização: não foi possível consultar (" + error + ")");
            return;
        }
        picojson::value root;
        const std::string parseError = picojson::parse(root, response.body);
        if (!parseError.empty() || !root.is<picojson::object>()) {
            diag::Step("atualização: latest.json inválido");
            return;
        }
        const auto& object = root.get<picojson::object>();
        const auto text = [&](const char* key) {
            auto it = object.find(key);
            return it != object.end() && it->second.is<std::string>() ? it->second.get<std::string>() : std::string();
        };
        const auto number = [&](const char* key) {
            auto it = object.find(key);
            return it != object.end() && it->second.is<double>() ? it->second.get<double>() : 0.0;
        };
        UpdateInfo info;
        info.build = static_cast<int>(number("build"));
        info.version = text("version");
        info.commit = text("commit");
        info.nroUrl = text("nroUrl");
        info.sha256 = text("sha256");
        info.size = static_cast<std::uint64_t>(number("size"));
        info.notes = text("notes");
        diag::Step("atualização: publicado build " + std::to_string(info.build) + ", atual " +
                   std::to_string(Current().build));
        if (info.build <= Current().build || info.nroUrl.empty() || info.sha256.size() != 64 ||
            false) {
            return;
        }
        brls::sync([onAvailable, info]() { onAvailable(info); });
    });
}

bool Download(const UpdateInfo& info, const std::function<void(std::uint64_t, std::uint64_t)>& progress, std::string& error) {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/mil_hub", 0777);
    mkdir(kWorkDir, 0777);

    // Já baixado e conferido antes (ex.: o usuário escolheu reiniciar depois).
    const Pending pending = ReadPending();
    if (pending.build == info.build && pending.sha256 == info.sha256) {
        std::uint64_t size = 0;
        if (FileSha256(kStagedPath, &size) == info.sha256) {
            progress(size, size);
            return true;
        }
    }
    ClearPending();

    // 1. Baixa para a área temporária (nunca direto por cima do app em execução).
    mil::HttpDownloadOptions options;
    options.retryCount = 2;
    options.probeDownloadInfo = false;
    options.allowResume = false;
    std::size_t bytes = 0;
    struct Ctx {
        const std::function<void(std::uint64_t, std::uint64_t)>* progress;
    } ctx{&progress};
    options.progressCallback = [](std::uint64_t done, std::uint64_t total, bool, void* user) {
        (*static_cast<Ctx*>(user)->progress)(done, total);
    };
    options.progressUserData = &ctx;
    if (!mil::HttpDownloadToFileWithOptions(info.nroUrl, kStagedPath, options, &bytes, error)) {
        std::remove(kStagedPath);
        return false;
    }

    // 2. Confere o que chegou.
    std::uint64_t stagedSize = 0;
    const std::string stagedSha = FileSha256(kStagedPath, &stagedSize);
    if (stagedSha != info.sha256 || (info.size && stagedSize != info.size) || !LooksLikeMilHub(kStagedPath)) {
        std::remove(kStagedPath);
        error = "O arquivo baixado não confere (tamanho, SHA-256 ou assinatura do MIL Hub).";
        return false;
    }

    // 3. Marca como pendente: a troca acontece na saída do app.
    std::FILE* file = std::fopen(kPendingPath, "w");
    if (!file) {
        std::remove(kStagedPath);
        error = "Não foi possível registrar a atualização baixada.";
        return false;
    }
    std::fprintf(file, "%d %s %llu\n", info.build, info.sha256.c_str(), static_cast<unsigned long long>(stagedSize));
    std::fclose(file);
    diag::Step("atualização: build " + std::to_string(info.build) + " baixado; será aplicado ao sair");
    return true;
}

int PendingBuild() {
    const Pending pending = ReadPending();
    return pending.build > Current().build || Current().build <= 0 ? pending.build : 0;
}

void RestartToApply() {
    g_restartRequested = true;
    brls::Application::quit();
}

bool ApplyPendingAtExit() {
    const Pending pending = ReadPending();
    const std::string exe = ExecutablePath();
    bool applied = false;
    if (pending.build > 0 && (Current().build <= 0 || pending.build > Current().build)) {
        std::uint64_t stagedSize = 0;
        if (exe.empty()) {
            diag::Step("atualização: caminho do .nro desconhecido; não aplicada");
        } else if (FileSha256(kStagedPath, &stagedSize) != pending.sha256 || !LooksLikeMilHub(kStagedPath)) {
            diag::Step("atualização: arquivo baixado não confere; descartado");
            ClearPending();
        } else {
#if defined(__SWITCH__)
            // O romfs mantém o .nro aberto; sem fechá-lo o console recusa gravar.
            romfsExit();
#endif
            std::uint64_t installedSize = 0;
            if (!CopyFile(exe, kBackupPath)) {
                diag::Step("atualização: não foi possível copiar a versão atual; não aplicada");
            } else if (!CopyFile(kStagedPath, exe) || FileSha256(exe, &installedSize) != pending.sha256) {
                CopyFile(kBackupPath, exe);
                diag::Step("atualização: falha ao gravar; versão anterior restaurada");
            } else {
                applied = true;
                diag::Step("atualização: build " + std::to_string(pending.build) + " aplicado em " + exe);
            }
            std::remove(kBackupPath);
            if (applied) {
                ClearPending();
            }
        }
    }
#if defined(__SWITCH__)
    if (g_restartRequested && !exe.empty() && envHasNextLoad()) {
        envSetNextLoad(exe.c_str(), exe.c_str());
        diag::Step("reabrindo o MIL Hub");
        return true;
    }
#endif
    return g_restartRequested;  // pelo atalho, o carregador reabre o app sozinho
}

}  // namespace hub::updater
