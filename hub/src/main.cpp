// MIL Hub — nova interface do Gerenciador M.I.L. (etapa 2, protótipo).
// Mesma base de dados e instalação do app v1; interface em borealis (GPU).

#include <borealis.hpp>
#include <cstdlib>

#include "views/main_activity.hpp"

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "-d") {
            brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);
        }
    }

    // Por enquanto a interface é só em português.
    brls::Platform::APP_LOCALE_DEFAULT = brls::LOCALE_PT_BR;

    if (!brls::Application::init()) {
        brls::Logger::error("Não foi possível iniciar o borealis");
        return EXIT_FAILURE;
    }
    brls::Application::createWindow("Gerenciador M.I.L.");
    brls::Application::getPlatform()->setThemeVariant(brls::ThemeVariant::DARK);
    brls::Application::setGlobalQuit(true);

    brls::Application::pushActivity(new hub::MainActivity());

    while (brls::Application::mainLoop()) {
    }
    return EXIT_SUCCESS;
}
