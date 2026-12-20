#pragma once

// Compatibilidade de versões e variantes de pacotes do catálogo.
// Funções puras: não dependem do estado da interface e têm testes no PC.

#include <string>
#include <vector>

#include "mil/models.hpp"

namespace mil {

bool ContainsString(const std::vector<std::string>& values, const std::string& needle);
void AppendUniqueString(std::vector<std::string>& values, const std::string& value);
std::string JoinLabels(const std::vector<std::string>& labels, const std::string& separator);
bool EntryHasCompatibilityRules(const CatalogEntry& entry);
bool CompatibilityRuleHasConstraints(const CompatibilityRule& rule);
bool EntryHasVariants(const CatalogEntry& entry);
std::string CompatibilityRuleLabel(const CompatibilityRule& rule);
std::string VariantDisplayLabel(const CatalogVariant& variant);
const CatalogVariant* FindVariantById(const CatalogEntry& entry, const std::string& variantId);
std::vector<const CatalogVariant*> CollectAllVariants(const CatalogEntry& entry);
std::vector<const CatalogVariant*> FindCompatibleVariants(const CatalogEntry& entry, const InstalledTitle* installedTitle);
bool EntryMatchesInstalledVersion(const CatalogEntry& entry, const InstalledTitle* installedTitle);
bool EntryHasAnyCompatibilityInformation(const CatalogEntry& entry);
CatalogEntry ResolveEntryForVariant(const CatalogEntry& entry, const CatalogVariant* variant);
std::string VariantListSummary(const CatalogEntry& entry);

}  // namespace mil
