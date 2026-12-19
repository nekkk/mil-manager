#pragma once

// Camada de dados da nova interface: catálogo, títulos instalados, recibos e
// fila de downloads. Não conhece nenhuma view; as telas consultam estes
// serviços e recebem avisos via callbacks executados na thread da interface.

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "mil/models.hpp"

namespace hub {

// ---------------------------------------------------------------- catálogo
class CatalogStore {
public:
    static CatalogStore& instance();

    // Carrega (cache + rede) em segundo plano; onDone roda na thread da interface.
    void loadAsync(std::function<void(bool ok, const std::string& message)> onDone);

    bool loaded() const { return loaded_; }
    const mil::CatalogIndex& catalog() const { return catalog_; }
    const std::string& source() const { return source_; }

    std::vector<const mil::CatalogEntry*> bySection(mil::ContentSection section) const;
    std::vector<const mil::CatalogEntry*> featured() const;
    std::vector<const mil::CatalogEntry*> recent(std::size_t limit) const;
    std::vector<const mil::CatalogEntry*> forInstalledGames() const;
    std::vector<const mil::CatalogEntry*> search(const std::string& query) const;

    const mil::InstalledTitle* installedTitleFor(const mil::CatalogEntry& entry) const;
    bool isInstalled(const mil::CatalogEntry& entry) const;
    const mil::InstallReceipt* receiptFor(const mil::CatalogEntry& entry) const;
    void reloadReceipts();

    std::string resolveDownloadUrl(const mil::CatalogEntry& entry) const;
    std::string statusNote() const { return statusNote_; }

private:
    CatalogStore() = default;
    bool loadSync(std::string& message);

    mil::AppConfig config_;
    mil::CatalogIndex catalog_;
    std::string source_;
    std::vector<mil::InstalledTitle> installed_;
    std::vector<mil::InstallReceipt> receipts_;
    std::string statusNote_;
    std::atomic<bool> loaded_{false};
};

// ---------------------------------------------------------------- downloads
enum class DownloadState { Queued, Downloading, Installing, Done, Failed, Cancelled };

struct DownloadItem {
    std::uint64_t id = 0;
    std::string entryId;
    std::string name;
    std::string coverUrl;
    bool uninstall = false;
    DownloadState state = DownloadState::Queued;
    std::uint64_t downloadedBytes = 0;
    std::uint64_t totalBytes = 0;
    std::string message;
};

class DownloadManager {
public:
    static DownloadManager& instance();

    std::uint64_t enqueueInstall(const mil::CatalogEntry& entry);
    std::uint64_t enqueueUninstall(const mil::CatalogEntry& entry);
    void cancel(std::uint64_t id);
    void clearFinished();

    std::vector<DownloadItem> snapshot() const;
    std::size_t activeCount() const;
    // Item ativo/mais recente de uma entrada (para o botão da tela de detalhes).
    bool findForEntry(const std::string& entryId, DownloadItem& out) const;

    // Chamado na thread da interface sempre que algo muda (throttled).
    using Listener = std::function<void()>;
    std::size_t addListener(Listener listener);
    void removeListener(std::size_t token);

private:
    DownloadManager();
    ~DownloadManager();
    void workerMain();
    void notify(bool force);
    std::uint64_t enqueue(const mil::CatalogEntry& entry, bool uninstall);
    DownloadItem* find(std::uint64_t id);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<DownloadItem> items_;
    std::vector<mil::CatalogEntry> entries_;  // cópia da entrada de cada item (mesma ordem)
    std::uint64_t nextId_ = 1;
    std::uint64_t currentId_ = 0;
    std::atomic<bool> cancelCurrent_{false};
    std::atomic<bool> stop_{false};
    std::thread worker_;

    std::mutex listenersMutex_;
    std::vector<std::pair<std::size_t, Listener>> listeners_;
    std::size_t nextListener_ = 1;
    std::atomic<long long> lastNotifyMs_{0};
};

std::string FormatBytes(std::uint64_t bytes);
std::string FreeSpaceLabel();

}  // namespace hub
