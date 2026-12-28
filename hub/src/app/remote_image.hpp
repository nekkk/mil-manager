#pragma once

// Imagem remota: baixa (com cache no SD), decodifica e reduz ao tamanho de
// exibição numa thread de trabalho, e só cria a textura na thread da interface.
//
// Carregamento preguiçoso (como no sphaira/hb-appstore): o pedido só entra na
// fila quando a imagem aparece na tela (ou está perto dela), na ordem em que é
// desenhada, e no máximo duas texturas são criadas por quadro. Uma lista com 150
// cards não dispara 150 downloads de uma vez.

#include <memory>
#include <string>

#include <borealis.hpp>

namespace hub {

class RemoteImage : public brls::Image {
public:
    RemoteImage();
    ~RemoteImage() override;

    // maxWidth/maxHeight: tamanho máximo em pixels da textura gerada.
    void setUrl(const std::string& url, int maxWidth, int maxHeight);

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

protected:
    // Cria a textura já decodificada (com orçamento por quadro) ou põe o pedido na
    // fila se a imagem está perto da tela. Para quem desenha a textura do seu jeito.
    void prepare(NVGcontext* vg, float x, float y, float width, float height);
    const std::string& url() const { return url_; }

private:
    std::shared_ptr<bool> alive_;
    std::string url_;
    int maxWidth_ = 0;
    int maxHeight_ = 0;
    bool requested_ = true;               // nada a pedir até setUrl
    std::shared_ptr<void> readyDecoded_;  // decodificada, esperando vez de virar textura
};

// Limpa a fila de imagens pendentes (ao trocar de tela, por exemplo).
void CancelPendingImages();

}  // namespace hub
