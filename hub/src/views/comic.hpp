#pragma once

// Desenho "Menu de jogo" do MIL Hub: faixas inclinadas, retícula de quadrinhos e a
// lâmpada da M.I.L. Tudo em vetor (NanoVG), sem texturas: a única imagem criada
// aqui é um azulejo de 16x16 para a retícula.

#include <functional>
#include <string>

#include <borealis.hpp>

#include "app/remote_image.hpp"
#include "views/theme.hpp"

namespace hub {

constexpr float kSlant = 0.1584f;  // tangente de 9°, a mesma inclinação do site
constexpr float kBarHeight = 60;
constexpr float kPageHeight = 720 - kBarHeight;

namespace comic {
int TitleFont();
std::string Upper(const std::string& text);  // maiúsculas com acentos do português
// Corta em palavra inteira e põe reticências (por caracteres, não bytes).
std::string Shorten(const std::string& text, std::size_t maxChars);
void SlantPath(NVGcontext* vg, float x, float y, float width, float height);
void FillSlant(NVGcontext* vg, float x, float y, float width, float height, NVGcolor color);
NVGpaint Halftone(NVGcontext* vg, NVGcolor color);
// level: 0 apagada, 1 cheia de luz.
void Lamp(NVGcontext* vg, float x, float y, float height, float level, float alpha = 1);
}  // namespace comic

// Rótulo que acompanha o tema: a cor é uma função, lida a cada quadro.
class ThemedLabel : public brls::Label {
public:
    explicit ThemedLabel(Role color) : color_(color) {}
    void setRole(Role color) { color_ = color; }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    Role color_;
};

// Título em Anton, maiúsculo e inclinado.
class TitleLabel : public ThemedLabel {
public:
    TitleLabel(const std::string& text, float size, Role color);
    void setTitle(const std::string& text) { setText(comic::Upper(text)); }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
};

ThemedLabel* MakeLabel(const std::string& text, float size, Role color, bool wrap = false);
TitleLabel* MakeTitle(const std::string& text, float size, Role color, bool wrap = false);

// Caixa com fundo inclinado. Focável, ganha contorno grosso na cor de destaque.
class SlantBox : public brls::Box {
public:
    SlantBox(brls::Axis axis, Role background);
    void setBackground(Role background) { background_ = background; }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    Role background_;
};

// Painel que ocupa um lado da tela, com a borda inclinada.
class SidePanel : public brls::View {
public:
    // top: largura no alto da página. halftone: painel vermelho com retícula.
    SidePanel(float top, bool halftone);
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    bool halftone_;
};

class LampView : public brls::View {
public:
    explicit LampView(float height);
    void setLevel(float level) { target_ = level; }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    float target_ = 1;
    float level_ = 1;
};

// Lâmpada do topo das telas: enche de luz com os downloads. Tocar nela troca o tema.
class StatusLamp : public brls::Box {
public:
    explicit StatusLamp(float height);
    ~StatusLamp() override;

private:
    void refresh();
    LampView* lamp_ = nullptr;
    std::size_t listener_ = 0;
};

// Imagem recortada em paralelogramo.
class SlantImage : public RemoteImage {
public:
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
};

// Arte grande do lado direito, presa à borda inclinada do painel. Uma textura só:
// a anterior é liberada quando a próxima chega. Espera o foco parar antes de pedir.
class ArtView : public RemoteImage {
public:
    ArtView(float left, float width);
    // preview: capa leve; full: capa grande, pedida se o foco ficar parado.
    // icon: a capa leve é um ícone quadrado, mostrado inteiro sobre a retícula vermelha.
    void show(const std::string& preview, const std::string& full, bool icon);
    void innerSetImage(int texture) override;
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    std::string preview_;
    std::string full_;
    std::string loaded_;  // endereço da textura que está na tela
    bool icon_ = false;
    bool shownIsIcon_ = false;
    bool stale_ = false;
    int step_ = 2;  // 0: falta a capa leve; 1: falta a grande; 2: nada a pedir
    brls::Time changedAt_ = 0;
    brls::Time loadedAt_ = 0;
};

// Barra inferior: espaço livre, rede, bateria, relógio e dicas dos botões.
class HubBottomBar : public brls::Box {
public:
    HubBottomBar();
    ~HubBottomBar() override;
    void refreshStorage();
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    ThemedLabel* sd_ = nullptr;
    ThemedLabel* nand_ = nullptr;
    std::size_t listener_ = 0;
    std::size_t activeCount_ = 0;
};

}  // namespace hub
