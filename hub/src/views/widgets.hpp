#pragma once

#include <functional>
#include <string>
#include <vector>

#include <borealis.hpp>

#include "app/remote_image.hpp"
#include "mil/models.hpp"

namespace hub {

// Paleta da interface (tema escuro inspirado no visual de "loja").
namespace palette {
inline NVGcolor background() { return nvgRGB(14, 17, 22); }
inline NVGcolor surface() { return nvgRGBA(255, 255, 255, 14); }
inline NVGcolor surfaceStrong() { return nvgRGBA(255, 255, 255, 26); }
inline NVGcolor border() { return nvgRGBA(255, 255, 255, 30); }
inline NVGcolor text() { return nvgRGB(240, 242, 245); }
inline NVGcolor muted() { return nvgRGB(160, 168, 178); }
inline NVGcolor accent() { return nvgRGB(213, 180, 93); }  // dourado M.I.L.
inline NVGcolor accentText() { return nvgRGB(24, 20, 10); }
inline NVGcolor ok() { return nvgRGB(109, 187, 123); }
inline NVGcolor danger() { return nvgRGB(220, 96, 96); }
}  // namespace palette

// Degradê (vertical ou horizontal) desenhado por cima de imagens.
class Gradient : public brls::View {
public:
    Gradient(NVGcolor from, NVGcolor to, bool horizontal);
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    NVGcolor from_;
    NVGcolor to_;
    bool horizontal_;
};

brls::Label* MakeLabel(const std::string& text, float size, NVGcolor color, bool wrap = false);

// Etiqueta pequena arredondada ("Tradução", "Instalado"...).
brls::Box* MakeChip(const std::string& text, NVGcolor background, NVGcolor foreground);

// Botão em pílula; primary = dourado, senão translúcido.
class PillButton : public brls::Box {
public:
    PillButton(const std::string& text, bool primary, std::function<void()> onClick);
    void setText(const std::string& text);
    void setPrimary(bool primary);

private:
    brls::Label* label_;
};

// Card de entrada com capa, degradê e textos sobrepostos.
class EntryCard : public brls::Box {
public:
    EntryCard(const mil::CatalogEntry& entry, float width, float height);
    static std::string Subtitle(const mil::CatalogEntry& entry);

private:
    std::string entryId_;
};

// Card compacto com ícone quadrado (trapaças/saves): ícones são leves e, para
// jogos instalados, vêm do próprio console, sem rede.
class IconCard : public brls::Box {
public:
    static constexpr float kWidth = 180;
    static constexpr float kHeight = 236;
    explicit IconCard(const mil::CatalogEntry& entry);
};

// Linha com título e cards rolando na horizontal.
brls::Box* MakeCarouselRow(const std::string& title, const std::vector<const mil::CatalogEntry*>& entries,
                           float cardWidth, float cardHeight);

// Rótulos de seção/tipo em português.
std::string SectionName(mil::ContentSection section);
std::string ContentTypeLabel(const mil::CatalogEntry& entry);

// Abre a tela de detalhes de uma entrada.
void OpenDetails(const std::string& entryId);

}  // namespace hub
