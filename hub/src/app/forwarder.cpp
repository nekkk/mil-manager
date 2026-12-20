#include "app/forwarder.hpp"

#include <switch.h>

#if !defined(MIL_FORWARDER_NO_BRLS)
#include <borealis.hpp>
#endif

#include <mbedtls/sha256.h>
#include <mbedtls/version.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sys/stat.h>
#if !defined(_WIN32)
#include <sys/statvfs.h>
#endif
#include <vector>

#include "app/diag.hpp"
#include "app/threads.hpp"
#include "picojson.h"

#if MBEDTLS_VERSION_MAJOR >= 3
#define mbedtls_sha256_starts_ret mbedtls_sha256_starts
#define mbedtls_sha256_update_ret mbedtls_sha256_update
#define mbedtls_sha256_finish_ret mbedtls_sha256_finish
#endif

#ifndef BRLS_RESOURCES
#define BRLS_RESOURCES "./resources/"
#endif

namespace hub::forwarder {

#if !defined(MIL_HUB_HAS_FORWARDER_BACKEND)
Backend* GetBackend() { return nullptr; }
#endif

namespace {

constexpr const char* kDefaultWorkDir = "sdmc:/switch/mil_hub/update";
constexpr const char* kManifestRelPath = "forwarder/forwarder.json";
constexpr const char* kBundledNspRelPath = "forwarder/mil_hub_forwarder.nsp";

struct Manifest {
    int forwarderVersion = 0;
    std::string titleIdHex;
    std::uint64_t titleId = 0;
    std::string nroPath;
    std::string sha256;
    std::uint64_t size = 0;
};

struct ScopedFileRemoval {
    std::string path;
    ~ScopedFileRemoval() {
        if (!path.empty()) {
            std::remove(path.c_str());
        }
    }
};

void SyncToUi(std::function<void()> fn) {
#if !defined(MIL_FORWARDER_NO_BRLS)
    brls::sync(std::move(fn));
#else
    fn();
#endif
}

std::string LowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool FileReadable(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) {
        return false;
    }
    std::fclose(file);
    return true;
}

std::string ResolveBundledResource(const char* relativePath) {
    if (const char* overrideDir = std::getenv("MIL_HUB_FORWARDER_DIR")) {
        if (*overrideDir) {
            std::string dir(overrideDir);
            if (dir.back() != '/') {
                dir.push_back('/');
            }
            const char* leaf = std::strrchr(relativePath, '/');
            return dir + (leaf ? leaf + 1 : relativePath);
        }
    }
    const std::string romfsCandidate = std::string("romfs:/") + relativePath;
    if (FileReadable(romfsCandidate)) {
        return romfsCandidate;
    }
    const std::string brlsCandidate = std::string(BRLS_RESOURCES) + relativePath;
    if (FileReadable(brlsCandidate)) {
        return brlsCandidate;
    }
    return romfsCandidate;
}

std::string StagedNspPath() {
    if (const char* workOverride = std::getenv("MIL_HUB_FORWARDER_WORK_DIR")) {
        if (*workOverride) {
            std::string dir(workOverride);
            mkdir(dir.c_str(), 0777);
            if (dir.back() != '/') {
                dir.push_back('/');
            }
            return dir + "forwarder.nsp";
        }
    }
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/mil_hub", 0777);
    mkdir(kDefaultWorkDir, 0777);
    return std::string(kDefaultWorkDir) + "/forwarder.nsp";
}

bool LoadManifest(Manifest& out, std::string& error) {
    const std::string manifestPath = ResolveBundledResource(kManifestRelPath);
    std::ifstream input(manifestPath, std::ios::binary);
    if (!input.good()) {
        error = "Manifesto do atalho não encontrado (" + manifestPath + ").";
        return false;
    }
    const std::string body((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    picojson::value root;
    const std::string parseError = picojson::parse(root, body);
    if (!parseError.empty() || !root.is<picojson::object>()) {
        error = "Manifesto forwarder.json inválido.";
        return false;
    }

    const auto& obj = root.get<picojson::object>();
    const auto getString = [&](const char* key) -> std::string {
        const auto it = obj.find(key);
        return it != obj.end() && it->second.is<std::string>() ? it->second.get<std::string>() : std::string();
    };
    const auto getNumber = [&](const char* key) -> double {
        const auto it = obj.find(key);
        return it != obj.end() && it->second.is<double>() ? it->second.get<double>() : 0.0;
    };

    out.forwarderVersion = static_cast<int>(getNumber("forwarderVersion"));
    out.titleIdHex = getString("titleId");
    out.nroPath = getString("nroPath");
    out.sha256 = LowerAscii(getString("sha256"));
    out.size = static_cast<std::uint64_t>(getNumber("size"));

    if (out.titleIdHex.size() != 16) {
        error = "Title ID ausente ou inválido em forwarder.json.";
        return false;
    }
    char* endPtr = nullptr;
    out.titleId = std::strtoull(out.titleIdHex.c_str(), &endPtr, 16);
    if (!endPtr || *endPtr != '\0' || out.titleId == 0) {
        error = "Title ID hexadecimal inválido em forwarder.json.";
        return false;
    }
    if (out.sha256.size() != 64 || out.size == 0) {
        error = "SHA-256 ou tamanho ausente em forwarder.json.";
        return false;
    }
    return true;
}

int ParseDisplayVersion(const char* raw, std::size_t maxLen) {
    if (!raw || maxLen == 0) {
        return 0;
    }
    std::size_t len = 0;
    while (len < maxLen && raw[len] != '\0') {
        ++len;
    }
    const std::string text(raw, len);
    char* endPtr = nullptr;
    const long val = std::strtol(text.c_str(), &endPtr, 10);
    if (endPtr == text.c_str() || val < 0) {
        return 0;
    }
    return static_cast<int>(val);
}

std::string FileSha256(const std::string& path, std::uint64_t* outSize) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) {
        return {};
    }
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts_ret(&ctx, 0);
    std::vector<unsigned char> buffer(64 * 1024);  // heap: preserva a pilha
    std::uint64_t total = 0;
    std::size_t got = 0;
    while ((got = std::fread(buffer.data(), 1, buffer.size(), file)) > 0) {
        mbedtls_sha256_update_ret(&ctx, buffer.data(), got);
        total += got;
    }
    const bool hadError = std::ferror(file) != 0;
    std::fclose(file);
    unsigned char digest[32] = {};
    mbedtls_sha256_finish_ret(&ctx, digest);
    mbedtls_sha256_free(&ctx);
    if (hadError) {
        return {};
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(64);
    for (unsigned char byte : digest) {
        hex.push_back(kHex[byte >> 4]);
        hex.push_back(kHex[byte & 0x0F]);
    }
    if (outSize) {
        *outSize = total;
    }
    return hex;
}

bool CopyFileHeap(const std::string& from, const std::string& to) {
    std::FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) {
        return false;
    }
    std::FILE* out = std::fopen(to.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }
    std::vector<unsigned char> buffer(256 * 1024);  // blocos de 256 KB no heap
    bool ok = true;
    std::size_t got = 0;
    while ((got = std::fread(buffer.data(), 1, buffer.size(), in)) > 0) {
        if (std::fwrite(buffer.data(), 1, got, out) != got) {
            ok = false;
            break;
        }
    }
    if (std::ferror(in) != 0) {
        ok = false;
    }
    std::fclose(in);
    ok = (std::fclose(out) == 0) && ok;
    return ok;
}

bool CheckFreeSpace(std::uint64_t nspSize, std::string& error) {
    const std::uint64_t minSdBytes = nspSize * 2 + 2ULL * 1024ULL * 1024ULL;
    const std::uint64_t minInstallBytes = nspSize + 1024ULL * 1024ULL;

    if (const char* fakeSd = std::getenv("MIL_HUB_FORWARDER_FAKE_SD_FREE_BYTES")) {
        const std::uint64_t avail = std::strtoull(fakeSd, nullptr, 10);
        if (avail < minSdBytes) {
            error = "Espaço livre insuficiente no cartão SD para preparar o atalho.";
            return false;
        }
    } else {
#if !defined(_WIN32)
        struct statvfs vfs {};
        if (statvfs("sdmc:/", &vfs) == 0 || statvfs(".", &vfs) == 0) {
            const std::uint64_t avail = static_cast<std::uint64_t>(vfs.f_bavail) * static_cast<std::uint64_t>(vfs.f_frsize);
            if (avail < minSdBytes) {
                error = "Espaço livre insuficiente no cartão SD para instalar o atalho.";
                return false;
            }
        }
#endif
    }

    if (const char* fakeNand = std::getenv("MIL_HUB_FORWARDER_FAKE_NAND_FREE_BYTES")) {
        const std::uint64_t avail = std::strtoull(fakeNand, nullptr, 10);
        if (avail < minInstallBytes) {
            error = "Espaço livre insuficiente na memória interna (NAND) para instalar o atalho.";
            return false;
        }
    }
#if defined(__SWITCH__)
    if (R_SUCCEEDED(nsInitialize())) {
        s64 sdFree = -1;
        s64 nandFree = -1;
        const bool sdOk = R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_SdCard, &sdFree)) && sdFree >= 0;
        const bool nandOk = R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_BuiltInUser, &nandFree)) && nandFree >= 0;
        nsExit();
        const bool enoughSd = sdOk && static_cast<std::uint64_t>(sdFree) >= minInstallBytes;
        const bool enoughNand = nandOk && static_cast<std::uint64_t>(nandFree) >= minInstallBytes;
        if ((sdOk || nandOk) && !enoughSd && !enoughNand) {
            error = "Espaço livre insuficiente no armazenamento do console (SD/NAND) para instalar o atalho.";
            return false;
        }
    }
#endif
    return true;
}

}  // namespace

Status Query() {
    Status status;
    Backend* backend = GetBackend();
    if (!backend) {
        return status;
    }
    status.backendPresent = true;

    Manifest manifest;
    std::string manifestError;
    if (!LoadManifest(manifest, manifestError)) {
        status.unavailableReason = manifestError;
        return status;
    }
    status.bundledVersion = manifest.forwarderVersion;
    status.nroPath = manifest.nroPath;

    if (!backend->available(status.unavailableReason)) {
        return status;
    }

    if (R_SUCCEEDED(nsInitialize())) {
        // ~144 KB: sempre no heap para não estourar a pilha no Switch.
        auto controlData = std::make_unique<NsApplicationControlData>();
        u64 actualSize = 0;
        const Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, manifest.titleId,
                                                      controlData.get(), sizeof(NsApplicationControlData), &actualSize);
        nsExit();
        if (R_SUCCEEDED(rc) && actualSize >= sizeof(controlData->nacp)) {
            status.installed = true;
            status.installedVersion =
                ParseDisplayVersion(controlData->nacp.display_version, sizeof(controlData->nacp.display_version));
        }
    }
    return status;
}

BackendResult InstallSync(const Progress& progress) {
    Backend* backend = GetBackend();
    if (!backend) {
        return {false, "Instalador de atalho não disponível neste build."};
    }

    diag::Step(std::string("forwarder: iniciando instalação com backend ") + backend->name());

    std::string unavailableReason;
    if (!backend->available(unavailableReason)) {
        diag::Step("forwarder: indisponível — " + unavailableReason);
        return {false, unavailableReason};
    }

    Manifest manifest;
    std::string error;
    if (!LoadManifest(manifest, error)) {
        diag::Step("forwarder: erro no manifesto — " + error);
        return {false, error};
    }

    const std::string stagedPath = StagedNspPath();
    std::remove(stagedPath.c_str());
    ScopedFileRemoval tempCleanup{stagedPath};

    diag::Step("forwarder: conferindo espaço livre");
    if (!CheckFreeSpace(manifest.size, error)) {
        diag::Step("forwarder: sem espaço — " + error);
        return {false, error};
    }

    const std::string bundledNspPath = ResolveBundledResource(kBundledNspRelPath);
    diag::Step("forwarder: copiando " + bundledNspPath + " para " + stagedPath);
    if (!CopyFileHeap(bundledNspPath, stagedPath)) {
        diag::Step("forwarder: falha ao copiar NSP para o cartão SD");
        return {false, "Não foi possível copiar o NSP do atalho para a área temporária no cartão SD."};
    }

    diag::Step("forwarder: conferindo SHA-256 do NSP temporário");
    std::uint64_t stagedSize = 0;
    const std::string stagedSha = FileSha256(stagedPath, &stagedSize);
    if (stagedSize != manifest.size || stagedSha != manifest.sha256) {
        diag::Step("forwarder: SHA-256 divergente (esperado " + manifest.sha256 + ", obtido " + stagedSha + ")");
        return {false, "O arquivo do atalho não confere com o SHA-256 esperado. A instalação foi cancelada."};
    }

    diag::Step("forwarder: executando backend de instalação");
    BackendResult result = backend->install(stagedPath, progress);
    diag::Step(std::string("forwarder: resultado=") + (result.ok ? "ok" : "falha (" + result.message + ")"));
    return result;
}

BackendResult UninstallSync() {
    Manifest manifest;
    std::string error;
    if (!LoadManifest(manifest, error)) {
        return {false, error};
    }

    diag::Step("forwarder: removendo título " + manifest.titleIdHex);

    bool runningFromForwarder = false;
#if defined(__SWITCH__)
    u64 currentProgramId = 0;
    if (R_SUCCEEDED(svcGetInfo(&currentProgramId, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) &&
        currentProgramId == manifest.titleId) {
        runningFromForwarder = true;
    }
#endif

    const Result initRc = nsInitialize();
    if (R_FAILED(initRc)) {
        return {false, "Não foi possível acessar o serviço NS do console."};
    }
    const Result deleteRc = nsDeleteApplicationCompletely(manifest.titleId);
    nsExit();

    if (R_FAILED(deleteRc)) {
        diag::Step("forwarder: falha ao remover título");
        if (runningFromForwarder) {
            return {false,
                    "Não é possível remover o atalho enquanto o MIL Hub está aberto por ele.\n\n"
                    "Abra o MIL Hub pelo Álbum (hbmenu) para removê-lo por aqui, ou apague o ícone direto no menu do "
                    "console (botão + → Gerenciar software → Apagar software)."};
        }
        char hex[24];
        std::snprintf(hex, sizeof(hex), "0x%08X", static_cast<unsigned>(deleteRc));
        return {false, std::string("Não foi possível remover o atalho (erro ") + hex + ")."};
    }

    diag::Step("forwarder: atalho removido");
    return {true, "Atalho removido da tela inicial."};
}

void InstallAsync(std::function<void(const BackendResult&)> done, Progress progress) {
    RunHeavy([done = std::move(done), progress = std::move(progress)]() {
        Progress throttledProgress;
        if (progress) {
            auto lastMs = std::make_shared<long long>(0);
            throttledProgress = [progress, lastMs](std::uint64_t current, std::uint64_t total) {
                const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count();
                if (current < total && now - *lastMs < 60) {
                    return;
                }
                *lastMs = now;
                SyncToUi([progress, current, total]() { progress(current, total); });
            };
        }
        const BackendResult result = InstallSync(throttledProgress);
        SyncToUi([done, result]() {
            if (done) {
                done(result);
            }
        });
    });
}

void UninstallAsync(std::function<void(const BackendResult&)> done) {
    RunHeavy([done = std::move(done)]() {
        const BackendResult result = UninstallSync();
        SyncToUi([done, result]() {
            if (done) {
                done(result);
            }
        });
    });
}

}  // namespace hub::forwarder
