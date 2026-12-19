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
constexpr const char* kSkipPath = "sdmc:/switch/mil_hub/update/skip-build.txt";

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

int SkippedBuild() {
    std::FILE* file = std::fopen(kSkipPath, "r");
    int build = 0;
    if (file) {
        if (std::fscanf(file, "%d", &build) != 1) {
            build = 0;
        }
        std::fclose(file);
    }
    return build;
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

void SkipBuild(int build) {
    mkdir(kWorkDir, 0777);
    if (std::FILE* file = std::fopen(kSkipPath, "w")) {
        std::fprintf(file, "%d\n", build);
        std::fclose(file);
    }
}

void CheckAsync(std::function<void(const UpdateInfo&)> onAvailable) {
    if (Current().build <= 0) {
        diag::Step("atualização: build local, sem verificação");
        return;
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
            info.build == SkippedBuild()) {
            return;
        }
        brls::sync([onAvailable, info]() { onAvailable(info); });
    });
}

bool Install(const UpdateInfo& info, const std::function<void(std::uint64_t, std::uint64_t)>& progress, std::string& error) {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/mil_hub", 0777);
    mkdir(kWorkDir, 0777);
    std::remove(kStagedPath);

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

    // 3. Cópia de segurança do atual, grava o novo e confere de novo.
    const std::string exe = ExecutablePath();
    if (!CopyFile(exe, kBackupPath)) {
        std::remove(kStagedPath);
        error = "Não foi possível guardar uma cópia da versão atual.";
        return false;
    }
    std::uint64_t installedSize = 0;
    if (!CopyFile(kStagedPath, exe) || FileSha256(exe, &installedSize) != info.sha256) {
        CopyFile(kBackupPath, exe);
        std::remove(kStagedPath);
        error = "Falha ao gravar a atualização; a versão anterior foi restaurada.";
        return false;
    }
    std::remove(kStagedPath);
    std::remove(kBackupPath);
    diag::Step("atualização: build " + std::to_string(info.build) + " instalado em " + exe);
    return true;
}

}  // namespace hub::updater
