// Mede o tempo dos parsers atuais com os índices publicados.
//   parse_benchmark <pasta com index.json, cheats-index.json, cheats-summary.json, saves-index.json>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "mil/catalog.hpp"
#include "mil/cheats.hpp"
#include "mil/savegames.hpp"

template <typename Fn>
void Measure(const char* label, const std::string& json, Fn&& fn) {
    const auto start = std::chrono::steady_clock::now();
    const bool ok = fn(json);
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::printf("%-22s %8.1f KB  %8.1f ms  %s\n", label, json.size() / 1024.0, ms, ok ? "ok" : "ERRO");
}

std::string Read(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    std::stringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    std::string error;
    Measure("index.json", Read(dir + "/index.json"), [&](const std::string& j) {
        mil::CatalogIndex c;
        return mil::LoadCatalogFromJsonString(j, c, error);
    });
    Measure("cheats-summary.json", Read(dir + "/cheats-summary.json"), [&](const std::string& j) {
        mil::CheatsIndex c;
        return mil::LoadCheatsIndexFromJsonString(j, c, error);
    });
    Measure("cheats-index.json", Read(dir + "/cheats-index.json"), [&](const std::string& j) {
        mil::CheatsIndex c;
        return mil::LoadCheatsIndexFromJsonString(j, c, error);
    });
    Measure("saves-index.json", Read(dir + "/saves-index.json"), [&](const std::string& j) {
        mil::SavesIndex c;
        return mil::LoadSavesIndexFromJsonString(j, c, error);
    });
    return 0;
}
