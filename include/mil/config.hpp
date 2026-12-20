#pragma once

#include <string>

#include "mil/models.hpp"

// O MIL Hub (MIL_HUB_DATA) guarda configuração, cache e recibos na própria pasta;
// o app v1 continua em mil_manager.
#if defined(MIL_HUB_DATA)
#define MIL_DATA_ROOT "sdmc:/switch/mil_hub"
#else
#define MIL_DATA_ROOT "sdmc:/switch/mil_manager"
#endif

namespace mil {

constexpr const char* kLegacyDataRootDir = "sdmc:/switch/mil_manager";
constexpr const char* kDefaultCatalogUrl = "https://nekkk.github.io/mil-manager-delivery/index.json";
constexpr const char* kConfigRootDir = MIL_DATA_ROOT "";
constexpr const char* kSettingsPath = MIL_DATA_ROOT "/settings.ini";
constexpr const char* kReceiptsDir = MIL_DATA_ROOT "/cache/receipts";
constexpr const char* kCacheDir = MIL_DATA_ROOT "/cache";
constexpr const char* kSaveOpsDir = MIL_DATA_ROOT "/cache/save-ops";
constexpr const char* kCatalogCachePath = MIL_DATA_ROOT "/cache/index.json";
constexpr const char* kCheatsSummaryCachePath = MIL_DATA_ROOT "/cache/cheats-summary.json";
constexpr const char* kCheatsIndexCachePath = MIL_DATA_ROOT "/cache/cheats-index.json";
constexpr const char* kSavesIndexCachePath = MIL_DATA_ROOT "/cache/saves-index.json";
constexpr const char* kSwitchLocalIndexPath = MIL_DATA_ROOT "/cache/index.json";
constexpr const char* kSwitchLocalCheatsSummaryPath = MIL_DATA_ROOT "/cache/cheats-summary.json";
constexpr const char* kSwitchLocalCheatsIndexPath = MIL_DATA_ROOT "/cache/cheats-index.json";
constexpr const char* kSwitchLocalSavesIndexPath = MIL_DATA_ROOT "/cache/saves-index.json";
constexpr const char* kInstalledTitlesCachePath = MIL_DATA_ROOT "/cache/installed-titles-cache.json";

AppConfig LoadAppConfig(std::string& note);
bool SaveAppConfig(const AppConfig& config, std::string& error);
const char* LanguageModeLabel(LanguageMode mode);
const char* ThemeModeLabel(ThemeMode mode);
const char* InstalledTitleScanModeLabel(InstalledTitleScanMode mode);

}  // namespace mil
