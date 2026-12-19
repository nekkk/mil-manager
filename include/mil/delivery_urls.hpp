#pragma once

// Resolução de URLs do delivery e locais derivados (índices, pacotes, manifestos).
// Funções puras: não dependem do estado da interface e têm testes no PC.

#include <string>
#include <vector>

#include "mil/models.hpp"

namespace mil {

std::string BaseUrlForDocumentLocation(const std::string& source);
std::string JoinBaseUrlAndRelativePath(const std::string& baseUrl, const std::string& relativePath);
std::string DecodeObfuscatedDownloadUrl(const std::string& explicitUrl);
std::string ResolveDeliveryUrl(const std::string& relativePath, const std::string& explicitUrl, const std::string& deliveryBaseUrl, const std::string& sourceDocument);
std::string DeriveCheatsIndexLocation(const std::string& catalogSource);
std::string DeriveCheatsSummaryLocation(const std::string& catalogSource);
std::string DeriveCheatsPackLocation(const std::string& cheatsIndexSource);
std::string DeriveSavesIndexLocation(const std::string& catalogSource);
std::string ResolveThumbPackUrl(const CatalogIndex& catalog, const std::string& catalogSource);
std::string ResolveCheatsPackUrl(const CheatsIndex& index, const std::string& cheatsIndexSource);
std::string DeriveThumbManifestLocation(const CatalogIndex& catalog);
std::string DeriveCheatsManifestLocation(const CheatsIndex& index);
void ApplyCheatPackDefaults(CheatsIndex& index, const std::string& cheatsIndexSource);

}  // namespace mil
