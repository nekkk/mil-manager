// Testes mínimos dos parsers usados pelo app, com amostras reais do delivery.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "mil/catalog.hpp"
#include "mil/cheats.hpp"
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

}  // namespace

int main() {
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
