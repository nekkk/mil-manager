#pragma once

#include <functional>
#include <string>
#include <vector>

#include <borealis.hpp>

#include "mil/models.hpp"
#include "views/comic.hpp"

namespace hub {

// Etiqueta pequena inclinada ("Tradução", "Instalado"...).
SlantBox* MakeChip(const std::string& text, Role background, Role foreground);

// Botão inclinado; primary = vermelho, senão neutro. Em foco fica amarelo.
class PillButton : public SlantBox {
public:
    PillButton(const std::string& text, bool primary, std::function<void()> onClick);
    void setText(const std::string& text);
    void setPrimary(bool primary);
    void onFocusGained() override;
    void onFocusLost() override;

private:
    void repaint();
    ThemedLabel* label_;
    bool primary_ = false;
};

// Texto grande que cresce sobre uma faixa colorida ao receber o foco. Base do menu
// e das listas de jogos: uma única view por linha, sem imagem.
class BandItem : public brls::View {
public:
    struct Look {
        float height;
        float textX;
        float size;
        float focusSize;
        float bandHeight;
        float panel;      // largura, no alto, do painel em que a linha está (ver SidePanel)
        float textWidth;  // até onde o texto pode ir
        Role band;
        Role bandText;
    };
    BandItem(const std::string& text, const Look& look, std::function<void()> onClick);
    void setBadge(const std::string& badge) { badge_ = badge; }
    void setMark(bool mark) { mark_ = mark; }  // sinal de "instalado"
    void setOnFocus(std::function<void()> onFocus) { onFocus_ = std::move(onFocus); }
    void onFocusGained() override;
    void onFocusLost() override;
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    const std::string& fit(NVGcontext* vg, float maxWidth);
    std::string text_;
    std::string fitted_;
    float fittedWidth_ = -1;
    std::string badge_;
    bool mark_ = false;
    Look look_;
    std::function<void()> onFocus_;
    brls::Animatable focusAmount_ = 0.0f;
};

// Miniatura inclinada das fileiras da tela inicial.
class ThumbCard : public SlantImage {
public:
    static constexpr float kWidth = 192;
    static constexpr float kHeight = 108;
    ThumbCard(const mil::CatalogEntry& entry, std::function<void()> onFocus);
    void onFocusGained() override;
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    std::function<void()> onFocus_;
    bool installed_;
};

// Mostra a arte de uma entrada; trapaças e saves só têm ícone.
void ShowEntryArt(ArtView* art, const mil::CatalogEntry& entry);

// "Tradução  •  v1.0  •  8,2 MB"
std::string EntrySubtitle(const mil::CatalogEntry& entry);

// Rótulos de seção/tipo em português.
std::string SectionName(mil::ContentSection section);
std::string ContentTypeLabel(const mil::CatalogEntry& entry);

// Abre a tela de detalhes de uma entrada.
void OpenDetails(const std::string& entryId);

}  // namespace hub
