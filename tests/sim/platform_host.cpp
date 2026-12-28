// Implementação de mil/platform.hpp para o simulador de PC.
// Títulos instalados vêm, opcionalmente, de um arquivo JSON simples indicado em
// MIL_SIM_INSTALLED: [{"titleId":"0100...","name":"...","version":0,"buildId":""}].
#include "mil/platform.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#include "picojson.h"

namespace mil {

namespace {
constexpr u32 kWidth = 1280;
constexpr u32 kHeight = 720;
}

bool InitializePlatform(PlatformSession& session, std::string& note) {
    session.nifmReady = true;
    session.socketReady = true;
    session.romfsReady = true;
    session.framebufferReady = R_SUCCEEDED(framebufferCreate(&session.framebuffer, nwindowGetDefault(), kWidth, kHeight,
                                                             PIXEL_FORMAT_RGBA_8888, 2));
    note = "Simulador de PC: vídeo e rede do host.";
    return true;
}

void ShutdownPlatform(PlatformSession& session) {
    if (session.framebufferReady) {
        framebufferClose(&session.framebuffer);
        session.framebufferReady = false;
    }
}

std::vector<InstalledTitle> LoadInstalledTitles(const AppConfig&, const CatalogIndex*, std::string& note) {
    std::vector<InstalledTitle> titles;
    const char* path = std::getenv("MIL_SIM_INSTALLED");
    if (!path) {
        note = "Simulador: nenhum título instalado.";
        return titles;
    }
    std::ifstream input(path);
    std::stringstream buffer;
    buffer << input.rdbuf();
    picojson::value root;
    const std::string error = picojson::parse(root, buffer.str());
    if (!error.empty() || !root.is<picojson::array>()) {
        note = "Simulador: MIL_SIM_INSTALLED inválido.";
        return titles;
    }
    for (const auto& item : root.get<picojson::array>()) {
        if (!item.is<picojson::object>()) {
            continue;
        }
        const auto& obj = item.get<picojson::object>();
        auto text = [&](const char* key) {
            auto it = obj.find(key);
            return it != obj.end() && it->second.is<std::string>() ? it->second.get<std::string>() : std::string();
        };
        InstalledTitle title;
        title.titleIdHex = text("titleId");
        title.baseTitleIdHex = title.titleIdHex;
        title.applicationId = std::strtoull(title.titleIdHex.c_str(), nullptr, 16);
        title.name = text("name");
        title.buildIdHex = text("buildId");
        title.localIconPath = text("icon");
        titles.push_back(title);
    }
    note = "Simulador: títulos de MIL_SIM_INSTALLED.";
    return titles;
}

bool TryResolveInstalledTitleBuildId(InstalledTitle& title, bool, std::string& note) {
    // MIL_SIM_BUILD_ID: build "descoberto" para qualquer jogo, depois de uma espera como a da rede.
    if (const char* found = std::getenv("MIL_SIM_BUILD_ID"); found && title.buildIdHex.empty()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        title.buildIdHex = found;
    }
    note = title.buildIdHex.empty() ? "Simulador: build id desconhecido." : "";
    return !title.buildIdHex.empty();
}

std::string GetPreferredLanguageCode() {
    const char* lang = std::getenv("MIL_SIM_LANG");
    return lang ? lang : "pt-BR";
}

bool IsEmulatorEnvironment() { return GetRuntimeEnvironment() == RuntimeEnvironment::Emulator; }

RuntimeEnvironment GetRuntimeEnvironment() {
    const char* env = std::getenv("MIL_SIM_ENV");
    if (env && std::string(env) == "emulator") {
        return RuntimeEnvironment::Emulator;
    }
    return RuntimeEnvironment::Console;
}

const char* RuntimeEnvironmentLabel(RuntimeEnvironment environment) {
    switch (environment) {
        case RuntimeEnvironment::Unknown:
            return "unknown";
        case RuntimeEnvironment::Emulator:
            return "emulator";
        case RuntimeEnvironment::Console:
        default:
            return "console";
    }
}

std::string GetLoaderInfoSummary() { return "nx-hbloader (mil-sim)"; }

}  // namespace mil
