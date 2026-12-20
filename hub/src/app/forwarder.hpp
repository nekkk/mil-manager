#pragma once
// Orquestração do instalador embutido do atalho (forwarder) do MIL Hub.

#include <cstdint>
#include <functional>
#include <string>

#include "app/forwarder_backend.hpp"

namespace hub::forwarder {

struct Status {
    bool backendPresent = false;
    bool installed = false;          // já existe um título com o Title ID do forwarder
    int installedVersion = 0;        // versão gravada no display_version do NACP do forwarder
    int bundledVersion = 0;          // forwarderVersion do forwarder.json embutido
    std::string nroPath;             // caminho esperado pelo forwarder (ex.: sdmc:/switch/mil_hub/mil_hub.nro)
    std::string unavailableReason;
};

Status Query();                                    // rápido; pode rodar na thread da interface
void InstallAsync(std::function<void(const BackendResult&)> done,
                  Progress progress = {});         // usa RunHeavy; done volta via brls::sync
void UninstallAsync(std::function<void(const BackendResult&)> done);

// Operações síncronas (chamadas dentro de RunHeavy e pelos testes automatizados de host).
BackendResult InstallSync(const Progress& progress = {});
BackendResult UninstallSync();

}  // namespace hub::forwarder
