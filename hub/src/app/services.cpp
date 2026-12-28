#include "app/services.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <cctype>
#include <chrono>
#include <cstdio>

#include <sys/statvfs.h>
#if defined(__SWITCH__)
#include <switch.h>
#endif

#include <borealis.hpp>

#include "app/diag.hpp"
#include "app/threads.hpp"
#include "mil/catalog.hpp"
#include "mil/cheats.hpp"
#include "mil/savegames.hpp"
#include "mil/compatibility.hpp"
#include "mil/config.hpp"
#include "mil/delivery_urls.hpp"
#include "mil/http.hpp"
#include "mil/installer.hpp"
#include "mil/platform.hpp"

namespace hub {

namespace {

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

long long NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

std::string FormatBytes(std::uint64_t bytes) {
    static const char* kUnits[] = {"B", "KB", "MB", "GB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 3) {
        value /= 1024.0;
        ++unit;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), unit == 0 || value >= 100 ? "%.0f %s" : "%.1f %s", value, kUnits[unit]);
    return buffer;
}

std::string FreeSpaceLabel() {
    struct statvfs info {};
    if (statvfs("sdmc:/", &info) != 0 && statvfs(".", &info) != 0) {
        return {};
    }
    return "SD  " + FormatBytes(static_cast<std::uint64_t>(info.f_bavail) * info.f_frsize) + " livres";
}

std::string NandFreeSpaceLabel() {
#if defined(__SWITCH__)
    // Memória interna (partição do usuário), onde ficam jogos e saves instalados.
    // A sessão do ns fica aberta pelo app inteiro (main.cpp); abrir e fechar a cada
    // atualização da barra concorria com outras threads que também usam o ns.
    s64 freeBytes = 0;
    const Result rc = nsGetFreeSpaceSize(NcmStorageId_BuiltInUser, &freeBytes);
    if (R_FAILED(rc) || freeBytes < 0) {
        return {};
    }
    return "NAND  " + FormatBytes(static_cast<std::uint64_t>(freeBytes)) + " livres";
#else
    return {};
#endif
}

// ======================================================================= Catálogo
CatalogStore& CatalogStore::instance() {
    static CatalogStore store;
    return store;
}

void CatalogStore::loadAsync(std::function<void(bool, const std::string&)> onDone) {
    RunHeavy([this, onDone]() {
        std::string message;
        const bool ok = loadSync(message);
        brls::sync([onDone, ok, message]() { onDone(ok, message); });
    });
}

bool CatalogStore::loadSync(std::string& message) {
    std::string note;
    diag::Step("catálogo: lendo configuração");
    config_ = mil::LoadAppConfig(note);
    mil::ConfigureHttpTls(config_.verifyTls, mil::kDefaultCaBundlePath);

    mil::HttpResponse response;
    std::string error;
    diag::Step("catálogo: baixando");
    if (!mil::HttpGetWithCache(config_.catalogUrls, mil::kCatalogCachePath, response, source_, error)) {
        message = error.empty() ? "Não foi possível carregar o catálogo." : error;
        diag::Step("catálogo: falha no download: " + message);
        return false;
    }
    diag::Step("catálogo: " + std::to_string(response.body.size()) + " bytes de " + source_);
    mil::CatalogIndex parsed;
    if (!mil::LoadCatalogFromJsonString(response.body, parsed, error)) {
        message = error;
        diag::Step("catálogo: JSON inválido: " + error);
        return false;
    }
    catalog_ = std::move(parsed);
    diag::Step("catálogo: " + std::to_string(catalog_.entries.size()) + " entradas; lendo jogos instalados");
    installed_ = mil::LoadInstalledTitles(config_, &catalog_, statusNote_);
    installedIndex_.clear();
    for (std::size_t i = 0; i < installed_.size(); ++i) {
        installedIndex_.emplace(Lower(installed_[i].titleIdHex), i);
        if (!installed_[i].baseTitleIdHex.empty()) {
            installedIndex_.emplace(Lower(installed_[i].baseTitleIdHex), i);
        }
    }
    diag::Step("jogos instalados: " + std::to_string(installed_.size()) + " (" + statusNote_ + ")");
    receipts_ = mil::LoadInstallReceipts(note);
    diag::Step("recibos: " + std::to_string(receipts_.size()));
    loaded_ = true;
    message = "ok";
    return true;
}

void CatalogStore::reloadReceipts() {
    std::string note;
    receipts_ = mil::LoadInstallReceipts(note);
}

std::vector<const mil::CatalogEntry*> CatalogStore::bySection(mil::ContentSection section) const {
    std::vector<const mil::CatalogEntry*> result;
    for (const auto& entry : catalog_.entries) {
        if (entry.section == section) {
            result.push_back(&entry);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto* a, const auto* b) { return Lower(a->name) < Lower(b->name); });
    return result;
}

std::vector<const mil::CatalogEntry*> CatalogStore::featured() const {
    std::vector<const mil::CatalogEntry*> result;
    for (const auto& entry : catalog_.entries) {
        if (entry.featured && !entry.coverUrl.empty()) {
            result.push_back(&entry);
        }
    }
    if (result.empty()) {
        for (const auto& entry : catalog_.entries) {
            if (!entry.coverUrl.empty()) {
                result.push_back(&entry);
                break;
            }
        }
    }
    return result;
}

std::vector<const mil::CatalogEntry*> CatalogStore::recent(std::size_t limit) const {
    // Mais recentes primeiro pela data de atualização (ou de entrada) publicada no
    // índice. Índices antigos sem datas mantêm a ordem do arquivo (sort estável).
    std::vector<const mil::CatalogEntry*> result;
    result.reserve(catalog_.entries.size());
    for (const auto& entry : catalog_.entries) {
        result.push_back(&entry);
    }
    const auto dateOf = [](const mil::CatalogEntry* entry) -> const std::string& {
        return entry->updatedAt.empty() ? entry->addedAt : entry->updatedAt;
    };
    std::stable_sort(result.begin(), result.end(), [&](const mil::CatalogEntry* lhs, const mil::CatalogEntry* rhs) {
        return dateOf(lhs) > dateOf(rhs);
    });
    if (result.size() > limit) {
        result.resize(limit);
    }
    return result;
}

std::vector<const mil::CatalogEntry*> CatalogStore::forInstalledGames() const {
    std::vector<const mil::CatalogEntry*> result;
    for (const auto& entry : catalog_.entries) {
        if (installedTitleFor(entry) != nullptr) {
            result.push_back(&entry);
        }
    }
    return result;
}

std::vector<const mil::CatalogEntry*> CatalogStore::search(const std::string& query) const {
    std::vector<const mil::CatalogEntry*> result;
    const std::string needle = Lower(query);
    constexpr std::size_t kMaxExtras = 60;  // trapaças/saves têm milhares de títulos
    std::size_t extras = 0;
    for (const auto* list : {&catalog_.entries, &cheatEntries_, &saveEntries_}) {
        const bool isExtra = list != &catalog_.entries;
        for (const auto& entry : *list) {
            if (isExtra && extras >= kMaxExtras) {
                break;
            }
            if (Lower(entry.name).find(needle) != std::string::npos || Lower(entry.titleId).find(needle) != std::string::npos ||
                Lower(entry.id).find(needle) != std::string::npos) {
                result.push_back(&entry);
                extras += isExtra ? 1 : 0;
            }
        }
    }
    return result;
}

const mil::InstalledTitle* CatalogStore::installedTitleFor(const mil::CatalogEntry& entry) const {
    if (entry.titleId.empty()) {
        return nullptr;
    }
    // Índice montado ao carregar (era uma busca linear com cópias de string a cada
    // card; com milhares de títulos de trapaças isso pesava no console).
    auto it = installedIndex_.find(Lower(entry.titleId));
    return it == installedIndex_.end() ? nullptr : &installed_[it->second];
}

const mil::InstallReceipt* CatalogStore::receiptFor(const mil::CatalogEntry& entry) const {
    for (const auto& receipt : receipts_) {
        if (receipt.packageId == entry.id) {
            return &receipt;
        }
    }
    return nullptr;
}

void CatalogStore::resolveBuildIdAsync(const mil::CatalogEntry& entry, std::function<void()> onDone) {
    const mil::InstalledTitle* installed = installedTitleFor(entry);
    if (!installed || !installed->buildIdHex.empty()) {
        onDone();
        return;
    }
    RunHeavy([this, onDone, title = *installed]() mutable {
        std::string note;
        mil::TryResolveInstalledTitleBuildId(title, true, note);
        diag::Step("build de " + title.titleIdHex + ": " + (title.buildIdHex.empty() ? "não detectado" : title.buildIdHex) +
                   " (" + note + ")");
        brls::sync([this, onDone, title]() {
            auto it = installedIndex_.find(Lower(title.titleIdHex));
            if (it != installedIndex_.end() && !title.buildIdHex.empty()) {
                installed_[it->second].buildIdHex = title.buildIdHex;
            }
            onDone();
        });
    });
}

bool CatalogStore::isInstalled(const mil::CatalogEntry& entry) const { return receiptFor(entry) != nullptr; }

std::string CatalogStore::resolveDownloadUrl(const mil::CatalogEntry& entry) const {
    return mil::ResolveDeliveryUrl(entry.relativePath, entry.downloadUrl, catalog_.deliveryBaseUrl, source_);
}

const mil::CatalogEntry* CatalogStore::findEntry(const std::string& id) const {
    for (const auto* list : {&catalog_.entries, &cheatEntries_, &saveEntries_}) {
        for (const auto& entry : *list) {
            if (entry.id == id) {
                return &entry;
            }
        }
    }
    return nullptr;
}

// --------------------------------------------------------- trapaças e saves
namespace {
struct ExtrasResult {
    bool ok = false;
    std::string message;
    mil::CheatsIndex cheats;
    mil::SavesIndex saves;
    std::vector<mil::CatalogEntry> cheatEntries;
    std::vector<mil::CatalogEntry> saveEntries;
    std::string cheatsSource;
    std::string savesSource;
};

bool FetchIndex(const std::string& url, const char* cachePath, std::string& body, std::string& source, std::string& error) {
    mil::HttpResponse response;
    if (!mil::HttpGetWithCache({url}, cachePath, response, source, error)) {
        return false;
    }
    body = std::move(response.body);
    return true;
}
}  // namespace

void CatalogStore::loadExtrasAsync(std::function<void(bool, const std::string&)> onDone) {
    if (extrasLoaded_) {
        onDone(true, "ok");
        return;
    }
    if (extrasLoading_) {
        return;
    }
    extrasLoading_ = true;
    const std::string catalogSource = source_;
    RunHeavy([this, onDone, catalogSource]() {
        auto result = std::make_shared<ExtrasResult>();
        std::string body;
        std::string error;
        std::string problems;
        diag::Step("trapaças: baixando índice");
        const bool cheatsFetched = FetchIndex(mil::DeriveCheatsSummaryLocation(catalogSource), mil::kCheatsSummaryCachePath, body,
                                              result->cheatsSource, error);
        diag::Step("trapaças: " + std::to_string(body.size()) + " bytes" + (cheatsFetched ? "" : " (falhou: " + error + ")"));
        if (cheatsFetched && mil::LoadCheatsIndexFromJsonString(body, result->cheats, error)) {
            diag::Step("trapaças: índice lido");
            mil::ApplyCheatPackDefaults(result->cheats, result->cheatsSource);
        } else {
            problems += "Trapaças: " + error + "\n";
        }
        error.clear();
        std::string().swap(body);  // libera os MB do índice de trapaças antes do próximo
        diag::Step("saves: baixando índice");
        const bool savesFetched =
            FetchIndex(mil::DeriveSavesIndexLocation(catalogSource), mil::kSavesIndexCachePath, body, result->savesSource, error);
        diag::Step("saves: " + std::to_string(body.size()) + " bytes" + (savesFetched ? "" : " (falhou: " + error + ")"));
        if (!savesFetched || !mil::LoadSavesIndexFromJsonString(body, result->saves, error)) {
            problems += "Saves: " + error + "\n";
        }
        result->ok = !result->cheats.titles.empty() || !result->saves.titles.empty();
        result->message = problems.empty() ? "ok" : problems;
        diag::Step("trapaças: " + std::to_string(result->cheats.titles.size()) + " títulos; saves: " +
                   std::to_string(result->saves.titles.size()));
        // Monta as entradas aqui, fora da thread da interface (são milhares).
        buildDerivedEntries(result->cheats, result->saves, result->cheatEntries, result->saveEntries);
        diag::Step("trapaças/saves: entradas montadas");
        brls::sync([this, onDone, result]() {
            // Troca na thread da interface: as telas só leem estes vetores aqui.
            cheats_ = std::move(result->cheats);
            saves_ = std::move(result->saves);
            cheatsSource_ = result->cheatsSource;
            savesSource_ = result->savesSource;
            cheatEntries_ = std::move(result->cheatEntries);
            saveEntries_ = std::move(result->saveEntries);
            extrasLoading_ = false;
            extrasLoaded_ = result->ok;
            onDone(result->ok, result->message);
        });
    });
}

void CatalogStore::buildDerivedEntries(const mil::CheatsIndex& cheats, const mil::SavesIndex& saves,
                                       std::vector<mil::CatalogEntry>& cheatEntries,
                                       std::vector<mil::CatalogEntry>& saveEntries) const {
    // Índice Title ID -> entrada do catálogo (antes: busca linear para cada título).
    std::unordered_map<std::string, const mil::CatalogEntry*> metadata;
    for (const auto& entry : catalog_.entries) {
        if (!entry.titleId.empty()) {
            metadata.emplace(Lower(entry.titleId), &entry);
        }
    }
    const auto metadataFor = [&metadata](const std::string& titleId) -> const mil::CatalogEntry* {
        auto it = metadata.find(Lower(titleId));
        return it == metadata.end() ? nullptr : it->second;
    };
    const auto fillVisuals = [&](mil::CatalogEntry& entry, const std::string& titleId, const std::string& iconUrl,
                                 const std::string& bannerUrl) {
        if (const mil::CatalogEntry* meta = metadataFor(titleId)) {
            entry.coverUrl = meta->coverUrl;
            entry.thumbnailUrl = meta->thumbnailUrl;
            entry.iconUrl = meta->iconUrl;
            entry.introPtBr = meta->introPtBr;
        }
        if (entry.coverUrl.empty()) {
            entry.coverUrl = bannerUrl;
        }
        if (entry.iconUrl.empty()) {
            entry.iconUrl = iconUrl;
        }
        if (entry.thumbnailUrl.empty()) {
            entry.thumbnailUrl = entry.iconUrl;
        }
        // Jogo instalado: o ícone e o nome vêm do próprio console (sem rede, e
        // alguns títulos de trapaças só têm o Title ID como nome no índice).
        if (const mil::InstalledTitle* installed = installedTitleFor(entry)) {
            if (!installed->localIconPath.empty()) {
                entry.iconUrl = entry.thumbnailUrl = installed->localIconPath;
            }
            if (!installed->name.empty() && (entry.name.empty() || Lower(entry.name) == Lower(entry.titleId))) {
                entry.name = installed->name;
            }
        }
    };

    cheatEntries.clear();
    cheatEntries.reserve(cheats.titles.size());
    for (const auto& title : cheats.titles) {
        mil::CatalogEntry entry;
        entry.section = mil::ContentSection::Cheats;
        entry.titleId = Lower(title.titleId);
        entry.id = "cheats-" + entry.titleId;
        entry.name = title.name.empty() ? title.titleId : title.name;
        entry.author = "Fontes públicas";
        entry.contentTypes = {"cheat"};
        // packageVersion vazio: o recibo da instalação guarda o build instalado.
        entry.summaryPtBr = "Trapaças reunidas automaticamente de fontes públicas e organizadas por build do jogo. "
                            "Elas ficam em atmosphere/contents/<Title ID>/cheats e são ativadas pelo menu do Atmosphère "
                            "(ou pelo emulador).";
        fillVisuals(entry, title.titleId, title.iconUrl, title.bannerUrl);
        cheatEntries.push_back(std::move(entry));
    }

    saveEntries.clear();
    saveEntries.reserve(saves.titles.size());
    for (const auto& title : saves.titles) {
        mil::CatalogEntry entry;
        entry.section = mil::ContentSection::SaveGames;
        entry.titleId = Lower(title.titleId);
        entry.id = "saves-" + entry.titleId;
        entry.name = title.name.empty() ? title.titleId : title.name;
        entry.contentTypes = {"save"};
        std::vector<std::string> authors;
        for (const auto& variant : title.variants) {
            const std::string& who = !variant.author.empty() ? variant.author : (variant.origins.empty() ? "" : variant.origins.front());
            if (!who.empty() && std::find(authors.begin(), authors.end(), who) == authors.end()) {
                authors.push_back(who);
            }
        }
        for (std::size_t i = 0; i < authors.size(); ++i) {
            entry.author += (i ? ", " : "") + authors[i];
        }
        entry.summaryPtBr = "Saves reunidos de repositórios públicos. Antes de aplicar, o save atual do jogo é guardado "
                            "em backup; \"Restaurar original\" devolve exatamente o que havia antes.";
        fillVisuals(entry, title.titleId, title.iconUrl, title.bannerUrl);
        saveEntries.push_back(std::move(entry));
    }
    const auto byName = [](const mil::CatalogEntry& a, const mil::CatalogEntry& b) {
        return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(), [](char x, char y) {
            return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
        });
    };
    std::sort(cheatEntries.begin(), cheatEntries.end(), byName);
    std::sort(saveEntries.begin(), saveEntries.end(), byName);
}

std::vector<const mil::CatalogEntry*> CatalogStore::extrasForInstalledGames(mil::ContentSection section) const {
    std::vector<const mil::CatalogEntry*> result;
    const auto& list = section == mil::ContentSection::Cheats ? cheatEntries_ : saveEntries_;
    for (const auto& entry : list) {
        if (installedTitleFor(entry) != nullptr) {
            result.push_back(&entry);
        }
    }
    return result;
}

const mil::CheatTitleRecord* CatalogStore::cheatTitle(const std::string& titleId) const {
    const std::string id = Lower(titleId);
    for (const auto& title : cheats_.titles) {
        if (Lower(title.titleId) == id) {
            return &title;
        }
    }
    return nullptr;
}

const mil::SaveTitleRecord* CatalogStore::saveTitle(const std::string& titleId) const {
    const std::string id = Lower(titleId);
    for (const auto& title : saves_.titles) {
        if (Lower(title.titleId) == id) {
            return &title;
        }
    }
    return nullptr;
}

std::string CatalogStore::resolveCheatBuildUrl(const mil::CheatBuildRecord& build) const {
    std::string url = mil::ResolveDeliveryUrl(build.relativePath, build.downloadUrl, cheats_.deliveryBaseUrl, cheatsSource_);
    if (url.empty()) {
        // Índice completo: o texto pode estar só na entrada de maior prioridade.
        const mil::CheatEntryRecord* best = nullptr;
        for (const auto& candidate : build.entries) {
            if (!best || candidate.priorityRank < best->priorityRank) {
                best = &candidate;
            }
        }
        if (best) {
            url = mil::ResolveDeliveryUrl(best->relativePath, best->downloadUrl, cheats_.deliveryBaseUrl, cheatsSource_);
        }
    }
    return url;
}

std::string CatalogStore::resolveSaveVariantUrl(const mil::SaveVariantRecord& variant) const {
    return mil::ResolveDeliveryUrl(variant.relativePath, variant.downloadUrl, saves_.deliveryBaseUrl, savesSource_);
}

// ======================================================================= Downloads
DownloadManager& DownloadManager::instance() {
    static DownloadManager manager;
    return manager;
}

DownloadManager::DownloadManager() {
    worker_ = std::make_unique<BigThread>([this]() { workerMain(); }, 1024 * 1024);
    diag::Step("fila de downloads iniciada");
}

DownloadManager::~DownloadManager() {
    stop_ = true;
    cancelCurrent_ = true;
    wake_.notify_all();
    if (worker_) {
        worker_.reset();  // join
    }
}

std::uint64_t DownloadManager::enqueue(JobKind kind, Job job, const std::string& detail) {
    std::uint64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& item : items_) {
            const bool active = item.state == DownloadState::Queued || item.state == DownloadState::Downloading ||
                                item.state == DownloadState::Installing;
            if (active && item.entryId == job.entry.id) {
                return item.id;  // uma operação por entrada de cada vez
            }
        }
        DownloadItem item;
        item.id = id = nextId_++;
        item.kind = kind;
        item.detail = detail;
        item.entryId = job.entry.id;
        item.name = job.entry.name;
        item.coverUrl = job.entry.coverUrl.empty() ? job.entry.thumbnailUrl : job.entry.coverUrl;
        item.uninstall = kind == JobKind::Uninstall;
        items_.push_back(item);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_all();
    notify(true);
    return id;
}

namespace {
void FillInstalled(const mil::CatalogEntry& entry, bool& has, mil::InstalledTitle& out) {
    if (const mil::InstalledTitle* installed = CatalogStore::instance().installedTitleFor(entry)) {
        has = true;
        out = *installed;
    }
}
}  // namespace

std::uint64_t DownloadManager::enqueueHubUpdate(const updater::UpdateInfo& info, bool startNow) {
    std::uint64_t id = 0;
    bool ready = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& item : items_) {
            if (item.kind == JobKind::HubUpdate && item.entryId == "mil-hub:" + std::to_string(info.build) &&
                item.state != DownloadState::Failed && item.state != DownloadState::Cancelled) {
                if (startNow && item.state == DownloadState::Pending) {
                    item.state = DownloadState::Queued;
                }
                id = item.id;
                break;
            }
        }
        if (id == 0) {
            Job job;
            job.entry.id = "mil-hub:" + std::to_string(info.build);
            job.entry.name = "Atualização do MIL Hub";
            job.update = info;
            DownloadItem item;
            item.id = id = nextId_++;
            item.kind = JobKind::HubUpdate;
            item.entryId = job.entry.id;
            item.name = job.entry.name;
            item.detail = info.version + " (build " + std::to_string(info.build) + ")";
            item.totalBytes = info.size;
            if (updater::PendingBuild() == info.build) {
                // Já baixada antes: só falta reiniciar.
                item.state = DownloadState::Done;
                item.downloadedBytes = info.size;
                item.message = "Pronta. Reinicie o MIL Hub para aplicar (ou ela será aplicada ao sair).";
                ready = true;
            } else {
                item.state = startNow ? DownloadState::Queued : DownloadState::Pending;
            }
            items_.push_back(item);
            jobs_.push_back(std::move(job));
        }
    }
    wake_.notify_all();
    notify(true);
    if (ready && startNow && hubUpdateReady_) {
        hubUpdateReady_();
    }
    return id;
}

void DownloadManager::start(std::uint64_t id) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        DownloadItem* item = find(id);
        if (!item || item->state != DownloadState::Pending) {
            return;
        }
        item->state = DownloadState::Queued;
    }
    wake_.notify_all();
    notify(true);
}

std::uint64_t DownloadManager::enqueueInstall(const mil::CatalogEntry& entry, const mil::CatalogVariant* variant) {
    Job job;
    job.entry = mil::ResolveEntryForVariant(entry, variant);  // mesmo id; arquivo/versão da variante
    job.url = CatalogStore::instance().resolveDownloadUrl(job.entry);
    FillInstalled(entry, job.hasInstalledTitle, job.installedTitle);
    return enqueue(JobKind::Package, std::move(job), variant ? "versão " + mil::VariantDisplayLabel(*variant) : std::string());
}

std::uint64_t DownloadManager::enqueueUninstall(const mil::CatalogEntry& entry) {
    Job job;
    job.entry = entry;
    return enqueue(JobKind::Uninstall, std::move(job), {});
}

std::uint64_t DownloadManager::enqueueCheat(const mil::CatalogEntry& entry, const mil::CheatBuildRecord& build) {
    Job job;
    job.entry = entry;
    job.buildId = build.buildId;
    job.url = CatalogStore::instance().resolveCheatBuildUrl(build);
    FillInstalled(entry, job.hasInstalledTitle, job.installedTitle);
    return enqueue(JobKind::CheatBuild, std::move(job), "Build " + build.buildId);
}

std::uint64_t DownloadManager::enqueueSave(const mil::CatalogEntry& entry, const mil::SaveVariantRecord& variant) {
    Job job;
    job.entry = entry;
    job.save = variant;
    if (job.save.contentHash.empty()) {
        job.save.contentHash = job.save.sha256;
    }
    job.save.downloadUrl = CatalogStore::instance().resolveSaveVariantUrl(variant);
    FillInstalled(entry, job.hasInstalledTitle, job.installedTitle);
    return enqueue(JobKind::SaveVariant, std::move(job), variant.label.empty() ? variant.id : variant.label);
}

DownloadItem* DownloadManager::find(std::uint64_t id) {
    for (auto& item : items_) {
        if (item.id == id) {
            return &item;
        }
    }
    return nullptr;
}

void DownloadManager::cancel(std::uint64_t id) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        DownloadItem* item = find(id);
        if (!item) {
            return;
        }
        if (item->state == DownloadState::Queued) {
            item->state = DownloadState::Cancelled;
            item->message = "Cancelado";
        } else if (id == currentId_) {
            cancelCurrent_ = true;
        }
    }
    notify(true);
}

void DownloadManager::clearFinished() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (std::size_t i = 0; i < items_.size();) {
            const auto state = items_[i].state;
            const bool keep = items_[i].kind == JobKind::HubUpdate && state == DownloadState::Done;  // reinício pendente
            if (!keep && (state == DownloadState::Done || state == DownloadState::Failed || state == DownloadState::Cancelled)) {
                items_.erase(items_.begin() + static_cast<long>(i));
                jobs_.erase(jobs_.begin() + static_cast<long>(i));
            } else {
                ++i;
            }
        }
    }
    notify(true);
}

std::vector<DownloadItem> DownloadManager::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return {items_.begin(), items_.end()};
}

std::size_t DownloadManager::activeCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::size_t>(std::count_if(items_.begin(), items_.end(), [](const DownloadItem& item) {
        return item.state == DownloadState::Queued || item.state == DownloadState::Downloading ||
               item.state == DownloadState::Installing;
    }));
}

bool DownloadManager::findForEntry(const std::string& entryId, DownloadItem& out) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
        if (it->entryId == entryId) {
            out = *it;
            return true;
        }
    }
    return false;
}

std::size_t DownloadManager::addListener(Listener listener) {
    std::lock_guard<std::mutex> lock(listenersMutex_);
    const std::size_t token = nextListener_++;
    listeners_.emplace_back(token, std::move(listener));
    return token;
}

void DownloadManager::removeListener(std::size_t token) {
    std::lock_guard<std::mutex> lock(listenersMutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(), [token](const auto& pair) { return pair.first == token; }),
                     listeners_.end());
}

void DownloadManager::notify(bool force) {
    const long long now = NowMs();
    if (!force && now - lastNotifyMs_.load() < 120) {
        return;
    }
    lastNotifyMs_ = now;
    brls::sync([this]() {
        std::vector<Listener> copy;
        {
            std::lock_guard<std::mutex> lock(listenersMutex_);
            for (const auto& pair : listeners_) {
                copy.push_back(pair.second);
            }
        }
        for (auto& listener : copy) {
            listener();
        }
    });
}

namespace {
struct ProgressContext {
    DownloadManager* manager;
    std::function<void(std::uint64_t, std::uint64_t)> update;
};
void OnProgress(std::uint64_t downloaded, std::uint64_t total, bool totalKnown, void* userData) {
    auto* context = static_cast<ProgressContext*>(userData);
    context->update(downloaded, totalKnown ? total : 0);
}
}  // namespace

void DownloadManager::workerMain() {
    while (!stop_) {
        Job job;
        DownloadItem item;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this]() {
                return stop_ || std::any_of(items_.begin(), items_.end(),
                                            [](const DownloadItem& i) { return i.state == DownloadState::Queued; });
            });
            if (stop_) {
                break;
            }
            for (std::size_t i = 0; i < items_.size(); ++i) {
                if (items_[i].state == DownloadState::Queued) {
                    items_[i].state = items_[i].uninstall ? DownloadState::Installing : DownloadState::Downloading;
                    item = items_[i];
                    job = jobs_[i];
                    currentId_ = item.id;
                    cancelCurrent_ = false;
                    break;
                }
            }
        }
        notify(true);

        std::string error;
        bool ok = false;
        ProgressContext context{this, [this, id = item.id](std::uint64_t done, std::uint64_t total) {
                                    {
                                        std::lock_guard<std::mutex> lock(mutex_);
                                        if (DownloadItem* current = find(id)) {
                                            current->downloadedBytes = done;
                                            current->totalBytes = total;
                                            if (total > 0 && done >= total) {
                                                current->state = DownloadState::Installing;
                                            }
                                        }
                                    }
                                    notify(false);
                                }};
        const mil::InstalledTitle* installed = job.hasInstalledTitle ? &job.installedTitle : nullptr;
        static const char* kKindNames[] = {"pacote", "remoção", "trapaça", "save", "atualização do app"};
        diag::Step(std::string("fila: início ") + kKindNames[static_cast<int>(item.kind)] + " " + job.entry.id +
                   (job.url.empty() ? std::string() : " (" + job.url.substr(0, job.url.find('/', 8)) + ")") +
                   (installed ? " [jogo instalado]" : ""));
        {
            mil::HttpCancelScope cancelScope(&cancelCurrent_);
            // Recibos lidos do cartão nesta thread (não compartilha o vetor da interface).
            std::string note;
            const auto receipts = mil::LoadInstallReceipts(note);
            mil::InstallReceipt existing;
            const bool hasExisting = mil::FindReceiptForPackage(receipts, job.entry.id, &existing);
            mil::InstallReceipt receipt;
            switch (item.kind) {
                case JobKind::HubUpdate:
                    ok = updater::Download(job.update,
                                           [&context](std::uint64_t done, std::uint64_t total) { context.update(done, total); },
                                           error);
                    break;
                case JobKind::Uninstall:
                    if (hasExisting) {
                        ok = mil::UninstallPackage(existing, error);
                    } else {
                        error = "Recibo de instalação não encontrado.";
                    }
                    break;
                case JobKind::Package: {
                    mil::CatalogEntry resolved = job.entry;
                    resolved.downloadUrl = job.url;
                    ok = mil::InstallPackage(resolved, installed, receipt, error, OnProgress, &context);
                    break;
                }
                case JobKind::CheatBuild:
                    if (job.url.empty()) {
                        error = "Nenhum arquivo de trapaça para este build.";
                        break;
                    }
                    // Um build por jogo: remove o anterior antes (mesmo comportamento do app atual).
                    if (hasExisting && !mil::UninstallPackage(existing, error)) {
                        break;
                    }
                    ok = mil::InstallCheatText(job.entry, job.buildId, job.url, installed, receipt, error, OnProgress, &context);
                    break;
                case JobKind::SaveVariant:
                    if (job.save.downloadUrl.empty()) {
                        error = "Nenhum download disponível para esta variante.";
                        break;
                    }
                    // Restaura o save original antes, para o backup seguir sendo o do jogador.
                    if (hasExisting && !mil::UninstallPackage(existing, error)) {
                        break;
                    }
                    ok = mil::InstallSaveData(job.entry, job.save, installed, receipt, error, OnProgress, &context);
                    break;
            }
        }

        diag::Step(std::string("fila: fim ") + job.entry.id + (ok ? " ok" : " erro: " + error));
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (DownloadItem* current = find(item.id)) {
                if (ok) {
                    current->state = DownloadState::Done;
                    current->message = item.kind == JobKind::HubUpdate ? "Pronta. Reinicie o MIL Hub para aplicar (ou ela será aplicada ao sair)."
                                       : item.kind == JobKind::Uninstall    ? "Removido"
                                       : item.kind == JobKind::SaveVariant ? "Save aplicado"
                                                                           : "Instalado";
                } else if (error == mil::kHttpCancelledError || cancelCurrent_) {
                    current->state = DownloadState::Cancelled;
                    current->message = "Cancelado";
                } else {
                    current->state = DownloadState::Failed;
                    current->message = error.empty() ? "Falha" : error;
                }
            }
            currentId_ = 0;
        }
        if (item.kind == JobKind::HubUpdate) {
            if (ok) {
                brls::sync([this]() {
                    if (hubUpdateReady_) {
                        hubUpdateReady_();
                    }
                });
            }
        } else {
            brls::sync([]() { CatalogStore::instance().reloadReceipts(); });
        }
        notify(true);
    }
}

}  // namespace hub
