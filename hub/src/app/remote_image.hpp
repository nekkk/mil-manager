#pragma once

// Imagem remota: baixa (com cache no SD), decodifica e reduz ao tamanho de
// exibição numa thread de trabalho, e só cria a textura na thread da interface.
// Assim a rolagem não engasga decodificando capas grandes.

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

private:
    std::shared_ptr<bool> alive_;
    std::string url_;
};

// Limpa a fila de imagens pendentes (ao trocar de tela, por exemplo).
void CancelPendingImages();

}  // namespace hub
