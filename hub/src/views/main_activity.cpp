#include "views/main_activity.hpp"

#include "app/diag.hpp"
#include "app/forwarder.hpp"
#include "app/threads.hpp"
#include "app/updater.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "app/services.hpp"
#include "views/widgets.hpp"

namespace hub {
void OfferUpdate(const updater::UpdateInfo& info);  // definido mais abaixo

bool LessByName(const mil::CatalogEntry* a, const mil::CatalogEntry* b) {
    return std::lexicographical_compare(a->name.begin(), a->name.end(), b->name.begin(), b->name.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
    });
}

const std::string& EntryDate(const mil::CatalogEntry* entry) {
    return entry->updatedAt.empty() ? entry->addedAt : entry->updatedAt;
}

// Ordena (ou filtra, em "Instalados") uma lista de entradas.
std::vector<const mil::CatalogEntry*> SortEntries(std::vector<const mil::CatalogEntry*> entries, SortMode mode) {
    switch (mode) {
        case SortMode::Recent:
            std::stable_sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) {
                return EntryDate(a) != EntryDate(b) ? EntryDate(a) > EntryDate(b) : LessByName(a, b);
            });
            break;
        case SortMode::Oldest:
            std::stable_sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) {
                const std::string& da = a->addedAt.empty() ? EntryDate(a) : a->addedAt;
                const std::string& db = b->addedAt.empty() ? EntryDate(b) : b->addedAt;
                return da != db ? da < db : LessByName(a, b);
            });
            break;
        case SortMode::AZ:
            std::stable_sort(entries.begin(), entries.end(), LessByName);
            break;
        case SortMode::ZA:
            std::stable_sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) { return LessByName(b, a); });
            break;
        case SortMode::Installed: {
            CatalogStore& store = CatalogStore::instance();
            entries.erase(std::remove_if(entries.begin(), entries.end(),
                                         [&store](const auto* entry) { return !store.isInstalled(*entry); }),
                          entries.end());
            std::stable_sort(entries.begin(), entries.end(), LessByName);
            break;
        }
    }
    return entries;
}

namespace {

const std::vector<std::pair<Page, std::string>> kTabs = {
    {Page::Home, "Início"},
    {Page::Translations, "Traduções"},
    {Page::Mods, "Modificações"},
    {Page::Cheats, "Trapaças"},
    {Page::Saves, "Saves"},
    {Page::Downloads, "Downloads"},
    {Page::About, "Sobre"},
};

constexpr float kCardWidth = 352;
constexpr float kCardHeight = 198;

brls::ScrollingFrame* MakeVerticalScroller(brls::View* content) {
    auto* scroller = new brls::ScrollingFrame();
    scroller->setGrow(1);
    scroller->setScrollingIndicatorVisible(false);
    scroller->setContentView(content);
    return scroller;
}

std::string StateLabel(const DownloadItem& item) {
    switch (item.state) {
        case DownloadState::Queued:
            return "Na fila";
        case DownloadState::Downloading:
            return item.totalBytes > 0 ? "Baixando  " + FormatBytes(item.downloadedBytes) + " / " + FormatBytes(item.totalBytes)
                                       : "Baixando  " + FormatBytes(item.downloadedBytes);
        case DownloadState::Installing:
            return item.uninstall ? "Removendo..." : "Instalando...";
        case DownloadState::Done:
            return item.message;
        case DownloadState::Failed:
            return "Falhou: " + item.message;
        case DownloadState::Cancelled:
            return "Cancelado";
    }
    return {};
}

}  // namespace

MainActivity::~MainActivity() {
    *alive_ = false;
    if (downloadsListener_ != 0) {
        DownloadManager::instance().removeListener(downloadsListener_);
    }
}

brls::View* MainActivity::createContentView() {
    root_ = new brls::Box(brls::Axis::COLUMN);
    root_->setWidth(brls::View::AUTO);
    root_->setBackgroundColor(palette::background());
    root_->addView(buildTopBar());

    content_ = new brls::Box(brls::Axis::COLUMN);
    content_->setGrow(1);
    root_->addView(content_);

    auto* bottom = new brls::BottomBar();
    root_->addView(bottom);

    root_->registerAction("Aba anterior", brls::BUTTON_LB, [this](brls::View*) {
        cyclePage(-1);
        return true;
    });
    root_->registerAction("Próxima aba", brls::BUTTON_RB, [this](brls::View*) {
        cyclePage(1);
        return true;
    });
    root_->registerAction("Buscar", brls::BUTTON_Y, [this](brls::View*) {
        openSearch();
        return true;
    });
    root_->registerAction("Downloads", brls::BUTTON_X, [this](brls::View*) {
        showPage(Page::Downloads);
        return true;
    });
    return root_;
}

void MainActivity::onContentAvailable() {
    content_->addView(buildMessage("Carregando catálogo...", "Buscando as traduções mais recentes."));
    downloadsListener_ = DownloadManager::instance().addListener([this]() {
        refreshTopBar();
        if (page_ == Page::Downloads) {
            refreshDownloadsPage();
        }
    });
    CatalogStore::instance().loadAsync([this](bool ok, const std::string& message) {
        diag::Step(ok ? "catálogo pronto; montando a tela inicial" : "catálogo indisponível: " + message);
        loaded_ = ok;
        if (!ok) {
            content_->clearViews();
            content_->addView(buildMessage("Não foi possível carregar o catálogo", message));
            return;
        }
        // Página inicial alternativa, usada pelas capturas automáticas no PC.
        const char* start = std::getenv("MIL_HUB_START_PAGE");
        const std::string startPage = start ? start : "";
        showPage(startPage == "translations" ? Page::Translations : startPage == "mods" ? Page::Mods : startPage == "cheats" ? Page::Cheats : startPage == "saves" ? Page::Saves : startPage == "about" ? Page::About : Page::Home);
        if (const char* open = std::getenv("MIL_HUB_OPEN_DETAILS")) {
            OpenDetails(open);
        }
        if (ok) {
            updater::CheckAsync([](const updater::UpdateInfo& info) { OfferUpdate(info); });
        }
    });
    refreshTopBar();
}

brls::Box* MainActivity::buildTopBar() {
    auto* bar = new brls::Box(brls::Axis::ROW);
    bar->setHeight(78);
    bar->setPadding(0, 40, 0, 40);
    bar->setAlignItems(brls::AlignItems::CENTER);

    auto* logo = new brls::Box(brls::Axis::ROW);
    logo->setAlignItems(brls::AlignItems::CENTER);
    logo->setMarginRight(20);
    logo->setShrink(0);
    auto* mark = MakeLabel("MIL", 26, palette::accent());
    mark->setShrink(0);
    logo->addView(mark);
    auto* hubWord = MakeLabel(" Hub", 26, palette::text());
    hubWord->setShrink(0);
    logo->addView(hubWord);
    bar->addView(logo);

    for (const auto& [page, title] : kTabs) {
        auto* tab = new brls::Box(brls::Axis::ROW);
        tab->setPadding(8, 13, 8, 13);
        tab->setMarginRight(4);
        tab->setCornerRadius(10);
        tab->setHighlightCornerRadius(10);
        tab->setFocusable(true);
        tab->setShrink(0);
        auto* tabLabel = MakeLabel(title, 17, palette::text());
        tabLabel->setShrink(0);
        tab->addView(tabLabel);
        if (page == Page::Downloads) {
            downloadsBadge_ = tabLabel;  // mostra a contagem de downloads ativos
        }
        const Page target = page;
        tab->registerClickAction([this, target](brls::View*) {
            showPage(target);
            return true;
        });
        tab->addGestureRecognizer(new brls::TapGestureRecognizer(tab));
        bar->addView(tab);
        tabs_.emplace_back(page, tab);
    }

    auto* spacer = new brls::Box();
    spacer->setGrow(1);
    bar->addView(spacer);

    // Espaço livre no canto direito (o botão "Buscar" saiu; a busca segue no Y).
    auto* storage = new brls::Box(brls::Axis::COLUMN);
    storage->setAlignItems(brls::AlignItems::FLEX_END);
    spaceLabel_ = MakeLabel("", 13, palette::muted());
    nandLabel_ = MakeLabel("", 13, palette::muted());
    nandLabel_->setMarginTop(2);
    storage->addView(spaceLabel_);
    storage->addView(nandLabel_);
    bar->addView(storage);

    return bar;
}

void MainActivity::refreshTopBar() {
    const std::size_t active = DownloadManager::instance().activeCount();
    // Espaço livre: só ao trocar de página ou quando a fila muda (não a cada progresso).
    if (active != lastActiveCount_ || storageDirty_) {
        storageDirty_ = false;
        lastActiveCount_ = active;
        if (spaceLabel_) {
            spaceLabel_->setText(FreeSpaceLabel());
        }
        if (nandLabel_) {
            const std::string nand = NandFreeSpaceLabel();
            nandLabel_->setText(nand);
            nandLabel_->setVisibility(nand.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
        }
    }
    if (downloadsBadge_) {
        downloadsBadge_->setText(active > 0 ? "Downloads (" + std::to_string(active) + ")" : "Downloads");
        downloadsBadge_->setTextColor(active > 0 ? palette::accent() : palette::text());
    }
    for (auto& [page, tab] : tabs_) {
        tab->setBackgroundColor(page == page_ ? palette::surfaceStrong() : nvgRGBA(0, 0, 0, 0));
        tab->setLineBottom(page == page_ ? 3 : 0);
        tab->setLineColor(palette::accent());
    }
}

void MainActivity::cyclePage(int delta) {
    std::size_t index = 0;
    for (std::size_t i = 0; i < kTabs.size(); ++i) {
        if (kTabs[i].first == page_) {
            index = i;
        }
    }
    index = (index + kTabs.size() + static_cast<std::size_t>(delta + static_cast<int>(kTabs.size()))) % kTabs.size();
    showPage(kTabs[index].first);
}

void MainActivity::showPage(Page page) {
    if (!loaded_ && page != Page::About && page != Page::Downloads) {
        return;
    }
    page_ = page;
    downloadsList_ = nullptr;
    CancelPendingImages();
    content_->clearViews();
    CatalogStore& store = CatalogStore::instance();
    brls::View* view = nullptr;
    auto toVoid = [](const std::vector<const mil::CatalogEntry*>& entries) {
        return std::vector<const void*>(entries.begin(), entries.end());
    };
    switch (page) {
        case Page::Home:
            view = buildHome();
            break;
        case Page::Translations:
            view = buildGrid("Traduções e dublagens",
                             toVoid(SortEntries(store.bySection(mil::ContentSection::Translations), sortFor(page))), true);
            break;
        case Page::Mods:
            view = buildGrid("Modificações", toVoid(SortEntries(store.bySection(mil::ContentSection::ModsTools), sortFor(page))),
                             true);
            break;
        case Page::Cheats:
        case Page::Saves:
            view = buildExtras(page);
            break;
        case Page::Search:
            view = buildGrid("Resultados para \"" + searchQuery_ + "\"", toVoid(store.search(searchQuery_)));
            if (!store.extrasLoaded() && !store.extrasLoading()) {
                // Inclui trapaças e saves na busca assim que os índices chegarem.
                store.loadExtrasAsync([this](bool, const std::string&) {
                    if (page_ == Page::Search) {
                        showPage(Page::Search);
                    }
                });
            }
            break;
        case Page::Downloads:
            view = buildDownloads();
            break;
        case Page::About:
            view = buildAbout();
            break;
    }
    content_->addView(view);
    storageDirty_ = true;
    refreshTopBar();
    diag::Step("página " + std::to_string(static_cast<int>(page)) + " montada");
    brls::Application::giveFocus(content_);
}

void MainActivity::openSearch() {
    brls::Application::getImeManager()->openForText(
        [this](std::string text) {
            if (text.empty()) {
                return;
            }
            searchQuery_ = text;
            showPage(Page::Search);
        },
        "Buscar no catálogo", "Nome do jogo ou Title ID", 64, searchQuery_);
}

brls::View* MainActivity::buildHome() {
    CatalogStore& store = CatalogStore::instance();
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPaddingBottom(30);

    // ---------- Destaque
    const auto featured = store.featured();
    if (!featured.empty()) {
        const mil::CatalogEntry& hero = *featured.front();
        auto* heroBox = new brls::Box(brls::Axis::COLUMN);
        heroBox->setMinHeight(330);
        heroBox->setMarginBottom(22);
        heroBox->setJustifyContent(brls::JustifyContent::FLEX_END);
        heroBox->setPadding(0, 40, 26, 40);

        auto* image = new RemoteImage();
        image->setPositionType(brls::PositionType::ABSOLUTE);
        image->setPositionTop(0);
        image->setPositionRight(0);
        image->setWidth(820);
        image->setHeight(330);
        image->setUrl(hero.coverUrl, 820, 330);
        heroBox->addView(image);
        for (auto* shade : {new Gradient(palette::background(), nvgRGBA(14, 17, 22, 0), true),
                            new Gradient(nvgRGBA(14, 17, 22, 0), palette::background(), false)}) {
            shade->setPositionType(brls::PositionType::ABSOLUTE);
            shade->setPositionTop(0);
            shade->setPositionRight(0);
            shade->setWidth(820);
            shade->setHeight(330);
            heroBox->addView(shade);
        }

        auto* chips = new brls::Box(brls::Axis::ROW);
        chips->setMarginBottom(10);
        chips->addView(MakeChip("Destaque", palette::accent(), palette::accentText()));
        chips->addView(MakeChip(ContentTypeLabel(hero), palette::surfaceStrong(), palette::text()));
        heroBox->addView(chips);
        auto* title = MakeLabel(hero.name, 40, palette::text(), true);
        title->setLineHeight(1.15f);
        title->setWidth(700);
        heroBox->addView(title);
        std::string blurb = !hero.introPtBr.empty() ? hero.introPtBr : hero.intro;
        auto* intro = MakeLabel(blurb, 17, palette::muted(), true);
        intro->setWidth(620);
        intro->setMarginTop(6);
        intro->setMarginBottom(16);
        heroBox->addView(intro);
        auto* buttons = new brls::Box(brls::Axis::ROW);
        const std::string heroId = hero.id;
        auto* details = new PillButton("Ver detalhes", true, [heroId]() { OpenDetails(heroId); });
        buttons->addView(details);
        heroBox->addView(buttons);
        column->addView(heroBox);
    }

    // ---------- Linhas
    const auto mine = store.forInstalledGames();
    if (!mine.empty()) {
        column->addView(MakeCarouselRow("Para os seus jogos", mine, kCardWidth, kCardHeight));
    }
    column->addView(MakeCarouselRow("Novidades", store.recent(12), kCardWidth, kCardHeight));
    auto translations = store.bySection(mil::ContentSection::Translations);
    if (translations.size() > 16) {
        translations.resize(16);
    }
    column->addView(MakeCarouselRow("Traduções", translations, kCardWidth, kCardHeight));
    const auto mods = store.bySection(mil::ContentSection::ModsTools);
    if (!mods.empty()) {
        column->addView(MakeCarouselRow("Modificações", mods, kCardWidth, kCardHeight));
    }
    return MakeVerticalScroller(column);
}

SortMode MainActivity::sortFor(Page page) const {
    auto it = sort_.find(page);
    if (it != sort_.end()) {
        return it->second;
    }
    // Catálogo: novidades primeiro. Trapaças/saves não têm datas: ordem alfabética.
    return (page == Page::Cheats || page == Page::Saves) ? SortMode::AZ : SortMode::Recent;
}

brls::View* MainActivity::buildSortBar(bool withDates) {
    auto* bar = new brls::Box(brls::Axis::ROW);
    bar->setAlignItems(brls::AlignItems::CENTER);
    bar->setMarginBottom(16);
    auto* label = MakeLabel("Ordenar:", 15, palette::muted());
    label->setMarginRight(12);
    bar->addView(label);
    struct Option {
        SortMode mode;
        const char* text;
        bool needsDates;
    };
    static const Option kOptions[] = {{SortMode::Recent, "Recentes", true},
                                      {SortMode::Oldest, "Antigos", true},
                                      {SortMode::AZ, "A–Z", false},
                                      {SortMode::ZA, "Z–A", false},
                                      {SortMode::Installed, "Instalados", false}};
    const SortMode current = sortFor(page_);
    for (const auto& option : kOptions) {
        if (option.needsDates && !withDates) {
            continue;
        }
        const SortMode mode = option.mode;
        auto* button = new PillButton(option.text, mode == current, [this, mode]() {
            sort_[page_] = mode;
            showPage(page_);
        });
        button->setMarginRight(8);
        bar->addView(button);
    }
    return bar;
}

brls::View* MainActivity::buildGrid(const std::string& title, const std::vector<const void*>& entries, bool sortable) {
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPadding(10, 40, 30, 40);
    auto* heading = MakeLabel(title + "  (" + std::to_string(entries.size()) + ")", 24, palette::text());
    heading->setMarginBottom(sortable ? 10 : 16);
    column->addView(heading);
    if (sortable) {
        column->addView(buildSortBar(true));
    }
    if (entries.empty()) {
        column->addView(MakeLabel("Nada encontrado.", 18, palette::muted()));
        return MakeVerticalScroller(column);
    }
    constexpr int kPerRow = 3;
    brls::Box* row = nullptr;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (i % kPerRow == 0) {
            row = new brls::Box(brls::Axis::ROW);
            row->setMarginBottom(18);
            column->addView(row);
        }
        row->addView(new EntryCard(*static_cast<const mil::CatalogEntry*>(entries[i]), kCardWidth + 22, kCardHeight + 12));
    }
    return MakeVerticalScroller(column);
}

brls::View* MainActivity::buildExtras(Page page) {
    CatalogStore& store = CatalogStore::instance();
    const bool cheats = page == Page::Cheats;
    const std::string what = cheats ? "trapaças" : "saves";
    if (!store.extrasLoaded()) {
        store.loadExtrasAsync([this, page](bool ok, const std::string& message) {
            if (page_ != page) {
                return;
            }
            if (ok) {
                showPage(page);
            } else {
                content_->clearViews();
                content_->addView(buildMessage("Não foi possível carregar os índices", message));
            }
        });
        return buildMessage("Carregando " + what + "...", "O índice tem milhares de jogos; a primeira carga pode levar alguns segundos.");
    }
    const auto section = cheats ? mil::ContentSection::Cheats : mil::ContentSection::SaveGames;
    const auto& all = cheats ? store.cheatEntries() : store.saveEntries();
    const auto mine = store.extrasForInstalledGames(section);

    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPadding(10, 40, 30, 40);
    auto* heading = MakeLabel(std::string(cheats ? "Trapaças" : "Saves") + " para os seus jogos  (" + std::to_string(mine.size()) + ")",
                              24, palette::text());
    column->addView(heading);
    auto* hint = MakeLabel(std::to_string(all.size()) + " jogos com " + what + " disponíveis. Use Buscar (Y) para encontrar qualquer um deles.",
                           15, palette::muted());
    hint->setMarginTop(4);
    hint->setMarginBottom(12);
    column->addView(hint);
    column->addView(buildSortBar(false));  // sem datas nestes índices: A–Z, Z–A, Instalados

    std::vector<const mil::CatalogEntry*> shown = SortEntries(mine, sortFor(page));
    if (mine.empty()) {
        // Nenhum jogo instalado detectado (ex.: emulador sem lista): mostra uma amostra.
        auto* none = MakeLabel("Nenhum jogo instalado com " + what + " foi encontrado. Alguns títulos disponíveis:", 17,
                               palette::muted());
        none->setMarginBottom(14);
        column->addView(none);
        // Amostra pequena (sem jogos instalados detectados, ex. no emulador).
        for (std::size_t i = 0; i < all.size() && shown.size() < 18; ++i) {
            if (!all[i].iconUrl.empty()) {
                shown.push_back(&all[i]);
            }
        }
    }
    if (shown.empty() && sortFor(page) == SortMode::Installed) {
        column->addView(MakeLabel(std::string("Nenhum ") + (cheats ? "pacote de trapaças instalado." : "save aplicado."), 17,
                                  palette::muted()));
    }
    constexpr int kPerRow = 6;
    brls::Box* row = nullptr;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        if (i % kPerRow == 0) {
            row = new brls::Box(brls::Axis::ROW);
            row->setMarginBottom(18);
            column->addView(row);
        }
        row->addView(new IconCard(*shown[i]));
    }
    return MakeVerticalScroller(column);
}

brls::View* MainActivity::buildDownloads() {
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPadding(10, 40, 30, 40);
    auto* header = new brls::Box(brls::Axis::ROW);
    header->setAlignItems(brls::AlignItems::CENTER);
    header->setMarginBottom(16);
    header->addView(MakeLabel("Downloads e instalações", 24, palette::text()));
    auto* spacer = new brls::Box();
    spacer->setGrow(1);
    header->addView(spacer);
    header->addView(new PillButton("Limpar concluídos", false, []() { DownloadManager::instance().clearFinished(); }));
    column->addView(header);
    downloadsList_ = new brls::Box(brls::Axis::COLUMN);
    column->addView(downloadsList_);
    refreshDownloadsPage();
    return MakeVerticalScroller(column);
}

void MainActivity::refreshDownloadsPage() {
    if (!downloadsList_) {
        return;
    }
    downloadsList_->clearViews();
    const auto items = DownloadManager::instance().snapshot();
    if (items.empty()) {
        downloadsList_->addView(MakeLabel("Nenhum download ainda. Escolha uma tradução e toque em Instalar.", 18, palette::muted()));
        return;
    }
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
        const DownloadItem& item = *it;
        auto* row = new brls::Box(brls::Axis::ROW);
        row->setAlignItems(brls::AlignItems::CENTER);
        row->setPadding(12, 16, 12, 16);
        row->setMarginBottom(10);
        row->setCornerRadius(12);
        row->setBackgroundColor(palette::surface());
        row->setFocusable(true);
        row->setHighlightCornerRadius(12);

        auto* image = new RemoteImage();
        image->setWidth(160);
        image->setHeight(90);
        image->setCornerRadius(8);
        image->setUrl(item.coverUrl, 160, 90);
        row->addView(image);

        auto* texts = new brls::Box(brls::Axis::COLUMN);
        texts->setGrow(1);
        texts->setMarginLeft(18);
        texts->addView(MakeLabel(item.detail.empty() ? item.name : item.name + "  —  " + item.detail, 20, palette::text()));
        auto* status = MakeLabel(StateLabel(item), 15,
                                 item.state == DownloadState::Failed ? palette::danger()
                                 : item.state == DownloadState::Done ? palette::ok()
                                                                     : palette::muted());
        status->setMarginTop(4);
        texts->addView(status);
        if (item.state == DownloadState::Downloading || item.state == DownloadState::Installing) {
            const float fraction = item.totalBytes > 0 ? static_cast<float>(item.downloadedBytes) / item.totalBytes : 0.05f;
            auto* track = new brls::Box(brls::Axis::ROW);
            track->setHeight(6);
            track->setWidth(640);
            track->setMarginTop(10);
            track->setCornerRadius(3);
            track->setBackgroundColor(palette::surfaceStrong());
            auto* fill = new brls::Box();
            fill->setHeight(6);
            fill->setWidth(640 * std::min(1.0f, fraction));
            fill->setCornerRadius(3);
            fill->setBackgroundColor(palette::accent());
            track->addView(fill);
            texts->addView(track);
        }
        row->addView(texts);

        const bool active = item.state == DownloadState::Queued || item.state == DownloadState::Downloading;
        if (active) {
            const std::uint64_t id = item.id;
            row->registerAction("Cancelar", brls::BUTTON_A, [id](brls::View*) {
                DownloadManager::instance().cancel(id);
                return true;
            });
        } else {
            const std::string entryId = item.entryId;
            row->registerClickAction([entryId](brls::View*) {
                OpenDetails(entryId);
                return true;
            });
        }
        downloadsList_->addView(row);
    }
}

void OfferUpdate(const updater::UpdateInfo& info) {
    std::string text = "Nova versão do MIL Hub disponível\n\nAtual: " + updater::CurrentLabel() + "\nNova: " + info.version +
                       " (build " + std::to_string(info.build) + ", " + info.commit + ")";
    if (!info.notes.empty()) {
        text += "\n\n" + info.notes;
    }
    auto* dialog = new brls::Dialog(text);
    dialog->addButton("Atualizar agora", [info]() {
        auto* progress = new brls::Dialog("Baixando a atualização...");
        progress->setCancelable(false);
        progress->open();
        RunHeavy([info, progress]() {
            std::string error;
            const bool ok = updater::Install(
                info,
                [](std::uint64_t, std::uint64_t) {},
                error);
            brls::sync([ok, error, progress]() {
                progress->close([ok, error]() {
                    auto* done = new brls::Dialog(ok ? "Atualização instalada.\n\nFeche e abra o MIL Hub de novo para usar a nova versão."
                                                     : "Não foi possível atualizar:\n" + error);
                    if (ok) {
                        done->addButton("Fechar o MIL Hub", []() { brls::Application::quit(); });
                        done->setCancelable(false);
                    } else {
                        done->addButton("OK", []() {});
                    }
                    done->open();
                });
            });
        });
    });
    dialog->addButton("Depois", []() {});
    const int build = info.build;
    dialog->addButton("Ignorar esta versão", [build]() { updater::SkipBuild(build); });
    dialog->open();
}

void MainActivity::startForwarderInstall(bool updating) {
    const std::string intro =
        updating
            ? "Atualizar o atalho do MIL Hub na tela inicial?\n\n"
              "O pacote embutido será verificado e reinstalado no console. Pode ser necessário fechar e reabrir o "
              "MIL Hub ao terminar."
            : "Instalar o atalho do MIL Hub na tela inicial?\n\n"
              "Com o atalho você abre o MIL Hub direto do menu do console, com mais memória disponível que pelo "
              "Álbum (requer Atmosphère com sigpatches/sys-patch). Pode ser necessário fechar e reabrir o aplicativo.";
    auto* confirm = new brls::Dialog(intro);
    std::shared_ptr<bool> activityAlive = alive_;
    confirm->addButton(updating ? "Atualizar" : "Instalar", [this, updating, activityAlive]() {
        auto* box = new brls::Box(brls::Axis::COLUMN);
        box->setAlignItems(brls::AlignItems::CENTER);
        box->setJustifyContent(brls::JustifyContent::CENTER);
        box->setPadding(36, 48, 36, 48);

        auto* title = MakeLabel(updating ? "Atualizando atalho na tela inicial..." : "Instalando atalho na tela inicial...",
                                20, palette::text());
        box->addView(title);

        constexpr float kBarWidth = 480.0f;
        auto* track = new brls::Box(brls::Axis::ROW);
        track->setWidth(kBarWidth);
        track->setHeight(8);
        track->setMarginTop(18);
        track->setCornerRadius(4);
        track->setBackgroundColor(palette::surfaceStrong());
        auto* fill = new brls::Box();
        fill->setWidth(0);
        fill->setHeight(8);
        fill->setCornerRadius(4);
        fill->setBackgroundColor(palette::accent());
        track->addView(fill);
        box->addView(track);

        auto* detail = MakeLabel("Preparando pacote...", 15, palette::muted());
        detail->setMarginTop(10);
        box->addView(detail);

        auto* progressDialog = new brls::Dialog(box);
        progressDialog->setCancelable(false);
        progressDialog->open();

        auto dialogAlive = std::make_shared<bool>(true);
        forwarder::InstallAsync(
            [this, updating, activityAlive, dialogAlive, progressDialog](const forwarder::BackendResult& result) {
                *dialogAlive = false;
                progressDialog->close([this, updating, activityAlive, result]() {
                    if (*activityAlive && page_ == Page::About) {
                        showPage(Page::About);
                    }
                    const std::string doneText =
                        result.ok
                            ? (updating
                                   ? "Atalho atualizado com sucesso.\n\nSe o MIL Hub foi aberto pelo atalho antigo, "
                                     "feche e abra novamente pelo menu inicial."
                                   : "Atalho instalado na tela inicial.\n\nAgora você pode abrir o MIL Hub direto "
                                     "pelo novo ícone no menu do console.")
                            : "Não foi possível instalar o atalho:\n" + result.message;
                    auto* done = new brls::Dialog(doneText);
                    done->addButton("OK", []() {});
                    done->open();
                });
            },
            [dialogAlive, fill, detail, kBarWidth](std::uint64_t done, std::uint64_t total) {
                if (!*dialogAlive || total == 0) {
                    return;
                }
                const float ratio = std::min(1.0f, static_cast<float>(done) / static_cast<float>(total));
                fill->setWidth(kBarWidth * ratio);
                detail->setText(FormatBytes(done) + " / " + FormatBytes(total));
            });
    });
    confirm->addButton("Cancelar", []() {});
    confirm->open();
}

void MainActivity::startForwarderUninstall() {
    auto* confirm = new brls::Dialog(
        "Remover o atalho do MIL Hub da tela inicial?\n\n"
        "Esta ação remove o ícone do menu do console e não pode ser desfeita (seus dados e traduções no cartão SD "
        "continuam intactos, e você pode instalar o atalho novamente quando quiser).");
    std::shared_ptr<bool> activityAlive = alive_;
    confirm->addButton("Remover", [this, activityAlive]() {
        auto* progressDialog = new brls::Dialog("Removendo atalho...");
        progressDialog->setCancelable(false);
        progressDialog->open();
        forwarder::UninstallAsync([this, activityAlive, progressDialog](const forwarder::BackendResult& result) {
            progressDialog->close([this, activityAlive, result]() {
                if (*activityAlive && page_ == Page::About) {
                    showPage(Page::About);
                }
                auto* done = new brls::Dialog(result.ok ? result.message
                                                        : "Não foi possível remover o atalho:\n" + result.message);
                done->addButton("OK", []() {});
                done->open();
            });
        });
    });
    confirm->addButton("Cancelar", []() {});
    confirm->open();
}

brls::View* MainActivity::buildAbout() {
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPadding(20, 40, 30, 40);
    column->addView(MakeLabel("Sobre a M.I.L.", 30, palette::accent()));
    auto* text = MakeLabel(
        "Criada em março de 2024, a M.I.L. Traduções é formada por um pequeno grupo de pessoas apaixonadas por games, "
        "que se dedicam à tradução como um passatempo e de forma voluntária.\n\n"
        "Todo o trabalho disponibilizado aqui é gratuito e sem fins lucrativos: apenas arquivos de tradução, "
        "modificações, trapaças e saves. Não incentivamos a pirataria.\n\n"
        "miltraducoes.com  •  dsc.gg/miltraducoes",
        18, palette::text(), true);
    text->setWidth(1000);
    text->setMarginTop(16);
    column->addView(text);

    const forwarder::Status fwd = forwarder::Query();
    if (fwd.backendPresent) {
        auto* card = new brls::Box(brls::Axis::COLUMN);
        card->setWidth(1000);
        card->setMarginTop(24);
        card->setPadding(18, 22, 18, 22);
        card->setCornerRadius(14);
        card->setBackgroundColor(palette::surface());
        card->setBorderColor(palette::border());
        card->setBorderThickness(1);

        auto* headerRow = new brls::Box(brls::Axis::ROW);
        headerRow->setAlignItems(brls::AlignItems::CENTER);
        headerRow->addView(MakeLabel("Atalho na tela inicial", 20, palette::text()));
        if (fwd.unavailableReason.empty() && fwd.installed && fwd.installedVersion >= fwd.bundledVersion) {
            auto* chipWrap = new brls::Box(brls::Axis::ROW);
            chipWrap->setMarginLeft(12);
            chipWrap->addView(MakeChip("Atalho instalado", palette::ok(), palette::accentText()));
            headerRow->addView(chipWrap);
        }
        card->addView(headerRow);

        const std::string expectedPath = fwd.nroPath.empty() ? "sdmc:/switch/mil_hub/mil_hub.nro" : fwd.nroPath;
        const std::string& currentExe = updater::ExecutablePath();
        if (!currentExe.empty() && currentExe != expectedPath) {
            auto* pathWarn = MakeLabel("O atalho abre " + expectedPath + "; mova o MIL Hub para lá.", 15,
                                       palette::accent(), true);
            pathWarn->setWidth(950);
            pathWarn->setMarginTop(8);
            card->addView(pathWarn);
        }

        if (!fwd.unavailableReason.empty()) {
            auto* reason = MakeLabel(fwd.unavailableReason, 15, palette::muted(), true);
            reason->setWidth(950);
            reason->setMarginTop(8);
            card->addView(reason);
        } else if (!fwd.installed) {
            auto* desc = MakeLabel(
                "Instale o atalho para abrir o MIL Hub direto do menu do console em modo aplicativo (mais memória que "
                "pelo Álbum). As atualizações automáticas do MIL Hub continuam funcionando sem reinstalar o atalho.",
                15, palette::muted(), true);
            desc->setWidth(950);
            desc->setMarginTop(8);
            card->addView(desc);

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(14);
            actions->addView(new PillButton("Instalar atalho na tela inicial", true,
                                            [this]() { startForwarderInstall(false); }));
            card->addView(actions);
        } else if (fwd.installedVersion < fwd.bundledVersion) {
            auto* desc = MakeLabel("Uma versão mais nova do atalho está incluída neste MIL Hub.", 15, palette::muted(),
                                   true);
            desc->setWidth(950);
            desc->setMarginTop(8);
            card->addView(desc);

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(14);
            actions->addView(new PillButton("Atualizar atalho", true, [this]() { startForwarderInstall(true); }));
            auto* removeWrap = new brls::Box(brls::Axis::ROW);
            removeWrap->setMarginLeft(12);
            removeWrap->addView(new PillButton("Remover atalho", false, [this]() { startForwarderUninstall(); }));
            actions->addView(removeWrap);
            card->addView(actions);
        } else {
            auto* desc = MakeLabel(
                "O MIL Hub já está disponível no menu inicial do console. As atualizações automáticas trocam apenas o "
                "arquivo .nro e não exigem reinstalar o atalho.",
                15, palette::muted(), true);
            desc->setWidth(950);
            desc->setMarginTop(8);
            card->addView(desc);

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(14);
            actions->addView(new PillButton("Remover atalho", false, [this]() { startForwarderUninstall(); }));
            card->addView(actions);
        }
        column->addView(card);
    }

    auto* version = MakeLabel("MIL Hub " + updater::CurrentLabel(), 15, palette::muted());
    version->setMarginTop(24);
    column->addView(version);
    auto* note = MakeLabel(CatalogStore::instance().statusNote(), 14, palette::muted(), true);
    note->setWidth(1000);
    note->setMarginTop(24);
    column->addView(note);
    return MakeVerticalScroller(column);
}

brls::View* MainActivity::buildMessage(const std::string& title, const std::string& text) {
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setGrow(1);
    column->setJustifyContent(brls::JustifyContent::CENTER);
    column->setAlignItems(brls::AlignItems::CENTER);
    column->addView(MakeLabel(title, 26, palette::text()));
    auto* body = MakeLabel(text, 17, palette::muted(), true);
    body->setMarginTop(10);
    body->setWidth(800);
    body->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    column->addView(body);
    return column;
}

}  // namespace hub
