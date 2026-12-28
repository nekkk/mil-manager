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
#include <memory>
#include <string>

#include "app/threads.hpp"
#include "app/updater.hpp"
#include <unordered_map>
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
    // Descobre o build do jogo instalado (versão do console + banco de versões; fica em
    // cache no cartão). Só para o jogo pedido; onDone roda na thread da interface.
    void resolveBuildIdAsync(const mil::CatalogEntry& entry, std::function<void()> onDone);
    bool isInstalled(const mil::CatalogEntry& entry) const;
    const mil::InstallReceipt* receiptFor(const mil::CatalogEntry& entry) const;
    void reloadReceipts();

    std::string resolveDownloadUrl(const mil::CatalogEntry& entry) const;
    std::string statusNote() const { return statusNote_; }

    // Busca em todas as seções (catálogo + trapaças + saves derivados).
    const mil::CatalogEntry* findEntry(const std::string& id) const;

    // ------------------------------------------------ trapaças e saves
    // Os índices são grandes (milhares de títulos): carregados sob demanda, na
    // primeira vez que uma dessas abas é aberta. onDone roda na thread da interface.
    void loadExtrasAsync(std::function<void(bool ok, const std::string& message)> onDone);
    bool extrasLoaded() const { return extrasLoaded_; }
    bool extrasLoading() const { return extrasLoading_; }
    const std::vector<mil::CatalogEntry>& cheatEntries() const { return cheatEntries_; }
    const std::vector<mil::CatalogEntry>& saveEntries() const { return saveEntries_; }
    // Entradas derivadas cujo jogo está instalado (ordenadas por nome).
    std::vector<const mil::CatalogEntry*> extrasForInstalledGames(mil::ContentSection section) const;
    const mil::CheatTitleRecord* cheatTitle(const std::string& titleId) const;
    const mil::SaveTitleRecord* saveTitle(const std::string& titleId) const;
    std::string resolveCheatBuildUrl(const mil::CheatBuildRecord& build) const;
    std::string resolveSaveVariantUrl(const mil::SaveVariantRecord& variant) const;

private:
    CatalogStore() = default;
    bool loadSync(std::string& message);
    void buildDerivedEntries(const mil::CheatsIndex& cheats, const mil::SavesIndex& saves,
                             std::vector<mil::CatalogEntry>& cheatEntries, std::vector<mil::CatalogEntry>& saveEntries) const;

    mil::AppConfig config_;
    mil::CatalogIndex catalog_;
    std::string source_;
    std::vector<mil::InstalledTitle> installed_;
    std::vector<mil::InstallReceipt> receipts_;
    std::string statusNote_;
    std::atomic<bool> loaded_{false};

    std::unordered_map<std::string, std::size_t> installedIndex_;
    mil::CheatsIndex cheats_;
    mil::SavesIndex saves_;
    std::string cheatsSource_;
    std::string savesSource_;
    std::vector<mil::CatalogEntry> cheatEntries_;
    std::vector<mil::CatalogEntry> saveEntries_;
    bool extrasLoaded_ = false;
    bool extrasLoading_ = false;
};

// ---------------------------------------------------------------- downloads
// Pending: na lista, mas só começa quando o usuário pedir (atualização "Depois").
enum class DownloadState { Pending, Queued, Downloading, Installing, Done, Failed, Cancelled };

enum class JobKind { Package, Uninstall, CheatBuild, SaveVariant, HubUpdate };

struct DownloadItem {
    std::uint64_t id = 0;
    JobKind kind = JobKind::Package;
    std::string detail;  // build da trapaça / nome da variante do save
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

    // Pacotes por versão do jogo: variant escolhe o arquivo (nullptr = pacote único).
    std::uint64_t enqueueInstall(const mil::CatalogEntry& entry, const mil::CatalogVariant* variant = nullptr);
    std::uint64_t enqueueUninstall(const mil::CatalogEntry& entry);
    // Trapaças: um build por vez (substitui o build instalado do mesmo jogo).
    std::uint64_t enqueueCheat(const mil::CatalogEntry& entry, const mil::CheatBuildRecord& build);
    // Saves: restaura o original antes de aplicar outra variante (o backup é sempre do save do jogador).
    std::uint64_t enqueueSave(const mil::CatalogEntry& entry, const mil::SaveVariantRecord& variant);
    // Atualização do próprio MIL Hub: start=false deixa o item pendente na aba.
    std::uint64_t enqueueHubUpdate(const updater::UpdateInfo& info, bool start);
    void start(std::uint64_t id);
    // Chamado (thread da interface) quando a atualização termina de baixar.
    void setHubUpdateReadyHandler(std::function<void()> handler) { hubUpdateReady_ = std::move(handler); }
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
    struct Job {
        mil::CatalogEntry entry;  // cópia (a interface pode recarregar os índices)
        std::string url;          // resolvida na thread da interface
        std::string buildId;
        mil::SaveVariantRecord save;
        bool hasInstalledTitle = false;
        mil::InstalledTitle installedTitle;
        updater::UpdateInfo update;
    };
    std::uint64_t enqueue(JobKind kind, Job job, const std::string& detail);
    DownloadItem* find(std::uint64_t id);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<DownloadItem> items_;
    std::vector<Job> jobs_;  // mesma ordem de items_
    std::uint64_t nextId_ = 1;
    std::uint64_t currentId_ = 0;
    std::atomic<bool> cancelCurrent_{false};
    std::atomic<bool> stop_{false};
    std::unique_ptr<BigThread> worker_;  // pilha de 1 MB (instalação: libarchive, saves, TLS)

    std::mutex listenersMutex_;
    std::vector<std::pair<std::size_t, Listener>> listeners_;
    std::size_t nextListener_ = 1;
    std::atomic<long long> lastNotifyMs_{0};
    std::function<void()> hubUpdateReady_;
};

std::string FormatBytes(std::uint64_t bytes);
std::string FreeSpaceLabel();
std::string NandFreeSpaceLabel();  // vazio fora do console

}  // namespace hub
