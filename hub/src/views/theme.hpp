#pragma once

// Aparência do MIL Hub: cores da marca (as mesmas do site) em duas versões, escura
// e clara. Por padrão segue o tema do console; a lâmpada da barra inferior alterna.
//
// As cores são lidas na hora de desenhar (Role), então alternar o tema não recria
// nenhuma tela: foco, rolagem e downloads continuam onde estavam.

#include <borealis.hpp>

namespace hub {

using Role = NVGcolor (*)();

namespace theme {
// Depois de criar a janela: lê o tema do console e a escolha guardada, se houver.
void Init();
bool IsDark();
void Toggle();
}  // namespace theme

namespace palette {
// Fixas nos dois temas.
NVGcolor black();
NVGcolor white();
NVGcolor red();
NVGcolor yellow();
NVGcolor clear();
// Mudam com o tema.
NVGcolor background();     // fundo da tela
NVGcolor panel();          // painel inclinado e faixas
NVGcolor edge();           // borda do painel, contraste máximo com ele
NVGcolor surface();        // caixas sobre o painel
NVGcolor surfaceStrong();  // trilhos, botões secundários
NVGcolor text();
NVGcolor muted();
NVGcolor accent();  // destaque legível como texto: amarelo no escuro, vermelho no claro
NVGcolor ok();
NVGcolor okText();  // texto sobre ok()
NVGcolor danger();
}  // namespace palette

}  // namespace hub
