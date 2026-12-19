#include "app/services.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>

#include <sys/statvfs.h>

#include <borealis.hpp>

#include "mil/catalog.hpp"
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
    return "SD: " + FormatBytes(static_cast<std::uint64_t>(info.f_bavail) * info.f_frsize);
}

// ======================================================================= Catálogo
CatalogStore& CatalogStore::instance() {
    static CatalogStore store;
    return store;
}

void CatalogStore::loadAsync(std::function<void(bool, const std::string&)> onDone) {
    brls::async([this, onDone]() {
        std::string message;
        const bool ok = loadSync(message);
        brls::sync([onDone, ok, message]() { onDone(ok, message); });
    });
}

bool CatalogStore::loadSync(std::string& message) {
    std::string note;
    config_ = mil::LoadAppConfig(note);
    mil::ConfigureHttpTls(config_.verifyTls, mil::kDefaultCaBundlePath);

    mil::HttpResponse response;
    std::string error;
    if (!mil::HttpGetWithCache(config_.catalogUrls, mil::kCatalogCachePath, response, source_, error)) {
        message = error.empty() ? "Não foi possível carregar o catálogo." : error;
        return false;
    }
    mil::CatalogIndex parsed;
    if (!mil::LoadCatalogFromJsonString(response.body, parsed, error)) {
        message = error;
        return false;
    }
    catalog_ = std::move(parsed);
    installed_ = mil::LoadInstalledTitles(config_, &catalog_, statusNote_);
    receipts_ = mil::LoadInstallReceipts(note);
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
    for (const auto& entry : catalog_.entries) {
        if (Lower(entry.name).find(needle) != std::string::npos || Lower(entry.titleId).find(needle) != std::string::npos ||
            Lower(entry.id).find(needle) != std::string::npos) {
            result.push_back(&entry);
        }
    }
    return result;
}

const mil::InstalledTitle* CatalogStore::installedTitleFor(const mil::CatalogEntry& entry) const {
    if (entry.titleId.empty()) {
        return nullptr;
    }
    const std::string id = Lower(entry.titleId);
    for (const auto& title : installed_) {
        if (Lower(title.titleIdHex) == id || Lower(title.baseTitleIdHex) == id) {
            return &title;
        }
    }
    return nullptr;
}

const mil::InstallReceipt* CatalogStore::receiptFor(const mil::CatalogEntry& entry) const {
    for (const auto& receipt : receipts_) {
        if (receipt.packageId == entry.id) {
            return &receipt;
        }
    }
    return nullptr;
}

bool CatalogStore::isInstalled(const mil::CatalogEntry& entry) const { return receiptFor(entry) != nullptr; }

std::string CatalogStore::resolveDownloadUrl(const mil::CatalogEntry& entry) const {
    return mil::ResolveDeliveryUrl(entry.relativePath, entry.downloadUrl, catalog_.deliveryBaseUrl, source_);
}

// ======================================================================= Downloads
DownloadManager& DownloadManager::instance() {
    static DownloadManager manager;
    return manager;
}

DownloadManager::DownloadManager() : worker_([this]() { workerMain(); }) {}

DownloadManager::~DownloadManager() {
    stop_ = true;
    cancelCurrent_ = true;
    wake_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

std::uint64_t DownloadManager::enqueue(const mil::CatalogEntry& entry, bool uninstall) {
    std::uint64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& item : items_) {
            const bool active = item.state == DownloadState::Queued || item.state == DownloadState::Downloading ||
                                item.state == DownloadState::Installing;
            if (active && item.entryId == entry.id) {
                return item.id;  // já na fila
            }
        }
        DownloadItem item;
        item.id = id = nextId_++;
        item.entryId = entry.id;
        item.name = entry.name;
        item.coverUrl = entry.coverUrl.empty() ? entry.thumbnailUrl : entry.coverUrl;
        item.uninstall = uninstall;
        items_.push_back(item);
        entries_.push_back(entry);
    }
    wake_.notify_all();
    notify(true);
    return id;
}

std::uint64_t DownloadManager::enqueueInstall(const mil::CatalogEntry& entry) { return enqueue(entry, false); }
std::uint64_t DownloadManager::enqueueUninstall(const mil::CatalogEntry& entry) { return enqueue(entry, true); }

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
            if (state == DownloadState::Done || state == DownloadState::Failed || state == DownloadState::Cancelled) {
                items_.erase(items_.begin() + static_cast<long>(i));
                entries_.erase(entries_.begin() + static_cast<long>(i));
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
        mil::CatalogEntry entry;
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
                    entry = entries_[i];
                    currentId_ = item.id;
                    cancelCurrent_ = false;
                    break;
                }
            }
        }
        notify(true);

        CatalogStore& store = CatalogStore::instance();
        std::string error;
        bool ok = false;
        {
            mil::HttpCancelScope cancelScope(&cancelCurrent_);
            if (item.uninstall) {
                // Lê os recibos do cartão nesta thread (não compartilha o vetor da interface).
                std::string note;
                const auto receipts = mil::LoadInstallReceipts(note);
                mil::InstallReceipt receipt;
                if (mil::FindReceiptForPackage(receipts, entry.id, &receipt)) {
                    ok = mil::UninstallPackage(receipt, error);
                } else {
                    error = "Recibo de instalação não encontrado.";
                }
            } else {
                mil::CatalogEntry resolved = entry;
                resolved.downloadUrl = store.resolveDownloadUrl(entry);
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
                mil::InstallReceipt receipt;
                ok = mil::InstallPackage(resolved, store.installedTitleFor(entry), receipt, error, OnProgress, &context);
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (DownloadItem* current = find(item.id)) {
                if (ok) {
                    current->state = DownloadState::Done;
                    current->message = item.uninstall ? "Removido" : "Instalado";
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
        brls::sync([]() { CatalogStore::instance().reloadReceipts(); });
        notify(true);
    }
}

}  // namespace hub
