#pragma once

#include <memory>
#include <string>
#include <vector>

#include <borealis.hpp>
#include <map>

namespace hub {

struct DownloadItem;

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
    brls::Box* buildTopBar();
    brls::View* buildHome();
    brls::View* buildGrid(const std::string& title, const std::vector<const void*>& entries, bool sortable = false);
    brls::View* buildSortBar(bool withDates);
    SortMode sortFor(Page page) const;
    std::map<Page, SortMode> sort_;
    brls::View* buildExtras(Page page);
    brls::View* buildDownloads();
    brls::View* buildAbout();
    void startForwarderInstall(bool updating);
    void startForwarderUninstall();
    brls::View* buildMessage(const std::string& title, const std::string& text);
    void refreshTopBar();
    void refreshDownloadsPage();
    void cyclePage(int delta);

    brls::Box* root_ = nullptr;
    brls::Box* content_ = nullptr;
    std::vector<std::pair<Page, brls::Box*>> tabs_;
    brls::Label* nandLabel_ = nullptr;
    std::size_t lastActiveCount_ = 0;
    bool storageDirty_ = true;
    brls::Label* spaceLabel_ = nullptr;
    brls::Label* downloadsBadge_ = nullptr;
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
        brls::Label* status = nullptr;
        brls::Box* track = nullptr;
        brls::Box* fill = nullptr;
    };
    std::vector<DownloadRow> downloadRows_;
    bool downloadsDirty_ = false;
    bool isTopActivity() const;
    void clearContent(Page target);
    void cycleSort(int delta);
    void retryDownloadsRefresh();
    void rebuildDownloadRows(const std::vector<DownloadItem>& items);
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace hub
