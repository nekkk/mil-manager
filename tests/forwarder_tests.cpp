// Testes de host da orquestração do instalador embutido do forwarder (seção 7 do guia):
// - NSP e forwarder.json reais do repositório conferem e instalam no backend falso
// - Atualização quando a versão instalada é menor que forwarderVersion
// - Remoção via nsDeleteApplicationCompletely
// - SHA-256 divergente aborta
// - Falta de espaço (SD e NAND) aborta
// - Falha e indisponibilidade do backend abortam
// - O arquivo temporário (forwarder.nsp) é apagado em todos os caminhos
#include <switch.h>

#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>

#include "app/forwarder.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

void SetEnv(const char* key, const std::string& value) {
#if defined(_WIN32)
    _putenv_s(key, value.c_str());
#else
    setenv(key, value.c_str(), 1);
#endif
}

void UnsetEnv(const char* key) {
#if defined(_WIN32)
    _putenv_s(key, "");
#else
    unsetenv(key);
#endif
}

void ResetTestEnv(const std::filesystem::path& workDir, const std::string& forwarderDir) {
    milSimClearInstalledApplications();
    SetEnv("MIL_HUB_FORWARDER_DIR", forwarderDir);
    SetEnv("MIL_HUB_FORWARDER_WORK_DIR", workDir.string());
    UnsetEnv("MIL_HUB_FAKE_FORWARDER");
    UnsetEnv("MIL_HUB_FAKE_FORWARDER_VERSION");
    UnsetEnv("MIL_HUB_FORWARDER_FAKE_SD_FREE_BYTES");
    UnsetEnv("MIL_HUB_FORWARDER_FAKE_NAND_FREE_BYTES");
}

std::string ReadAll(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void WriteAll(const std::filesystem::path& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

void TestInstallUpdateAndUninstall(const std::filesystem::path& baseTemp) {
    const auto workDir = baseTemp / "work_ok";
    std::filesystem::create_directories(workDir);
    const auto stagedNsp = workDir / "forwarder.nsp";
    ResetTestEnv(workDir, MIL_FORWARDER_RESOURCES_DIR);

    auto status0 = hub::forwarder::Query();
    CHECK(status0.backendPresent);
    CHECK(status0.unavailableReason.empty());
    CHECK(!status0.installed);
    CHECK(status0.bundledVersion >= 1);
    CHECK(status0.nroPath == "sdmc:/switch/mil_hub/mil_hub.nro");

    int progressCalls = 0;
    std::uint64_t lastDone = 0;
    std::uint64_t lastTotal = 0;
    const auto installRes = hub::forwarder::InstallSync([&](std::uint64_t done, std::uint64_t total) {
        ++progressCalls;
        lastDone = done;
        lastTotal = total;
    });
    CHECK(installRes.ok);
    CHECK(progressCalls >= 1);
    CHECK(lastTotal > 0 && lastDone == lastTotal);
    CHECK(!std::filesystem::exists(stagedNsp));

    const auto status1 = hub::forwarder::Query();
    CHECK(status1.installed);
    CHECK(status1.installedVersion == status1.bundledVersion);

    // Simula versão antiga instalada (0 < bundledVersion) para testar fluxo de atualização.
    milSimRegisterInstalledApplication(0x01004D494C481000ULL, "MIL Hub", "MIL", "0");
    const auto statusOld = hub::forwarder::Query();
    CHECK(statusOld.installed);
    CHECK(statusOld.installedVersion == 0);
    CHECK(statusOld.installedVersion < statusOld.bundledVersion);

    const auto updateRes = hub::forwarder::InstallSync();
    CHECK(updateRes.ok);
    CHECK(!std::filesystem::exists(stagedNsp));
    const auto statusUpdated = hub::forwarder::Query();
    CHECK(statusUpdated.installed && statusUpdated.installedVersion == statusUpdated.bundledVersion);

    // Remoção via nsDeleteApplicationCompletely.
    const auto uninstallRes = hub::forwarder::UninstallSync();
    CHECK(uninstallRes.ok);
    const auto statusAfterRemove = hub::forwarder::Query();
    CHECK(!statusAfterRemove.installed);
}

void TestSha256MismatchAbortsAndCleansTemp(const std::filesystem::path& baseTemp) {
    const auto workDir = baseTemp / "work_bad_sha";
    const auto badResDir = baseTemp / "res_bad_sha";
    std::filesystem::create_directories(workDir);
    std::filesystem::create_directories(badResDir);

    const std::filesystem::path realDir(MIL_FORWARDER_RESOURCES_DIR);
    std::filesystem::copy_file(realDir / "forwarder.json", badResDir / "forwarder.json",
                               std::filesystem::copy_options::overwrite_existing);
    std::string corruptedNsp = ReadAll(realDir / "mil_hub_forwarder.nsp");
    CHECK(!corruptedNsp.empty());
    corruptedNsp.back() ^= static_cast<char>(0xFF);  // mantém tamanho, altera SHA-256
    WriteAll(badResDir / "mil_hub_forwarder.nsp", corruptedNsp);

    ResetTestEnv(workDir, badResDir.string());
    const auto res = hub::forwarder::InstallSync();
    CHECK(!res.ok);
    CHECK(!std::filesystem::exists(workDir / "forwarder.nsp"));
    CHECK(!hub::forwarder::Query().installed);
}

void TestInsufficientSpaceAbortsAndCleansTemp(const std::filesystem::path& baseTemp) {
    const auto workDir = baseTemp / "work_no_space";
    std::filesystem::create_directories(workDir);
    const auto stagedNsp = workDir / "forwarder.nsp";
    WriteAll(stagedNsp, "lixo_anterior");

    ResetTestEnv(workDir, MIL_FORWARDER_RESOURCES_DIR);
    SetEnv("MIL_HUB_FORWARDER_FAKE_SD_FREE_BYTES", "1024");
    const auto sdRes = hub::forwarder::InstallSync();
    CHECK(!sdRes.ok);
    CHECK(!std::filesystem::exists(stagedNsp));
    CHECK(!hub::forwarder::Query().installed);

    WriteAll(stagedNsp, "lixo_anterior");
    ResetTestEnv(workDir, MIL_FORWARDER_RESOURCES_DIR);
    SetEnv("MIL_HUB_FORWARDER_FAKE_NAND_FREE_BYTES", "1024");
    const auto nandRes = hub::forwarder::InstallSync();
    CHECK(!nandRes.ok);
    CHECK(!std::filesystem::exists(stagedNsp));
    CHECK(!hub::forwarder::Query().installed);
}

void TestBackendFailureAndUnavailableCleanTemp(const std::filesystem::path& baseTemp) {
    const auto workDir = baseTemp / "work_fail";
    std::filesystem::create_directories(workDir);
    const auto stagedNsp = workDir / "forwarder.nsp";

    ResetTestEnv(workDir, MIL_FORWARDER_RESOURCES_DIR);
    SetEnv("MIL_HUB_FAKE_FORWARDER", "fail");
    const auto failRes = hub::forwarder::InstallSync();
    CHECK(!failRes.ok);
    CHECK(!std::filesystem::exists(stagedNsp));
    CHECK(!hub::forwarder::Query().installed);

    ResetTestEnv(workDir, MIL_FORWARDER_RESOURCES_DIR);
    SetEnv("MIL_HUB_FAKE_FORWARDER", "unavailable");
    const auto unavailStatus = hub::forwarder::Query();
    CHECK(unavailStatus.backendPresent);
    CHECK(!unavailStatus.unavailableReason.empty());
    const auto unavailRes = hub::forwarder::InstallSync();
    CHECK(!unavailRes.ok);
    CHECK(!std::filesystem::exists(stagedNsp));
}

void TestAsyncRunHeavy(const std::filesystem::path& baseTemp) {
    const auto workDir = baseTemp / "work_async";
    std::filesystem::create_directories(workDir);
    ResetTestEnv(workDir, MIL_FORWARDER_RESOURCES_DIR);

    std::mutex mutex;
    std::condition_variable cv;
    bool finished = false;
    hub::forwarder::BackendResult asyncResult;

    hub::forwarder::InstallAsync([&](const hub::forwarder::BackendResult& res) {
        std::lock_guard<std::mutex> lock(mutex);
        asyncResult = res;
        finished = true;
        cv.notify_one();
    });

    {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&]() { return finished; });
    }
    CHECK(asyncResult.ok);
    CHECK(!std::filesystem::exists(workDir / "forwarder.nsp"));
    CHECK(hub::forwarder::Query().installed);

    finished = false;
    hub::forwarder::UninstallAsync([&](const hub::forwarder::BackendResult& res) {
        std::lock_guard<std::mutex> lock(mutex);
        asyncResult = res;
        finished = true;
        cv.notify_one();
    });
    {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&]() { return finished; });
    }
    CHECK(asyncResult.ok);
    CHECK(!hub::forwarder::Query().installed);
}

}  // namespace

int main() {
    const auto baseTemp = std::filesystem::temp_directory_path() / "mil_hub_forwarder_tests";
    std::filesystem::remove_all(baseTemp);
    std::filesystem::create_directories(baseTemp);

    TestInstallUpdateAndUninstall(baseTemp);
    TestSha256MismatchAbortsAndCleansTemp(baseTemp);
    TestInsufficientSpaceAbortsAndCleansTemp(baseTemp);
    TestBackendFailureAndUnavailableCleanTemp(baseTemp);
    TestAsyncRunHeavy(baseTemp);

    std::filesystem::remove_all(baseTemp);
    if (g_failures == 0) {
        std::puts("forwarder_tests: ok");
        return 0;
    }
    std::fprintf(stderr, "forwarder_tests: %d falha(s)\n", g_failures);
    return 1;
}
