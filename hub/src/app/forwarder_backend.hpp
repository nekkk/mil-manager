#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace hub::forwarder {

struct BackendResult {
    bool ok = false;
    std::string message;  // texto para o usuário, em pt-BR
};

using Progress = std::function<void(std::uint64_t done, std::uint64_t total)>;

class Backend {
public:
    virtual ~Backend() = default;
    // Nome mostrado nos logs.
    virtual const char* name() const = 0;
    // Pode instalar neste console agora? (ex.: pré-requisitos do seu método)
    // Se não puder, preencha `reason` com a explicação para o usuário.
    virtual bool available(std::string& reason) = 0;
    // Instala o NSP já copiado e conferido em `nspPath`.
    virtual BackendResult install(const std::string& nspPath, const Progress& progress) = 0;
};

// Retorna nullptr quando o build não tem backend.
Backend* GetBackend();

}  // namespace hub::forwarder
