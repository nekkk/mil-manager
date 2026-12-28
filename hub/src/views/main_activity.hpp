#pragma once

#include <memory>
#include <string>
#include <vector>

#include <borealis.hpp>
#include <map>

namespace mil {
struct CatalogEntry;
}

namespace hub {

struct DownloadItem;
class ArtView;
class BandItem;
class FocusAnchor;
class HubBottomBar;
class LampView;
class SlantBox;
class ThemedLabel;
class TitleLabel;

// Owned ("Possuídos"): só itens de jogos que estão no console.
enum class SortMode { Recent, Oldest, AZ, ZA, Installed, Owned };

enum class Page { Home, Translations, Mods, Cheats, Saves, Downloads, About, Search };

class MainActivity : public brls::Activity {
public:
    void onResume() override;
    MainActivity() = default;
    ~MainActivity() override;
    brls::View* createContentView() override;
    void onContentAvailable() override;

    void showPage(Page page);
    void openSearch();

private:
    using Entries = std::vector<const mil::CatalogEntry*>;
    brls::View* buildHome();
    // Página de lista: nomes à esquerda, arte e resumo do item em foco à direita.
    brls::View* buildList(const std::string& title, const std::string& hint, const Entries& entries, brls::View* sortBar,
                          const std::string& emptyText);
    brls::Box* buildPreview(float left, float width);
    void showPreview(const mil::CatalogEntry& entry, const std::string& label);
    brls::View* buildSortBar(bool withDates);
    SortMode sortFor(Page page) const;
    std::map<Page, SortMode> sort_;
    brls::View* buildExtras(Page page);
    brls::View* buildDownloads();
    brls::View* buildAbout();
    void startForwarderInstall(bool updating);
    void startForwarderUninstall();
    brls::View* buildMessage(const std::string& title, const std::string& text);
    void refreshStatus();
    void refreshDownloadsPage();
    void cyclePage(int delta);

    brls::Box* root_ = nullptr;
    brls::Box* content_ = nullptr;
    HubBottomBar* bar_ = nullptr;
    FocusAnchor* anchor_ = nullptr;  // recebe o foco enquanto a página é trocada
    std::map<Page, BandItem*> menu_;  // só existe na tela inicial
    // Item em foco, mostrado no lado direito.
    struct Preview {
        ArtView* art = nullptr;
        ThemedLabel* label = nullptr;
        TitleLabel* title = nullptr;
        ThemedLabel* fullName = nullptr;  // nas listas, nomes que não cabem na linha
        ThemedLabel* intro = nullptr;
        ThemedLabel* meta = nullptr;
        SlantBox* installed = nullptr;
        std::string entryId;
    };
    Preview preview_;
    LampView* downloadsLamp_ = nullptr;
    TitleLabel* downloadsPercent_ = nullptr;
    Page page_ = Page::Home;
    std::string searchQuery_;
    bool loaded_ = false;
    std::size_t downloadsListener_ = 0;
    brls::Box* downloadsList_ = nullptr;
    brls::View* clearButton_ = nullptr;
    brls::View* selectedSort_ = nullptr;
    // Linhas da aba Downloads, atualizadas no lugar (recriar a linha em foco
    // deixava o borealis com um ponteiro solto e derrubava o app).
    struct DownloadRow {
        std::uint64_t id = 0;
        brls::Box* row = nullptr;
        ThemedLabel* status = nullptr;
        SlantBox* track = nullptr;
        SlantBox* fill = nullptr;
    };
    std::vector<DownloadRow> downloadRows_;
    bool downloadsDirty_ = false;
    bool isTopActivity() const;
    void clearContent();
    void showPageSoon(Page page);
    void registerBack(brls::View* view);
    void cycleSort(int delta);
    void retryDownloadsRefresh();
    void rebuildDownloadRows(const std::vector<DownloadItem>& items);
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace hub
