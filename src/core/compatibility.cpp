#include "mil/compatibility.hpp"

#include <string>
#include <algorithm>
#include <vector>

namespace mil {

bool ContainsString(const std::vector<std::string>& values, const std::string& needle) {
    return std::find(values.begin(), values.end(), needle) != values.end();
}

void AppendUniqueString(std::vector<std::string>& values, const std::string& value) {
    if (!ContainsString(values, value)) {
        values.push_back(value);
    }
}

std::string JoinLabels(const std::vector<std::string>& labels, const std::string& separator) {
    std::string result;
    for (std::size_t index = 0; index < labels.size(); ++index) {
        if (index > 0) {
            result += separator;
        }
        result += labels[index];
    }
    return result;
}

bool EntryHasCompatibilityRules(const CatalogEntry& entry) {
    return !entry.compatibility.minGameVersion.empty() || !entry.compatibility.maxGameVersion.empty() ||
           !entry.compatibility.exactGameVersions.empty();
}

bool CompatibilityRuleHasConstraints(const CompatibilityRule& rule) {
    return !rule.minGameVersion.empty() || !rule.maxGameVersion.empty() || !rule.exactGameVersions.empty();
}

bool EntryHasVariants(const CatalogEntry& entry) {
    return !entry.variants.empty();
}

std::string CompatibilityRuleLabel(const CompatibilityRule& rule) {
    if (!rule.exactGameVersions.empty()) {
        return JoinLabels(rule.exactGameVersions, ", ");
    }
    if (!rule.minGameVersion.empty() && !rule.maxGameVersion.empty()) {
        return rule.minGameVersion + " - " + rule.maxGameVersion;
    }
    if (!rule.minGameVersion.empty()) {
        return std::string(">= ") + rule.minGameVersion;
    }
    if (!rule.maxGameVersion.empty()) {
        return std::string("<= ") + rule.maxGameVersion;
    }
    return {};
}

std::string VariantDisplayLabel(const CatalogVariant& variant) {
    if (!variant.label.empty()) {
        return variant.label;
    }
    const std::string compatibilityLabel = CompatibilityRuleLabel(variant.compatibility);
    if (!compatibilityLabel.empty()) {
        return compatibilityLabel;
    }
    if (!variant.packageVersion.empty()) {
        return variant.packageVersion;
    }
    return variant.id;
}

const CatalogVariant* FindVariantById(const CatalogEntry& entry, const std::string& variantId) {
    for (const auto& variant : entry.variants) {
        if (variant.id == variantId) {
            return &variant;
        }
    }
    return nullptr;
}

std::vector<const CatalogVariant*> CollectAllVariants(const CatalogEntry& entry) {
    std::vector<const CatalogVariant*> variants;
    for (const auto& variant : entry.variants) {
        variants.push_back(&variant);
    }
    return variants;
}

std::vector<const CatalogVariant*> FindCompatibleVariants(const CatalogEntry& entry, const InstalledTitle* installedTitle) {
    std::vector<const CatalogVariant*> variants;
    if (!installedTitle || installedTitle->displayVersion.empty()) {
        return variants;
    }
    for (const auto& variant : entry.variants) {
        if (MatchesCompatibility(variant.compatibility, installedTitle->displayVersion)) {
            variants.push_back(&variant);
        }
    }
    return variants;
}

bool EntryMatchesInstalledVersion(const CatalogEntry& entry, const InstalledTitle* installedTitle) {
    if (installedTitle == nullptr || installedTitle->displayVersion.empty()) {
        return false;
    }
    if (EntryHasVariants(entry)) {
        return !FindCompatibleVariants(entry, installedTitle).empty();
    }
    return MatchesCompatibility(entry.compatibility, installedTitle->displayVersion);
}

bool EntryHasAnyCompatibilityInformation(const CatalogEntry& entry) {
    if (EntryHasCompatibilityRules(entry)) {
        return true;
    }
    for (const auto& variant : entry.variants) {
        if (CompatibilityRuleHasConstraints(variant.compatibility)) {
            return true;
        }
    }
    return false;
}

CatalogEntry ResolveEntryForVariant(const CatalogEntry& entry, const CatalogVariant* variant) {
    CatalogEntry resolved = entry;
    if (variant == nullptr) {
        return resolved;
    }
    if (!variant->installTarget.empty()) {
        resolved.installTarget = variant->installTarget;
    }
    if (!variant->assetId.empty()) {
        resolved.assetId = variant->assetId;
    }
    if (!variant->assetType.empty()) {
        resolved.assetType = variant->assetType;
    }
    if (!variant->contentHash.empty()) {
        resolved.contentHash = variant->contentHash;
    }
    if (!variant->relativePath.empty()) {
        resolved.relativePath = variant->relativePath;
    }
    if (!variant->downloadUrl.empty()) {
        resolved.downloadUrl = variant->downloadUrl;
    }
    if (variant->size > 0) {
        resolved.size = variant->size;
    }
    if (!variant->packageVersion.empty()) {
        resolved.packageVersion = variant->packageVersion;
    }
    if (!variant->contentRevision.empty()) {
        resolved.contentRevision = variant->contentRevision;
    }
    resolved.compatibility = variant->compatibility;
    return resolved;
}

std::string VariantListSummary(const CatalogEntry& entry) {
    std::vector<std::string> labels;
    for (const auto& variant : entry.variants) {
        AppendUniqueString(labels, VariantDisplayLabel(variant));
    }
    return JoinLabels(labels, ", ");
}

}  // namespace mil
