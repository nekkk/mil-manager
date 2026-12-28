#include "views/main_activity.hpp"
#include "mil/http.hpp"
#include "mil/compatibility.hpp"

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

// Alguns títulos dos índices de trapaças só têm o Title ID no lugar do nome.
bool HasName(const mil::CatalogEntry* entry) {
    return entry->name.size() < 15 || entry->name.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos;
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
            std::stable_partition(entries.begin(), entries.end(), HasName);
            break;
        case SortMode::ZA:
            std::stable_sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) { return LessByName(b, a); });
            std::stable_partition(entries.begin(), entries.end(), HasName);
            break;
        case SortMode::Installed: {
            CatalogStore& store = CatalogStore::instance();
            entries.erase(std::remove_if(entries.begin(), entries.end(),
                                         [&store](const auto* entry) { return !store.isInstalled(*entry); }),
                          entries.end());
            std::stable_sort(entries.begin(), entries.end(), LessByName);
            break;
        }
        case SortMode::Owned: {
            CatalogStore& store = CatalogStore::instance();
            entries.erase(std::remove_if(entries.begin(), entries.end(),
                                         [&store](const auto* entry) { return store.installedTitleFor(*entry) == nullptr; }),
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

constexpr float kAboutWidth = 720;
constexpr float kMenuPanel = 574;      // painel do menu inicial, no alto
constexpr float kListPanel = 700;      // painel das listas
constexpr float kDownloadsPanel = 470; // painel vermelho dos downloads

std::string Digits(std::size_t value) { return std::to_string(value); }

brls::Box* Absolute(brls::Box* box, float left, float top, float width) {
    box->setPositionType(brls::PositionType::ABSOLUTE);
    box->setPositionLeft(left);
    box->setPositionTop(top);
    if (width > 0) {
        box->setWidth(width);
    }
    return box;
}

brls::Box* MakePage() {
    auto* page = new brls::Box(brls::Axis::ROW);
    page->setGrow(1);
    return page;
}

brls::Box* MakeHeading(const std::string& title, int count) {
    auto* row = new brls::Box(brls::Axis::ROW);
    row->setAlignItems(brls::AlignItems::CENTER);
    auto* lamp = new StatusLamp(76);
    lamp->setMarginRight(20);
    row->addView(lamp);
    auto* text = MakeTitle(title, 42, palette::text);
    text->setShrink(1);
    row->addView(text);
    if (count >= 0) {
        auto* badge = MakeChip(Digits(static_cast<std::size_t>(count)), palette::red, palette::white);
        badge->setMarginLeft(16);
        row->addView(badge);
    }
    return row;
}

brls::ScrollingFrame* MakeVerticalScroller(brls::View* content) {
    auto* scroller = new brls::ScrollingFrame();
    scroller->setGrow(1);
    scroller->setScrollingIndicatorVisible(false);
    scroller->setContentView(content);
    return scroller;
}

// Lista que cria as linhas aos poucos, conforme a rolagem chega perto do fim: as
// de trapaças têm milhares de jogos e criar tudo de uma vez pesaria na memória.
class GrowingList : public brls::Box {
public:
    GrowingList() : brls::Box(brls::Axis::COLUMN) {}
    ~GrowingList() override { *alive_ = false; }

    void setSource(std::size_t count, std::function<brls::View*(std::size_t)> makeRow) {
        count_ = count;
        makeRow_ = std::move(makeRow);
        grow();
    }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override {
        brls::Box::draw(vg, x, y, width, height, style, ctx);
        if (next_ < count_ && !pending_ && y + height < brls::Application::contentHeight * 2.5f) {
            // Fora do desenho: a árvore de vistas não pode mudar no meio dele.
            pending_ = true;
            brls::sync([this, alive = alive_]() {
                if (*alive) {
                    pending_ = false;
                    grow();
                }
            });
        }
    }

private:
    void grow() {
        constexpr std::size_t kStep = 40;
        for (const std::size_t end = std::min(count_, next_ + kStep); next_ < end; ++next_) {
            addView(makeRow_(next_));
        }
    }

    std::size_t count_ = 0;
    std::size_t next_ = 0;
    std::function<brls::View*(std::size_t)> makeRow_;
    bool pending_ = false;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

// Fundo da tela, na cor do tema.
class Backdrop : public brls::Box {
public:
    Backdrop() : brls::Box(brls::Axis::COLUMN) {}
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, width, height);
        nvgFillColor(vg, a(palette::background()));
        nvgFill(vg);
        brls::Box::draw(vg, x, y, width, height, style, ctx);
    }
};

// Opção de ordenação: a escolhida fica amarela, a em foco vermelha.
class SortButton : public SlantBox {
public:
    SortButton(const std::string& text, bool selected, std::function<void()> onClick)
        : SlantBox(brls::Axis::ROW, palette::clear), selected_(selected) {
        setHeight(42);
        setPadding(0, 9, 0, 9);  // com as seis opções, a barra ainda cabe sobre a figura
        setAlignItems(brls::AlignItems::CENTER);
        setShrink(0);
        setFocusable(true);
        label_ = MakeLabel(text, 19, palette::text);
        addView(label_);
        registerClickAction([onClick](brls::View*) {
            onClick();
            return true;
        });
        addGestureRecognizer(new brls::TapGestureRecognizer(this));
        repaint();
    }
    void onFocusGained() override {
        SlantBox::onFocusGained();
        repaint();
    }
    void onFocusLost() override {
        SlantBox::onFocusLost();
        repaint();
    }

private:
    void repaint() {
        setBackground(isFocused() ? palette::red : selected_ ? palette::yellow : palette::clear);
        label_->setRole(isFocused() ? palette::white : selected_ ? palette::black : palette::text);
    }
    ThemedLabel* label_;
    bool selected_;
};

// Rolagem que devolve o foco ao cabeçalho fixo: o ScrollingFrame do borealis
// prende o foco na primeira linha ao apertar para cima no topo do conteúdo.
class StickyScroller : public brls::ScrollingFrame {
public:
    brls::View* getParentNavigationDecision(brls::View* from, brls::View* newFocus, brls::FocusDirection direction) override {
        if (!newFocus && direction == brls::FocusDirection::UP && from && from->getParent() == this &&
            getContentOffsetY() <= 0.01f) {
            return brls::Box::getParentNavigationDecision(from, newFocus, direction);
        }
        return brls::ScrollingFrame::getParentNavigationDecision(from, newFocus, direction);
    }
};

std::string StateLabel(const DownloadItem& item) {
    switch (item.state) {
        case DownloadState::Pending:
            return "Aguardando. Toque para baixar.";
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

// Guarda o foco enquanto a página é trocada: o borealis continua desenhando a vista
// em foco, que não pode ser apagada. Fora disso, os direcionais não chegam nela.
class FocusAnchor : public brls::Box {
public:
    FocusAnchor() {
        setPositionType(brls::PositionType::ABSOLUTE);
        setWidth(1);
        setHeight(1);
        setFocusable(true);
        setHideHighlight(true);
    }
    brls::View* getDefaultFocus() override { return armed ? this : nullptr; }
    bool armed = true;
};

MainActivity::~MainActivity() {
    *alive_ = false;
    if (downloadsListener_ != 0) {
        DownloadManager::instance().removeListener(downloadsListener_);
    }
}

brls::View* MainActivity::createContentView() {
    root_ = new Backdrop();
    root_->setWidth(brls::View::AUTO);
    anchor_ = new FocusAnchor();
    root_->addView(anchor_);

    content_ = new brls::Box(brls::Axis::COLUMN);
    content_->setGrow(1);
    root_->addView(content_);

    bar_ = new HubBottomBar();
    root_->addView(bar_);

    // L/R: atalho entre as páginas, sem dica na barra. O caminho principal é o menu
    // inicial; as dicas eram da época das abas no topo.
    root_->registerAction("Anterior", brls::BUTTON_LB, [this](brls::View*) {
        cyclePage(-1);
        return true;
    }, true);
    root_->registerAction("Próxima", brls::BUTTON_RB, [this](brls::View*) {
        cyclePage(1);
        return true;
    }, true);
    root_->registerAction("Buscar", brls::BUTTON_Y, [this](brls::View*) {
        openSearch();
        return true;
    });
    root_->registerAction("Ordem", brls::BUTTON_RT, [this](brls::View*) {
        cycleSort(1);
        return true;
    }, true);  // oculto na barra inferior (os textos não cabiam)
    root_->registerAction("Ordem anterior", brls::BUTTON_LT, [this](brls::View*) {
        cycleSort(-1);
        return true;
    }, true);
    root_->registerAction("Downloads", brls::BUTTON_X, [this](brls::View*) {
        showPage(Page::Downloads);
        return true;
    });
    registerBack(anchor_);
    // Mesma função da lâmpada, para o modo dock (sem toque).
    root_->registerAction("Tema", brls::BUTTON_RSB, [](brls::View*) {
        theme::Toggle();
        return true;
    }, true);
    return root_;
}

void MainActivity::onContentAvailable() {
    content_->addView(buildMessage("Carregando catálogo...", "Buscando as traduções mais recentes."));
    downloadsListener_ = DownloadManager::instance().addListener([this]() {
        refreshStatus();
        if (page_ == Page::Downloads) {
            refreshDownloadsPage();
        }
    });
    CatalogStore::instance().loadAsync([this](bool ok, const std::string& message) {
        diag::Step(ok ? "catálogo pronto; montando a tela inicial" : "catálogo indisponível: " + message);
        loaded_ = ok;
        if (!ok) {
            clearContent();
            content_->addView(buildMessage("Não foi possível carregar o catálogo", message));
            return;
        }
#if !defined(__SWITCH__)
        // Só no PC: confere se cada link de download do catálogo responde.
        if (std::getenv("MIL_HUB_CHECK_LINKS")) {
            RunHeavy([]() {
                CatalogStore& store = CatalogStore::instance();
                int failures = 0;
                for (const auto& entry : store.catalog().entries) {
                    std::vector<mil::CatalogEntry> targets;
                    if (mil::EntryHasVariants(entry)) {
                        for (const auto* variant : mil::CollectAllVariants(entry)) {
                            targets.push_back(mil::ResolveEntryForVariant(entry, variant));
                        }
                    } else {
                        targets.push_back(entry);
                    }
                    for (const auto& target : targets) {
                        mil::HttpDownloadInfo info;
                        std::string error;
                        const std::string url = store.resolveDownloadUrl(target);
                        const bool ok = !url.empty() && mil::HttpGetDownloadInfo(url, info, error);
                        failures += ok ? 0 : 1;
                        std::printf("LINK %s %s %s %llu %s\n", ok ? "ok" : "FALHA", entry.id.c_str(), target.packageVersion.c_str(),
                                    static_cast<unsigned long long>(info.contentLength), error.c_str());
                        std::fflush(stdout);
                    }
                }
                std::printf("LINKS FIM falhas=%d\n", failures);
                std::fflush(stdout);
            });
        }
#endif
        // Página inicial alternativa, usada pelas capturas automáticas no PC.
        const char* start = std::getenv("MIL_HUB_START_PAGE");
        const std::string startPage = start ? start : "";
        showPage(startPage == "downloads" ? Page::Downloads : startPage == "translations" ? Page::Translations : startPage == "mods" ? Page::Mods : startPage == "cheats" ? Page::Cheats : startPage == "saves" ? Page::Saves : startPage == "about" ? Page::About : Page::Home);
        if (const char* open = std::getenv("MIL_HUB_OPEN_DETAILS")) {
            OpenDetails(open);
        }
        if (ok) {
            updater::CheckAsync([](const updater::UpdateInfo& info) { OfferUpdate(info); });
        }
    });
    refreshStatus();
}

void MainActivity::refreshStatus() {
    const std::size_t active = DownloadManager::instance().activeCount();
    auto item = menu_.find(Page::Downloads);
    if (item != menu_.end()) {
        item->second->setBadge(active > 0 ? Digits(active) : "");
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

void MainActivity::clearContent() {
    // O foco não pode ficar numa vista que vai ser apagada: o borealis continua
    // desenhando o destaque dela (travava ao abrir Trapaças/Saves, cuja tela de
    // "Carregando..." não tem nada focável para receber o foco).
    for (brls::View* v = brls::Application::getCurrentFocus(); v; v = v->hasParent() ? v->getParent() : nullptr) {
        if (v == content_) {
            anchor_->armed = true;
            brls::Application::giveFocus(anchor_);
            break;
        }
    }
    menu_.clear();
    preview_ = {};
    downloadsLamp_ = nullptr;
    downloadsPercent_ = nullptr;
    content_->clearViews();
}

void MainActivity::cycleSort(int delta) {
    std::vector<SortMode> modes;
    if (page_ == Page::Translations || page_ == Page::Mods) {
        modes = {SortMode::Recent, SortMode::Oldest, SortMode::AZ, SortMode::ZA, SortMode::Installed, SortMode::Owned};
    } else if ((page_ == Page::Cheats || page_ == Page::Saves) && CatalogStore::instance().extrasLoaded()) {
        modes = {SortMode::AZ, SortMode::ZA, SortMode::Installed, SortMode::Owned};
    } else {
        return;
    }
    const SortMode current = sortFor(page_);
    std::size_t index = 0;
    for (std::size_t i = 0; i < modes.size(); ++i) {
        if (modes[i] == current) {
            index = i;
        }
    }
    index = (index + modes.size() + static_cast<std::size_t>(delta + static_cast<int>(modes.size()))) % modes.size();
    sort_[page_] = modes[index];
    showPage(page_);
    if (selectedSort_) {
        brls::Application::giveFocus(selectedSort_);
    }
}

void MainActivity::showPage(Page page) {
    if (!loaded_ && page != Page::About && page != Page::Downloads) {
        return;
    }
    if (!isTopActivity() && !content_->getChildren().empty()) {
        // Com outra tela por cima, o borealis guarda um ponteiro para o foco desta
        // página; recriá-la agora o deixaria solto. Monta quando ela sair.
        std::shared_ptr<bool> alive = alive_;
        brls::delay(150, [this, alive, page]() {
            if (*alive) {
                showPage(page);
            }
        });
        return;
    }
    const Page previous = page_;
    clearContent();
    page_ = page;
    downloadsList_ = nullptr;
    clearButton_ = nullptr;
    selectedSort_ = nullptr;
    downloadRows_.clear();
    CancelPendingImages();
    // (conteúdo já limpo em clearContent)
    CatalogStore& store = CatalogStore::instance();
    brls::View* view = nullptr;
    const auto emptyText = [this, page]() {
        const SortMode mode = sortFor(page);
        return std::string(mode == SortMode::Installed ? "Nada instalado nesta aba."
                           : mode == SortMode::Owned   ? "Nenhum item para os jogos do seu console."
                                                       : "Nada encontrado.");
    };
    switch (page) {
        case Page::Home:
            view = buildHome();
            break;
        case Page::Translations:
            view = buildList("Traduções", "", SortEntries(store.bySection(mil::ContentSection::Translations), sortFor(page)),
                             buildSortBar(true), emptyText());
            break;
        case Page::Mods:
            view = buildList("Modificações", "", SortEntries(store.bySection(mil::ContentSection::ModsTools), sortFor(page)),
                             buildSortBar(true), emptyText());
            break;
        case Page::Cheats:
        case Page::Saves:
            view = buildExtras(page);
            break;
        case Page::Search:
            view = buildList("Busca", "Resultados para \"" + searchQuery_ + "\"", store.search(searchQuery_), nullptr,
                             "Nada encontrado.");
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
    if (page != Page::Home) {
        registerBack(view);
    }
    content_->addView(view);
    bar_->refreshStorage();
    refreshStatus();
    diag::Step("página " + std::to_string(static_cast<int>(page)) + " montada");
    // De volta ao menu, o foco fica na opção de onde se veio.
    auto origin = menu_.find(previous);
    anchor_->armed = false;
    brls::Application::giveFocus(origin != menu_.end() ? static_cast<brls::View*>(origin->second) : content_);
    brls::Application::getGlobalHintsUpdateEvent()->fire();
}

void MainActivity::showPageSoon(Page page) {
    // Fora do clique: a página, com a vista que recebeu o toque, é apagada.
    std::shared_ptr<bool> alive = alive_;
    brls::sync([this, alive, page]() {
        if (*alive) {
            showPage(page);
        }
    });
}

void MainActivity::registerBack(brls::View* view) {
    view->registerAction("Início", brls::BUTTON_B, [this](brls::View*) {
        showPageSoon(Page::Home);
        return true;
    });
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

void MainActivity::showPreview(const mil::CatalogEntry& entry, const std::string& label) {
    if (!preview_.art) {
        return;
    }
    preview_.entryId = entry.id;
    ShowEntryArt(preview_.art, entry);
    if (preview_.label) {
        preview_.label->setText(label);
    }
    if (preview_.title) {
        preview_.title->setTitle(comic::Shorten(entry.name, 34));
    }
    preview_.fullName->setText(entry.name);
    preview_.fullName->setVisibility(!preview_.title && entry.name.size() > 38 ? brls::Visibility::VISIBLE
                                                                               : brls::Visibility::GONE);
    const std::string& intro = !entry.introPtBr.empty() ? entry.introPtBr : entry.intro;
    preview_.intro->setText(comic::Shorten(intro, 125));
    preview_.intro->setVisibility(intro.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
    preview_.meta->setText(EntrySubtitle(entry));
    static_cast<ThemedLabel*>(preview_.installed->getChildren().front())
        ->setText(entry.section == mil::ContentSection::SaveGames ? "Aplicado" : "Instalado");
    preview_.installed->setVisibility(CatalogStore::instance().isInstalled(entry) ? brls::Visibility::VISIBLE
                                                                                  : brls::Visibility::GONE);
}

// Faixa com o resumo do item em foco e o botão de detalhes.
brls::Box* MainActivity::buildPreview(float left, float width) {
    auto* box = new SlantBox(brls::Axis::COLUMN, palette::panel);
    box->setPadding(16, 44, 16, 48);
    box->setWidth(width);
    box->setPositionType(brls::PositionType::ABSOLUTE);
    box->setPositionLeft(left);
    preview_.fullName = MakeLabel("", 23, palette::accent, true);
    preview_.fullName->setMarginBottom(4);
    box->addView(preview_.fullName);
    preview_.intro = MakeLabel("", 21, palette::text, true);
    preview_.intro->setLineHeight(1.25f);
    preview_.intro->setMarginBottom(12);
    box->addView(preview_.intro);
    auto* row = new brls::Box(brls::Axis::ROW);
    row->setAlignItems(brls::AlignItems::CENTER);
    auto* details = new PillButton("Ver detalhes", true, [this]() {
        if (!preview_.entryId.empty()) {
            OpenDetails(preview_.entryId);
        }
    });
    details->setMarginRight(16);
    row->addView(details);
    preview_.installed = MakeChip("Instalado", palette::ok, palette::okText);
    row->addView(preview_.installed);
    preview_.meta = MakeLabel("", 19, palette::muted);
    preview_.meta->setShrink(1);
    row->addView(preview_.meta);
    box->addView(row);
    return box;
}

brls::View* MainActivity::buildHome() {
    CatalogStore& store = CatalogStore::instance();
    auto* page = MakePage();
    preview_.art = new ArtView(kMenuPanel - kPageHeight * kSlant, 1280 - kMenuPanel + kPageHeight * kSlant);
    page->addView(preview_.art);
    page->addView(new SidePanel(kMenuPanel, false));

    // ---------- Menu
    auto* left = new brls::Box(brls::Axis::COLUMN);
    left->setWidth(kMenuPanel + 40);
    auto* brand = MakeHeading("", -1);
    static_cast<TitleLabel*>(brand->getChildren().back())->setText("MIL Hub");  // o nome não vai em maiúsculas
    brand->setMarginLeft(36);
    brand->setMarginTop(16);
    brand->setMarginBottom(20);
    left->addView(brand);
    for (const auto& [target, title] : kTabs) {
        if (target == Page::Home) {
            continue;
        }
        const Page destination = target;
        auto* item = new BandItem(title, {82, 52, 48, 74, 96, kMenuPanel, 612, palette::red, palette::white},
                                  [this, destination]() { showPageSoon(destination); });
        if (target == Page::Translations) {
            item->setBadge(Digits(store.bySection(mil::ContentSection::Translations).size()));
        } else if (target == Page::Mods) {
            item->setBadge(Digits(store.bySection(mil::ContentSection::ModsTools).size()));
        }
        menu_[target] = item;
        left->addView(item);
    }
    page->addView(left);

    // ---------- Destaque e fileiras
    auto* right = new brls::Box(brls::Axis::COLUMN);
    right->setGrow(1);
    const auto featured = store.featured();
    auto* hero = new brls::Box(brls::Axis::COLUMN);
    hero->setAlignItems(brls::AlignItems::FLEX_START);
    hero->setMarginTop(20);
    hero->setHeight(430);
    auto* labelBox = new SlantBox(brls::Axis::ROW, palette::yellow);
    labelBox->setPadding(3, 18, 4, 18);
    labelBox->setMarginLeft(86);
    preview_.label = MakeLabel("Destaque", 20, palette::black);
    labelBox->addView(preview_.label);
    hero->addView(labelBox);
    auto* titleBox = new SlantBox(brls::Axis::ROW, palette::panel);
    titleBox->setPadding(8, 26, 6, 26);
    titleBox->setMarginLeft(76);
    preview_.title = MakeTitle("", 36, palette::text);
    titleBox->addView(preview_.title);
    hero->addView(titleBox);
    auto* info = buildPreview(0, 560);
    info->setPositionType(brls::PositionType::RELATIVE);
    info->setMarginLeft(48);
    hero->addView(info);
    right->addView(hero);

    auto* rows = new brls::Box(brls::Axis::COLUMN);
    const auto addRow = [this, rows](const std::string& title, const Entries& entries) {
        if (entries.empty()) {
            return;
        }
        auto* row = new brls::Box(brls::Axis::COLUMN);
        row->setHeight(210);
        row->setAlignItems(brls::AlignItems::STRETCH);
        auto* tag = new brls::Box(brls::Axis::ROW);
        tag->setMarginLeft(28);
        tag->setMarginTop(24);
        auto* slab = new SlantBox(brls::Axis::ROW, palette::yellow);
        slab->setPadding(5, 20, 4, 20);
        slab->addView(MakeTitle(title, 25, palette::black));
        tag->addView(slab);
        row->addView(tag);
        auto* scroller = new brls::HScrollingFrame();
        scroller->setHeight(ThumbCard::kHeight + 8);
        scroller->setScrollingIndicatorVisible(false);
        scroller->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);
        auto* strip = new brls::Box(brls::Axis::ROW);
        strip->setPadding(4, 40, 4, 8);
        for (const auto* entry : entries) {
            strip->addView(new ThumbCard(*entry, [this, entry, title]() { showPreview(*entry, title); }));
        }
        scroller->setContentView(strip);
        row->addView(scroller);
        rows->addView(row);
    };
    addRow("Para os seus jogos", store.forInstalledGames());
    addRow("Novidades", store.recent(12));
    Entries translations = store.bySection(mil::ContentSection::Translations);
    if (translations.size() > 16) {
        translations.resize(16);
    }
    addRow("Traduções", translations);
    addRow("Modificações", store.bySection(mil::ContentSection::ModsTools));
    auto* scroller = new brls::ScrollingFrame();
    scroller->setGrow(1);
    scroller->setScrollingIndicatorVisible(false);
    scroller->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);  // uma fileira por vez
    scroller->setContentView(rows);
    right->addView(scroller);
    right->setDefaultFocusedIndex(1);
    page->addView(right);

    if (!featured.empty()) {
        const mil::CatalogEntry* first = featured.front();
        showPreview(*first, "Destaque");
        for (auto& [target, item] : menu_) {
            item->setOnFocus([this, first]() { showPreview(*first, "Destaque"); });
        }
    } else {
        hero->setVisibility(brls::Visibility::INVISIBLE);
    }
    return page;
}

SortMode MainActivity::sortFor(Page page) const {
    auto it = sort_.find(page);
    if (it != sort_.end()) {
        return it->second;
    }
    if (page == Page::Cheats || page == Page::Saves) {
        // São milhares de jogos: abre nos que estão no console, se houver algum.
        const auto section = page == Page::Cheats ? mil::ContentSection::Cheats : mil::ContentSection::SaveGames;
        return CatalogStore::instance().extrasForInstalledGames(section).empty() ? SortMode::AZ : SortMode::Owned;
    }
    return SortMode::Recent;  // catálogo: novidades primeiro
}

brls::View* MainActivity::buildSortBar(bool withDates) {
    auto* bar = new SlantBox(brls::Axis::ROW, palette::panel);
    bar->setAlignItems(brls::AlignItems::CENTER);
    bar->setPadding(0, 14, 0, 14);
    const auto key = [bar](brls::ControllerButton button) {
        auto* label = MakeLabel(brls::Hint::getKeyIcon(button), 26, palette::text);
        label->setMargins(0, 6, 0, 6);
        bar->addView(label);
    };
    key(brls::BUTTON_LT);
    struct Option {
        SortMode mode;
        const char* text;
        bool needsDates;  // trapaças e saves não têm datas
    };
    static const Option kOptions[] = {{SortMode::Recent, "Recentes", true},
                                      {SortMode::Oldest, "Antigos", true},
                                      {SortMode::AZ, "A–Z", false},
                                      {SortMode::ZA, "Z–A", false},
                                      {SortMode::Installed, "Instalados", false},
                                      {SortMode::Owned, "Possuídos", false}};
    const SortMode current = sortFor(page_);
    for (const auto& option : kOptions) {
        if (option.needsDates && !withDates) {
            continue;
        }
        const SortMode mode = option.mode;
        auto* button = new SortButton(option.text, mode == current, [this, mode]() {
            sort_[page_] = mode;
            // Fora do clique: a página (e este botão) é recriada.
            std::shared_ptr<bool> alive = alive_;
            brls::sync([this, alive]() {
                if (!*alive) {
                    return;
                }
                showPage(page_);
                if (selectedSort_) {
                    brls::Application::giveFocus(selectedSort_);  // foco fica na opção escolhida
                }
            });
        });
        if (mode == current) {
            selectedSort_ = button;
        }
        bar->addView(button);
    }
    key(brls::BUTTON_RT);
    return bar;
}

brls::View* MainActivity::buildList(const std::string& title, const std::string& hint, const Entries& entries,
                                    brls::View* sortBar, const std::string& emptyText) {
    auto* page = MakePage();
    const float artLeft = kListPanel - kPageHeight * kSlant;
    preview_.art = new ArtView(artLeft, 1280 - artLeft);
    page->addView(preview_.art);
    page->addView(new SidePanel(kListPanel, false));

    auto* left = new brls::Box(brls::Axis::COLUMN);
    // A rolagem corta o que passa da coluna: ela cobre o painel todo, para a faixa
    // chegar à borda, e a margem devolve o espaço à coluna da direita.
    left->setWidth(kListPanel);
    left->setMarginRight(600 - kListPanel);
    auto* heading = MakeHeading(title, static_cast<int>(entries.size()));
    heading->setMargins(14, 0, 8, 36);
    left->addView(heading);
    if (!hint.empty()) {
        auto* hintLabel = MakeLabel(hint, 18, palette::muted, true);
        hintLabel->setMargins(0, 0, 8, 42);
        hintLabel->setWidth(520);
        left->addView(hintLabel);
    }
    if (entries.empty()) {
        auto* empty = MakeLabel(emptyText, 21, palette::muted, true);
        empty->setMargins(16, 0, 0, 42);
        empty->setWidth(500);
        left->addView(empty);
    } else {
        auto* list = new GrowingList();
        list->setPadding(12, 0, 24, 0);
        list->setSource(entries.size(), [this, entries](std::size_t index) -> brls::View* {
            const mil::CatalogEntry* entry = entries[index];
            const std::string id = entry->id;
            auto* row = new BandItem(entry->name, {54, 42, 28, 35, 70, kListPanel, 590, palette::yellow, palette::black},
                                     [id]() { OpenDetails(id); });
            row->setMark(CatalogStore::instance().isInstalled(*entry));
            row->setOnFocus([this, entry]() { showPreview(*entry, ""); });
            return row;
        });
        auto* scroller = new brls::ScrollingFrame();
        scroller->setGrow(1);
        scroller->setScrollingIndicatorVisible(false);
        scroller->setScrollingBehavior(brls::ScrollingBehavior::CENTERED);
        scroller->setContentView(list);
        left->addView(scroller);
    }
    page->addView(left);

    auto* right = new brls::Box(brls::Axis::COLUMN);
    right->setGrow(1);
    if (sortBar) {
        auto* line = new brls::Box(brls::Axis::ROW);
        line->setJustifyContent(brls::JustifyContent::FLEX_END);
        line->setMargins(20, 14, 0, 0);
        line->addView(sortBar);
        right->addView(line);
    }
    if (!entries.empty()) {
        auto* info = buildPreview(16, 640);
        info->setPositionBottom(34);
        right->addView(info);
        showPreview(*entries.front(), "");
    }
    page->addView(right);
    return page;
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
                clearContent();
                content_->addView(buildMessage("Não foi possível carregar os índices", message));
            }
        });
        return buildMessage("Carregando " + what + "...", "O índice tem milhares de jogos; a primeira carga pode levar alguns segundos.");
    }
    std::vector<const mil::CatalogEntry*> all;
    for (const auto& entry : cheats ? store.cheatEntries() : store.saveEntries()) {
        all.push_back(&entry);
    }
    const SortMode mode = sortFor(page);
    const std::string total = std::to_string(all.size());
    std::string hint;
    if (mode == SortMode::Owned) {
        hint = "Só os seus jogos. A–Z mostra todos os " + total + " com " + what + ".";
    } else if (mode != SortMode::Installed) {
        hint = "Todos os jogos com " + what + ". Use Buscar (Y) para ir direto a um deles.";
    }
    // Sem datas nestes índices: A–Z, Z–A, Instalados, Possuídos.
    return buildList(cheats ? "Trapaças" : "Saves", hint, SortEntries(std::move(all), mode), buildSortBar(false),
                     mode == SortMode::Installed
                         ? std::string("Nenhum ") + (cheats ? "pacote de trapaças instalado." : "save aplicado.")
                     : mode == SortMode::Owned ? "Nenhum jogo do seu console tem " + what + "."
                                               : "Nada encontrado.");
}

brls::View* MainActivity::buildDownloads() {
    auto* page = MakePage();
    page->addView(new SidePanel(kDownloadsPanel, true));
    auto* left = new brls::Box(brls::Axis::COLUMN);
    left->setWidth(kDownloadsPanel);
    downloadsLamp_ = new LampView(500);
    downloadsLamp_->setMargins(26, 0, 0, 34);
    left->addView(downloadsLamp_);
    auto* percent = new SlantBox(brls::Axis::ROW, palette::black);
    percent->setPadding(12, 34, 8, 34);
    downloadsPercent_ = MakeTitle("", 72, palette::yellow);
    percent->addView(downloadsPercent_);
    left->addView(Absolute(percent, 176, 510, 0));
    page->addView(left);

    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPadding(8, 36, 30, 14);
    auto* header = new brls::Box(brls::Axis::ROW);
    header->setAlignItems(brls::AlignItems::CENTER);
    header->setMargins(18, 36, 6, 30);
    header->setShrink(0);
    header->addView(MakeTitle("Downloads", 42, palette::text));
    auto* spacer = new brls::Box();
    spacer->setGrow(1);
    header->addView(spacer);
    auto* clear = new PillButton("Limpar concluídos", false, []() { DownloadManager::instance().clearFinished(); });
    clearButton_ = clear;
    header->addView(clear);
    downloadsList_ = new brls::Box(brls::Axis::COLUMN);
    downloadRows_.clear();
    column->addView(downloadsList_);
    refreshDownloadsPage();
    if (downloadRows_.empty() && downloadsDirty_) {
        rebuildDownloadRows(DownloadManager::instance().snapshot());  // ainda não está na tela: seguro
        downloadsDirty_ = false;
    }
    auto* right = new brls::Box(brls::Axis::COLUMN);
    right->setGrow(1);
    right->addView(header);
    auto* scroller = new StickyScroller();
    scroller->setGrow(1);
    scroller->setScrollingIndicatorVisible(false);
    scroller->setContentView(column);
    right->addView(scroller);
    page->addView(right);
    return page;
}

bool MainActivity::isTopActivity() const {
    const auto stack = brls::Application::getActivitiesStack();
    return !stack.empty() && stack.back() == this;
}

void MainActivity::onResume() {
    // Voltando de outra tela: o borealis devolve o foco salvo logo depois deste
    // método; só então é seguro recriar a lista.
    if (downloadsDirty_) {
        retryDownloadsRefresh();
    }
}

void MainActivity::retryDownloadsRefresh() {
    // A tela de cima só sai da pilha ao fim da animação: tenta de novo até lá.
    std::shared_ptr<bool> alive = alive_;
    brls::delay(150, [this, alive]() {
        if (!*alive || page_ != Page::Downloads || !downloadsDirty_) {
            return;
        }
        if (isTopActivity()) {
            refreshDownloadsPage();
        } else if (brls::Application::getActivitiesStack().size() > 1) {
            retryDownloadsRefresh();
        }
    });
}

namespace {
bool IsInside(brls::View* view, brls::View* ancestor) {
    for (; view; view = view->getParent()) {
        if (view == ancestor) {
            return true;
        }
    }
    return false;
}

Role StateColor(const DownloadItem& item) {
    return item.state == DownloadState::Failed ? palette::danger
           : item.state == DownloadState::Done ? palette::ok
                                               : palette::muted;
}

constexpr float kTrackWidth = 480;
}  // namespace

void MainActivity::rebuildDownloadRows(const std::vector<DownloadItem>& items) {
    // Tira o foco da lista antes de apagar as linhas (o foco numa linha apagada
    // derrubava o app ao baixar com esta aba aberta).
    brls::View* focus = brls::Application::getCurrentFocus();
    std::uint64_t focusedId = 0;
    const bool focusInList = IsInside(focus, downloadsList_);
    if (focusInList) {
        for (const auto& row : downloadRows_) {
            if (IsInside(focus, row.row)) {
                focusedId = row.id;
            }
        }
        if (clearButton_) {
            brls::Application::giveFocus(clearButton_);
        }
    }
    downloadsList_->clearViews();
    downloadRows_.clear();
    if (items.empty()) {
        downloadsList_->addView(MakeLabel("Nenhum download ainda. Escolha uma tradução e toque em Instalar.", 21, palette::muted));
        return;
    }
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
        const DownloadItem& item = *it;
        DownloadRow refs;
        refs.id = item.id;
        auto* row = new SlantBox(brls::Axis::ROW, palette::panel);
        row->setAlignItems(brls::AlignItems::CENTER);
        row->setPadding(12, 34, 12, 34);
        row->setMarginBottom(10);
        row->setFocusable(true);
        refs.row = row;

        if (item.kind != JobKind::HubUpdate) {
            auto* image = new SlantImage();
            image->setWidth(150);
            image->setHeight(84);
            image->setMarginRight(18);
            image->setUrl(item.coverUrl, 160, 90);
            row->addView(image);
        }

        auto* texts = new brls::Box(brls::Axis::COLUMN);
        texts->setGrow(1);
        texts->setShrink(1);
        texts->addView(MakeLabel(item.detail.empty() ? item.name : item.name + "  —  " + item.detail, 22, palette::text));
        refs.status = MakeLabel(StateLabel(item), 18, StateColor(item));
        refs.status->setMarginTop(4);
        texts->addView(refs.status);
        refs.track = new SlantBox(brls::Axis::ROW, palette::surfaceStrong);
        refs.track->setHeight(10);
        refs.track->setWidth(kTrackWidth);
        refs.track->setMarginTop(8);
        refs.fill = new SlantBox(brls::Axis::ROW, palette::accent);
        refs.fill->setHeight(10);
        refs.track->addView(refs.fill);
        texts->addView(refs.track);
        row->addView(texts);

        // A ação é decidida na hora do toque, pelo estado atual do item: assim a
        // linha não precisa ser recriada quando o estado muda.
        const std::uint64_t id = item.id;
        row->registerAction("OK", brls::BUTTON_A, [id](brls::View*) {
            DownloadManager& manager = DownloadManager::instance();
            for (const DownloadItem& current : manager.snapshot()) {
                if (current.id != id) {
                    continue;
                }
                const bool active = current.state == DownloadState::Queued || current.state == DownloadState::Downloading;
                if (current.kind == JobKind::HubUpdate) {
                    if (current.state == DownloadState::Pending) {
                        manager.start(id);
                    } else if (current.state == DownloadState::Done) {
                        updater::RestartToApply();
                    } else if (current.state == DownloadState::Failed || current.state == DownloadState::Cancelled) {
                        updater::CheckAsync([](const updater::UpdateInfo& info) { OfferUpdate(info); });
                    } else if (active) {
                        manager.cancel(id);
                    }
                } else if (active) {
                    manager.cancel(id);
                } else {
                    OpenDetails(current.entryId);
                }
                break;
            }
            return true;
        });
        downloadsList_->addView(row);
        downloadRows_.push_back(refs);
    }
    if (focusInList) {
        brls::View* target = downloadRows_.front().row;
        for (const auto& row : downloadRows_) {
            if (row.id == focusedId) {
                target = row.row;
            }
        }
        brls::Application::giveFocus(target);
    }
}

void MainActivity::refreshDownloadsPage() {
    if (!downloadsList_) {
        return;
    }
    if (!isTopActivity()) {
        // Outra tela (detalhes, diálogo) por cima guarda um ponteiro para o foco
        // desta; recriar agora o deixaria solto. Atualiza ao voltar.
        downloadsDirty_ = true;
        return;
    }
    downloadsDirty_ = false;
    const auto items = DownloadManager::instance().snapshot();
    bool sameRows = items.size() == downloadRows_.size() && !items.empty();
    for (std::size_t i = 0; sameRows && i < items.size(); ++i) {
        sameRows = downloadRows_[i].id == items[items.size() - 1 - i].id;
    }
    if (!sameRows) {
        rebuildDownloadRows(items);
    }
    float done = 0;
    int active = 0;
    for (std::size_t i = 0; i < downloadRows_.size(); ++i) {
        const DownloadItem& item = items[items.size() - 1 - i];
        DownloadRow& refs = downloadRows_[i];
        refs.status->setText(StateLabel(item));
        refs.status->setRole(StateColor(item));
        const bool running = item.state == DownloadState::Downloading || item.state == DownloadState::Installing;
        refs.track->setVisibility(running ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
        const float fraction = item.totalBytes > 0 ? static_cast<float>(item.downloadedBytes) / item.totalBytes : 0.05f;
        refs.fill->setWidth(kTrackWidth * std::min(1.0f, fraction));
        if (running || item.state == DownloadState::Queued) {
            done += item.state == DownloadState::Installing ? 1.0f
                    : item.state == DownloadState::Queued   ? 0.0f
                                                            : std::min(1.0f, fraction);
            ++active;
        }
    }
    // Lâmpada: média do que está na fila; sem nada baixando, fica acesa.
    downloadsLamp_->setLevel(active > 0 ? std::max(0.02f, done / active) : 1.0f);
    downloadsPercent_->setText(Digits(static_cast<std::size_t>(active > 0 ? 100 * done / active : 0)) + "%");
    downloadsPercent_->getParent()->setVisibility(active > 0 ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
}

void OfferRestart() {
    auto* dialog = new brls::Dialog(
        "Atualização do MIL Hub baixada.\n\nReinicie o app para aplicar. Se preferir continuar agora, ela será "
        "aplicada automaticamente quando você fechar o MIL Hub.");
    dialog->addButton("Reiniciar agora", []() { updater::RestartToApply(); });
    dialog->addButton("Depois", []() {});
    dialog->open();
}

void OfferUpdate(const updater::UpdateInfo& info) {
    DownloadManager::instance().setHubUpdateReadyHandler([]() { OfferRestart(); });
    if (updater::PendingBuild() == info.build) {
        // Já baixada numa sessão anterior: só falta reiniciar.
        DownloadManager::instance().enqueueHubUpdate(info, false);
        OfferRestart();
        return;
    }
    std::string text = "Nova versão do MIL Hub disponível\n\nAtual: " + updater::CurrentLabel() + "\nNova: " + info.version +
                       " (build " + std::to_string(info.build) + ", " + info.commit + ")";
    if (!info.notes.empty()) {
        text += "\n\n" + info.notes;
    }
    text += "\n\nO download segue na aba Downloads enquanto você usa o app.";
    auto* dialog = new brls::Dialog(text);
    dialog->addButton("Atualizar agora", [info]() { DownloadManager::instance().enqueueHubUpdate(info, true); });
    dialog->addButton("Depois", [info]() { DownloadManager::instance().enqueueHubUpdate(info, false); });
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
                                20, palette::text);
        box->addView(title);

        constexpr float kBarWidth = 480.0f;
        auto* track = new SlantBox(brls::Axis::ROW, palette::surfaceStrong);
        track->setWidth(kBarWidth);
        track->setHeight(12);
        track->setMarginTop(18);
        auto* fill = new SlantBox(brls::Axis::ROW, palette::accent);
        fill->setWidth(0);
        fill->setHeight(12);
        track->addView(fill);
        box->addView(track);

        auto* detail = MakeLabel("Preparando pacote...", 18, palette::muted);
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
    auto* page = MakePage();
    page->addView(new SidePanel(kDownloadsPanel, true));
    auto* lamp = new LampView(560);
    lamp->setMargins(44, 26, 0, 24);
    page->addView(lamp);
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setPadding(22, 30, 30, 84);
    column->addView(MakeTitle("Sobre a M.I.L.", 44, palette::accent));
    auto* text = MakeLabel(
        "Criada em março de 2024, a M.I.L. Traduções é formada por um pequeno grupo de pessoas apaixonadas por games, "
        "que se dedicam à tradução como um passatempo e de forma voluntária.\n\n"
        "Todo o trabalho disponibilizado aqui é gratuito e sem fins lucrativos: apenas arquivos de tradução, "
        "modificações, trapaças e saves. Não incentivamos a pirataria.\n\n"
        "miltraducoes.com  •  dsc.gg/miltraducoes",
        21, palette::text, true);
    text->setWidth(kAboutWidth);
    text->setMarginTop(12);
    column->addView(text);

    const forwarder::Status fwd = forwarder::Query();
    if (fwd.backendPresent) {
        auto* card = new SlantBox(brls::Axis::COLUMN, palette::panel);
        card->setWidth(kAboutWidth + 40);
        card->setMarginTop(22);
        card->setMarginLeft(-20);
        card->setPadding(18, 50, 18, 50);

        auto* headerRow = new brls::Box(brls::Axis::ROW);
        headerRow->setAlignItems(brls::AlignItems::CENTER);
        headerRow->addView(MakeLabel("Atalho na tela inicial", 20, palette::text));
        if (fwd.unavailableReason.empty() && fwd.installed && fwd.installedVersion >= fwd.bundledVersion) {
            auto* chipWrap = new brls::Box(brls::Axis::ROW);
            chipWrap->setMarginLeft(12);
            chipWrap->addView(MakeChip("Atalho instalado", palette::ok, palette::okText));
            headerRow->addView(chipWrap);
        }
        card->addView(headerRow);

        const std::string expectedPath = fwd.nroPath.empty() ? "sdmc:/switch/mil_hub/mil_hub.nro" : fwd.nroPath;
        const std::string& currentExe = updater::ExecutablePath();
        if (!currentExe.empty() && currentExe != expectedPath) {
            auto* pathWarn = MakeLabel("O atalho abre " + expectedPath + "; mova o MIL Hub para lá.", 18,
                                       palette::accent, true);
            pathWarn->setWidth(kAboutWidth - 60);
            pathWarn->setMarginTop(8);
            card->addView(pathWarn);
        }

        if (!fwd.unavailableReason.empty()) {
            auto* reason = MakeLabel(fwd.unavailableReason, 18, palette::muted, true);
            reason->setWidth(kAboutWidth - 60);
            reason->setMarginTop(8);
            card->addView(reason);
        } else if (!fwd.installed) {
            auto* desc = MakeLabel(
                "Instale o atalho para abrir o MIL Hub direto do menu do console em modo aplicativo (mais memória que "
                "pelo Álbum). As atualizações automáticas do MIL Hub continuam funcionando sem reinstalar o atalho.",
                18, palette::muted, true);
            desc->setWidth(kAboutWidth - 60);
            desc->setMarginTop(8);
            card->addView(desc);

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(14);
            actions->addView(new PillButton("Instalar atalho na tela inicial", true,
                                            [this]() { startForwarderInstall(false); }));
            card->addView(actions);
        } else if (fwd.installedVersion < fwd.bundledVersion) {
            auto* desc = MakeLabel("Uma versão mais nova do atalho está incluída neste MIL Hub.", 18, palette::muted,
                                   true);
            desc->setWidth(kAboutWidth - 60);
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
                18, palette::muted, true);
            desc->setWidth(kAboutWidth - 60);
            desc->setMarginTop(8);
            card->addView(desc);

            auto* actions = new brls::Box(brls::Axis::ROW);
            actions->setMarginTop(14);
            actions->addView(new PillButton("Remover atalho", false, [this]() { startForwarderUninstall(); }));
            card->addView(actions);
        }
        column->addView(card);
    }

    auto* version = MakeLabel("MIL Hub " + updater::CurrentLabel(), 18, palette::muted);
    version->setMarginTop(24);
    column->addView(version);
    auto* note = MakeLabel(CatalogStore::instance().statusNote(), 18, palette::muted, true);
    note->setWidth(kAboutWidth);
    note->setMarginTop(24);
    column->addView(note);
    page->addView(MakeVerticalScroller(column));
    return page;
}

brls::View* MainActivity::buildMessage(const std::string& title, const std::string& text) {
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setGrow(1);
    column->setJustifyContent(brls::JustifyContent::CENTER);
    column->setAlignItems(brls::AlignItems::CENTER);
    column->addView(MakeTitle(title, 40, palette::text));
    auto* body = MakeLabel(text, 21, palette::muted, true);
    body->setMarginTop(10);
    body->setWidth(800);
    body->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    column->addView(body);
    return column;
}

}  // namespace hub
