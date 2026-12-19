#pragma once

#include <string>

namespace mil {

// Decodifica Base64 URL-safe (sem padding). Retorna false se o texto for inválido.
bool Base64UrlDecode(std::string encodedValue, std::string& decodedOut);

}  // namespace mil
