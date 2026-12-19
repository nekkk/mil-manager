// Testes mínimos dos parsers usados pelo app, com amostras reais do delivery.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "mil/catalog.hpp"
#include "mil/cheats.hpp"
#include "mil/compatibility.hpp"
#include "mil/config.hpp"
#include "mil/delivery_urls.hpp"
#include "mil/lru_cache.hpp"
#include "mil/savegames.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

std::string Fixture(const char* name) {
    std::ifstream input(std::string(MIL_FIXTURES_DIR) + "/" + name, std::ios::binary);
    std::stringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

void TestCatalog() {
    mil::CatalogIndex catalog;
    std::string error;
    CHECK(mil::LoadCatalogFromJsonString(Fixture("index.json"), catalog, error));
    CHECK(error.empty());
    CHECK(catalog.catalogName == "MIL Traducoes");
    CHECK(catalog.entries.size() == 4);
    CHECK(!catalog.deliveryBaseUrl.empty());
    bool found = false;
    for (const auto& entry : catalog.entries) {
        if (entry.id == "112-operator-ptbr") {
            found = true;
            CHECK(entry.titleId == "0100d82015774000");  // o parser normaliza para minúsculas
            CHECK(!entry.name.empty());
            CHECK(entry.size == 1601234567ULL);
            CHECK(entry.addedAt == "2026-04-03");
            CHECK(entry.updatedAt == "2026-12-19");
        } else {
            CHECK(entry.addedAt.empty());  // índices antigos não trazem datas
        }
    }
    CHECK(found);
}

void TestCatalogRejectsGarbage() {
    mil::CatalogIndex catalog;
    std::string error;
    CHECK(!mil::LoadCatalogFromJsonString("{not json", catalog, error));
    CHECK(!error.empty());
}

void TestCheats() {
    mil::CheatsIndex index;
    std::string error;
    CHECK(mil::LoadCheatsIndexFromJsonString(Fixture("cheats-index.json"), index, error));
    CHECK(index.titles.size() == 3);
    CHECK(!index.titles.empty() && index.titles[0].titleId == "0100000000010000");

    mil::CheatsIndex summary;
    CHECK(mil::LoadCheatsIndexFromJsonString(Fixture("cheats-summary.json"), summary, error));
    CHECK(!summary.cheatsPackRelativePath.empty());
}

void TestSaves() {
    mil::SavesIndex index;
    std::string error;
    CHECK(mil::LoadSavesIndexFromJsonString(Fixture("saves-index.json"), index, error));
    CHECK(index.titles.size() == 3);
    CHECK(!index.titles.empty() && !index.titles[0].variants.empty());
}

void TestLruCache() {
    mil::LruCache<std::string> cache(10);
    cache.Put("a", "A", 4);
    cache.Put("b", "B", 4);
    CHECK(cache.Find("a") != nullptr);  // "a" passa a ser o mais recente
    cache.Put("c", "C", 4);             // estoura: descarta "b"
    CHECK(cache.Find("b") == nullptr);
    CHECK(cache.Find("a") != nullptr && *cache.Find("a") == "A");
    CHECK(cache.UsedBytes() == 8);
    const std::string* big = cache.Put("grande", "G", 50);  // maior que o limite: fica sozinho
    CHECK(big != nullptr && *big == "G");
    CHECK(cache.Size() == 1);
    cache.Put("grande", "G2", 2);  // substituir atualiza bytes
    CHECK(cache.UsedBytes() == 2);
    cache.Erase("grande");
    CHECK(cache.Size() == 0 && cache.UsedBytes() == 0);
}

void TestDeliveryUrls() {
    const std::string base = "https://nekkk.github.io/mil-manager-delivery/";
    CHECK(mil::JoinBaseUrlAndRelativePath(base, "packs/a.zip") == base + "packs/a.zip");
    CHECK(mil::JoinBaseUrlAndRelativePath("https://x/y", "a.zip") == "https://x/y/a.zip");
    CHECK(mil::JoinBaseUrlAndRelativePath(base, "https://outro/b.zip") == "https://outro/b.zip");
    CHECK(mil::BaseUrlForDocumentLocation(base + "index.json") == base);
    CHECK(mil::BaseUrlForDocumentLocation("sdmc:/switch/x/index.json").empty());
    CHECK(mil::DeriveCheatsIndexLocation(base + "index.json") == base + "cheats-index.json");
    CHECK(mil::DeriveSavesIndexLocation(base + "index.json") == base + "saves-index.json");
    CHECK(mil::DeriveCheatsIndexLocation(mil::kCatalogCachePath) == mil::kCheatsIndexCachePath);
    CHECK(mil::DeriveCheatsPackLocation(base + "cheats-index.json") == base + "cheats-pack.zip");
    // URL explícita tem prioridade; caminho relativo usa a base do delivery e, sem ela, a do documento.
    CHECK(mil::ResolveDeliveryUrl("p.zip", "https://direto/x.zip", base, "") == "https://direto/x.zip");
    CHECK(mil::ResolveDeliveryUrl("p.zip", "", base, "") == base + "p.zip");
    CHECK(mil::ResolveDeliveryUrl("p.zip", "", "", base + "index.json") == base + "p.zip");
    CHECK(mil::ResolveDeliveryUrl("", "", base, "").empty());
    // obf:v1 inválido não pode virar URL.
    CHECK(mil::DecodeObfuscatedDownloadUrl("obf:v1:@@@").empty());
    CHECK(mil::DecodeObfuscatedDownloadUrl("https://plain/x").rfind("https://plain/x", 0) == 0);
}

void TestObfuscatedUrlFromRealCatalog() {
    mil::CatalogIndex catalog;
    std::string error;
    CHECK(mil::LoadCatalogFromJsonString(Fixture("index.json"), catalog, error));
    for (const auto& entry : catalog.entries) {
        if (entry.downloadUrl.rfind("obf:v1:", 0) == 0) {
            const std::string decoded = mil::DecodeObfuscatedDownloadUrl(entry.downloadUrl);
            CHECK(decoded.rfind("https://", 0) == 0 || decoded.rfind("http://", 0) == 0);
        }
    }
}

void TestCompatibility() {
    mil::CatalogEntry entry;
    entry.id = "jogo";
    CHECK(!mil::EntryHasAnyCompatibilityInformation(entry));
    mil::CatalogVariant v1;
    v1.id = "v1";
    v1.compatibility.exactGameVersions = {"1.0.0"};
    v1.relativePath = "packs/v1.zip";
    mil::CatalogVariant v2;
    v2.id = "v2";
    v2.label = "Versão 2";
    v2.compatibility.minGameVersion = "2.0.0";
    entry.variants = {v1, v2};
    CHECK(mil::EntryHasVariants(entry));
    CHECK(mil::EntryHasAnyCompatibilityInformation(entry));
    CHECK(mil::VariantDisplayLabel(v1) == "1.0.0");
    CHECK(mil::VariantDisplayLabel(v2) == "Versão 2");
    CHECK(mil::CompatibilityRuleLabel(v2.compatibility) == ">= 2.0.0");
    CHECK(mil::FindVariantById(entry, "v2") != nullptr && mil::FindVariantById(entry, "x") == nullptr);

    mil::InstalledTitle installed;
    installed.displayVersion = "1.0.0";
    const auto compatible = mil::FindCompatibleVariants(entry, &installed);
    CHECK(compatible.size() == 1 && compatible[0]->id == "v1");
    CHECK(mil::EntryMatchesInstalledVersion(entry, &installed));
    installed.displayVersion = "";
    CHECK(!mil::EntryMatchesInstalledVersion(entry, &installed));
    CHECK(!mil::EntryMatchesInstalledVersion(entry, nullptr));

    const mil::CatalogEntry resolved = mil::ResolveEntryForVariant(entry, &v1);
    CHECK(resolved.relativePath == "packs/v1.zip");
    CHECK(mil::VariantListSummary(entry) == "1.0.0, Versão 2");
}

}  // namespace

int main() {
    TestDeliveryUrls();
    TestObfuscatedUrlFromRealCatalog();
    TestCompatibility();
    TestLruCache();
    TestCatalog();
    TestCatalogRejectsGarbage();
    TestCheats();
    TestSaves();
    if (g_failures == 0) {
        std::puts("core_tests: ok");
        return 0;
    }
    std::fprintf(stderr, "core_tests: %d falha(s)\n", g_failures);
    return 1;
}
