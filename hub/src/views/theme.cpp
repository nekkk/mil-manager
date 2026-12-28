#include "views/theme.hpp"

#include <cstdio>
#include <string>

#include "mil/config.hpp"

namespace hub {

namespace {

bool g_dark = true;
bool g_consoleDark = true;

// Arquivo próprio: o "theme=" do settings.ini veio do app antigo, não é escolha do Hub.
std::string ChoicePath() { return std::string(mil::kConfigRootDir) + "/hub-theme.txt"; }

NVGcolor Pick(NVGcolor dark, NVGcolor light) { return g_dark ? dark : light; }

void Apply() {
    brls::Application::getPlatform()->setThemeVariant(g_dark ? brls::ThemeVariant::DARK : brls::ThemeVariant::LIGHT);
}

// Diálogos, destaque de foco e teclado são do borealis: troca o azul pelas cores da marca.
void PaintBorealis(brls::Theme& target, bool dark) {
    const bool saved = g_dark;
    g_dark = dark;
    target.addColor("brls/clear", palette::background());
    target.addColor("brls/background", dark ? palette::surface() : palette::panel());
    target.addColor("brls/text", palette::text());
    target.addColor("brls/text_disabled", palette::muted());
    target.addColor("brls/accent", palette::accent());
    target.addColor("brls/click_pulse", nvgRGBA(255, 210, 26, 60));
    target.addColor("brls/highlight/background", palette::surfaceStrong());
    target.addColor("brls/highlight/color1", palette::accent());
    target.addColor("brls/highlight/color2", palette::edge());
    target.addColor("brls/sidebar/active_item", palette::accent());
    target.addColor("brls/sidebar/separator", palette::surfaceStrong());
    target.addColor("brls/button/primary_enabled_background", palette::red());
    target.addColor("brls/button/primary_enabled_text", palette::white());
    target.addColor("brls/button/highlight_enabled_text", palette::accent());
    target.addColor("brls/list/listItem_value_color", palette::accent());
    target.addColor("brls/slider/line_filled", palette::red());
    g_dark = saved;
}

}  // namespace

namespace palette {
NVGcolor black() { return nvgRGB(10, 10, 10); }
NVGcolor white() { return nvgRGB(255, 255, 255); }
NVGcolor red() { return nvgRGB(238, 22, 38); }
NVGcolor yellow() { return nvgRGB(255, 210, 26); }
NVGcolor clear() { return nvgRGBA(0, 0, 0, 0); }
NVGcolor background() { return Pick(nvgRGB(22, 22, 22), nvgRGB(236, 236, 236)); }
NVGcolor panel() { return Pick(black(), white()); }
NVGcolor edge() { return Pick(white(), black()); }
NVGcolor surface() { return Pick(nvgRGB(36, 36, 36), nvgRGB(238, 238, 238)); }
NVGcolor surfaceStrong() { return Pick(nvgRGB(62, 62, 62), nvgRGB(212, 212, 212)); }
NVGcolor text() { return Pick(white(), black()); }
NVGcolor muted() { return Pick(nvgRGB(184, 184, 184), nvgRGB(84, 84, 84)); }
NVGcolor accent() { return Pick(yellow(), nvgRGB(208, 14, 30)); }
NVGcolor ok() { return Pick(nvgRGB(101, 212, 126), nvgRGB(20, 122, 54)); }
NVGcolor okText() { return Pick(black(), white()); }
NVGcolor danger() { return Pick(nvgRGB(255, 104, 112), nvgRGB(200, 14, 30)); }
}  // namespace palette

namespace theme {

void Init() {
    g_consoleDark = brls::Application::getPlatform()->getThemeVariant() == brls::ThemeVariant::DARK;
    g_dark = g_consoleDark;
    if (std::FILE* file = std::fopen(ChoicePath().c_str(), "r")) {
        char value[16] = {};
        if (std::fscanf(file, "%15s", value) == 1) {
            const std::string choice = value;
            g_dark = choice == "dark" || (choice != "light" && g_consoleDark);
        }
        std::fclose(file);
    }
    PaintBorealis(brls::Theme::getDarkTheme(), true);
    PaintBorealis(brls::Theme::getLightTheme(), false);
    Apply();
}

bool IsDark() { return g_dark; }

void Toggle() {
    g_dark = !g_dark;
    Apply();
    if (g_dark == g_consoleDark) {
        std::remove(ChoicePath().c_str());  // igual ao console: volta a acompanhá-lo
    } else if (std::FILE* file = std::fopen(ChoicePath().c_str(), "w")) {
        std::fputs(g_dark ? "dark" : "light", file);
        std::fclose(file);
    }
    // As dicas da barra inferior guardam a cor ao serem criadas.
    brls::Application::getGlobalHintsUpdateEvent()->fire();
}

}  // namespace theme

}  // namespace hub
