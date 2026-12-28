#include "app/forwarder_backend.hpp"

#include "app/forwarder.hpp"

#include <switch.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "app/diag.hpp"

namespace hub::forwarder {
namespace {

// Modos controlados por variável de ambiente para testes no PC / simulador:
//   MIL_HUB_FAKE_FORWARDER=ok          (padrão: instala com sucesso)
//   MIL_HUB_FAKE_FORWARDER=slow        (simula progresso lento em etapas)
//   MIL_HUB_FAKE_FORWARDER=fail        (simula falha do instalador)
//   MIL_HUB_FAKE_FORWARDER=unavailable (simula console/ambiente sem suporte)
//   MIL_HUB_FAKE_FORWARDER_TITLE_ID    (hex opcional, padrão 01004D494C481000)
//   MIL_HUB_FAKE_FORWARDER_VERSION     (versão gravada no NACP simulado, padrão: a do forwarder.json)
std::string FakeMode() {
    const char* env = std::getenv("MIL_HUB_FAKE_FORWARDER");
    return env ? std::string(env) : "ok";
}

std::uint64_t FakeTitleId() {
    const char* env = std::getenv("MIL_HUB_FAKE_FORWARDER_TITLE_ID");
    return std::strtoull(env && *env ? env : "01004D494C481000", nullptr, 16);
}

std::string FakeDisplayVersion() {
    const char* env = std::getenv("MIL_HUB_FAKE_FORWARDER_VERSION");
    return env && *env ? std::string(env) : std::to_string(Query().bundledVersion);
}

class FakeForwarderBackend final : public Backend {
public:
    const char* name() const override { return "fake"; }

    bool available(std::string& reason) override {
        if (FakeMode() == "unavailable") {
            reason = "Instalação de atalho desativada no modo simulado (unavailable).";
            return false;
        }
        return true;
    }

    BackendResult install(const std::string& nspPath, const Progress& progress) override {
        std::string reason;
        if (!available(reason)) {
            return {false, reason};
        }

        diag::Step("forwarder[fake]: validando NSP em " + nspPath);
        std::FILE* file = std::fopen(nspPath.c_str(), "rb");
        if (!file) {
            return {false, "NSP temporário não encontrado em " + nspPath};
        }
        unsigned char header[4] = {};
        const std::size_t got = std::fread(header, 1, sizeof(header), file);
        std::fseek(file, 0, SEEK_END);
        const long totalSigned = std::ftell(file);
        std::fclose(file);

        if (got != 4 || std::memcmp(header, "PFS0", 4) != 0 || totalSigned <= 0) {
            return {false, "Arquivo temporário não é um NSP (PFS0) válido."};
        }

        const std::uint64_t total = static_cast<std::uint64_t>(totalSigned);
        const std::string mode = FakeMode();
        const int steps = mode == "slow" ? 10 : 4;
        const int delayMs = mode == "slow" ? 80 : 5;
        for (int step = 1; step <= steps; ++step) {
            std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
            if (progress) {
                progress((total * static_cast<std::uint64_t>(step)) / static_cast<std::uint64_t>(steps), total);
            }
        }

        if (mode == "fail") {
            diag::Step("forwarder[fake]: falha simulada");
            return {false, "Falha simulada pelo backend de testes."};
        }

        milSimRegisterInstalledApplication(FakeTitleId(), "MIL Hub", "MIL", FakeDisplayVersion().c_str());
        diag::Step("forwarder[fake]: atalho registrado no simulador");
        return {true, "Atalho instalado na tela inicial (simulador)."};
    }
};

}  // namespace

Backend* GetBackend() {
    static FakeForwarderBackend backend;
    return &backend;
}

}  // namespace hub::forwarder
