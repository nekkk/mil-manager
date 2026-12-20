#pragma once
// Diagnóstico do MIL Hub: registro de etapas em sdmc:/switch/mil_hub/hub.log e,
// se o app terminar por exceção não tratada, o motivo em crash.log.
// Objetivo: transformar "o app fechou" em uma linha que diga onde e por quê.

#include <string>

namespace hub::diag {

// Abre o log (sobrescreve o da execução anterior) e instala o handler de término.
void Start();
// Registra uma etapa (thread-safe, grava e descarrega na hora).
void Step(const std::string& message);

}  // namespace hub::diag
