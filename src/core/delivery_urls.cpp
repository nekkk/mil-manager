#include "mil/delivery_urls.hpp"

#include <string>
#include "mil/config.hpp"
#include "mil/encoding.hpp"

namespace mil {

std::string BaseUrlForDocumentLocation(const std::string& source) {
    if (source.rfind("http://", 0) != 0 && source.rfind("https://", 0) != 0) {
        return {};
    }
    const std::size_t slash = source.find_last_of('/');
    if (slash == std::string::npos) {
        return {};
    }
    return source.substr(0, slash + 1);
}

std::string JoinBaseUrlAndRelativePath(const std::string& baseUrl, const std::string& relativePath) {
    if (baseUrl.empty() || relativePath.empty()) {
        return {};
    }
    if (relativePath.rfind("http://", 0) == 0 || relativePath.rfind("https://", 0) == 0) {
        return relativePath;
    }
    if (baseUrl.back() == '/') {
        return baseUrl + relativePath;
    }
    return baseUrl + "/" + relativePath;
}

std::string DecodeObfuscatedDownloadUrl(const std::string& explicitUrl) {
    static constexpr const char* kPrefix = "obf:v1:";
    static constexpr const char* kMask = "mil-manager-package-url-mask-v1";
    if (explicitUrl.rfind(kPrefix, 0) != 0) {
        return explicitUrl;
    }

    std::string decoded;
    if (!Base64UrlDecode(explicitUrl.substr(std::char_traits<char>::length(kPrefix)), decoded) || decoded.empty()) {
        return {};
    }

    const std::size_t maskLength = std::char_traits<char>::length(kMask);
    for (std::size_t index = 0; index < decoded.size(); ++index) {
        decoded[index] = static_cast<char>(static_cast<unsigned char>(decoded[index]) ^
                                           static_cast<unsigned char>(kMask[index % maskLength]));
    }

    if (decoded.rfind("http://", 0) == 0 || decoded.rfind("https://", 0) == 0) {
        return decoded;
    }
    return {};
}

std::string ResolveDeliveryUrl(const std::string& relativePath,
                               const std::string& explicitUrl,
                               const std::string& deliveryBaseUrl,
                               const std::string& sourceDocument) {
    if (!explicitUrl.empty()) {
        return DecodeObfuscatedDownloadUrl(explicitUrl);
    }
    if (!relativePath.empty()) {
        if (const std::string fromDeliveryBase = JoinBaseUrlAndRelativePath(deliveryBaseUrl, relativePath);
            !fromDeliveryBase.empty()) {
            return fromDeliveryBase;
        }
        if (const std::string fromSource = JoinBaseUrlAndRelativePath(BaseUrlForDocumentLocation(sourceDocument), relativePath);
            !fromSource.empty()) {
            return fromSource;
        }
    }
    return {};
}

std::string DeriveCheatsIndexLocation(const std::string& catalogSource) {
    if (catalogSource.empty()) {
        return {};
    }
    if (catalogSource == kSwitchLocalIndexPath) {
        return kSwitchLocalCheatsIndexPath;
    }
    if (catalogSource == kCatalogCachePath) {
        return kCheatsIndexCachePath;
    }
    if ((catalogSource.rfind("http://", 0) == 0 || catalogSource.rfind("https://", 0) == 0) &&
        catalogSource.size() >= 10 &&
        catalogSource.substr(catalogSource.size() - 10) == "index.json") {
        return catalogSource.substr(0, catalogSource.size() - 10) + "cheats-index.json";
    }
    return {};
}

std::string DeriveCheatsSummaryLocation(const std::string& catalogSource) {
    if (catalogSource.empty()) {
        return {};
    }
    if (catalogSource == kSwitchLocalIndexPath) {
        return kSwitchLocalCheatsSummaryPath;
    }
    if (catalogSource == kCatalogCachePath) {
        return kCheatsSummaryCachePath;
    }
    if ((catalogSource.rfind("http://", 0) == 0 || catalogSource.rfind("https://", 0) == 0) &&
        catalogSource.size() >= 10 &&
        catalogSource.substr(catalogSource.size() - 10) == "index.json") {
        return catalogSource.substr(0, catalogSource.size() - 10) + "cheats-summary.json";
    }
    return {};
}

std::string DeriveCheatsPackLocation(const std::string& cheatsIndexSource) {
    if (cheatsIndexSource.empty()) {
        return {};
    }
    if (cheatsIndexSource == kSwitchLocalCheatsIndexPath || cheatsIndexSource == kCheatsIndexCachePath) {
        return {};
    }
    if ((cheatsIndexSource.rfind("http://", 0) == 0 || cheatsIndexSource.rfind("https://", 0) == 0) &&
        cheatsIndexSource.size() >= 17 &&
        cheatsIndexSource.substr(cheatsIndexSource.size() - 17) == "cheats-index.json") {
        return cheatsIndexSource.substr(0, cheatsIndexSource.size() - 17) + "cheats-pack.zip";
    }
    return {};
}

std::string DeriveSavesIndexLocation(const std::string& catalogSource) {
    if (catalogSource.empty()) {
        return {};
    }
    if (catalogSource == kSwitchLocalIndexPath) {
        return kSwitchLocalSavesIndexPath;
    }
    if (catalogSource == kCatalogCachePath) {
        return kSavesIndexCachePath;
    }
    if ((catalogSource.rfind("http://", 0) == 0 || catalogSource.rfind("https://", 0) == 0) &&
        catalogSource.size() >= 10 &&
        catalogSource.substr(catalogSource.size() - 10) == "index.json") {
        return catalogSource.substr(0, catalogSource.size() - 10) + "saves-index.json";
    }
    return {};
}

std::string ResolveThumbPackUrl(const CatalogIndex& catalog, const std::string& catalogSource) {
    return ResolveDeliveryUrl(catalog.thumbPackRelativePath,
                              catalog.thumbPackUrl,
                              catalog.deliveryBaseUrl,
                              catalogSource);
}

std::string ResolveCheatsPackUrl(const CheatsIndex& index, const std::string& cheatsIndexSource) {
    return ResolveDeliveryUrl(index.cheatsPackRelativePath,
                              index.cheatsPackUrl,
                              index.deliveryBaseUrl,
                              cheatsIndexSource);
}

std::string DeriveThumbManifestLocation(const CatalogIndex& catalog) {
    if (!catalog.thumbPackUrl.empty()) {
        const std::string suffix = "thumbs-pack.zip";
        if (catalog.thumbPackUrl.size() >= suffix.size() &&
            catalog.thumbPackUrl.substr(catalog.thumbPackUrl.size() - suffix.size()) == suffix) {
            return catalog.thumbPackUrl.substr(0, catalog.thumbPackUrl.size() - suffix.size()) + "thumbs-manifest.json";
        }
    }
    return {};
}

std::string DeriveCheatsManifestLocation(const CheatsIndex& index) {
    if (!index.cheatsPackUrl.empty()) {
        const std::string suffix = "cheats-pack.zip";
        if (index.cheatsPackUrl.size() >= suffix.size() &&
            index.cheatsPackUrl.substr(index.cheatsPackUrl.size() - suffix.size()) == suffix) {
            return index.cheatsPackUrl.substr(0, index.cheatsPackUrl.size() - suffix.size()) + "cheats-manifest.json";
        }
    }
    return {};
}

void ApplyCheatPackDefaults(CheatsIndex& index, const std::string& cheatsIndexSource) {
    if (index.cheatsPackRevision.empty()) {
        index.cheatsPackRevision = !index.catalogRevision.empty() ? index.catalogRevision : index.generatedAt;
    }
    if (index.cheatsPackUrl.empty()) {
        index.cheatsPackUrl = DeriveCheatsPackLocation(cheatsIndexSource);
    }
}

}  // namespace mil
