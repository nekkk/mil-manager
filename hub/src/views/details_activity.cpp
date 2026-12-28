#include "views/details_activity.hpp"

#include <algorithm>
#include <cctype>

#include "app/services.hpp"
#include "mil/compatibility.hpp"
#include "views/widgets.hpp"

namespace hub {

namespace {

constexpr float kPanel = 740;      // painel de texto, no alto
constexpr float kTextWidth = 570;  // cabe no painel até embaixo
constexpr float kInfoWidth = 212;

const mil::CatalogEntry* FindEntry(const std::string& id) { return CatalogStore::instance().findEntry(id); }

bool IsExtra(const mil::CatalogEntry& entry) {
    return entry.section == mil::ContentSection::Cheats || entry.section == mil::ContentSection::SaveGames;
}

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

std::string Join(const std::vector<std::string>& items, const std::string& separator) {
    std::string out;
    for (const auto& item : items) {
        if (!item.empty()) {
            out += (out.empty() ? "" : separator) + item;
        }
    }
    return out;
}

std::string SaveCategoryLabel(const std::string& category) {
    if (category == "complete") return "Completo";
    if (category == "starter") return "Início de jogo";
    if (category == "unlock" || category == "unlocks") return "Desbloqueios";
    if (category == "progress") return "Progresso";
    if (category == "other" || category.empty()) return "Outros";
    return category;
}

// Linha focável de uma lista de opções (build de trapaça / variante de save).
brls::Box* OptionRow(const std::string& title, const std::string& subtitle, bool highlight, std::function<void()> onClick) {
    auto* row = new SlantBox(brls::Axis::ROW, highlight ? palette::surfaceStrong : palette::surface);
    row->setAlignItems(brls::AlignItems::CENTER);
    row->setPadding(10, 26, 10, 26);
    row->setMarginBottom(8);
    row->setWidth(kTextWidth + 14);
    row->setFocusable(true);
    auto* texts = new brls::Box(brls::Axis::COLUMN);
    texts->setGrow(1);
    texts->setShrink(1);
    texts->addView(MakeLabel(title, 21, palette::text));
    auto* sub = MakeLabel(subtitle, 17, palette::muted);
    sub->setMarginTop(3);
    texts->addView(sub);
    row->addView(texts);
    auto* chip = MakeChip("Seu jogo", palette::yellow, palette::black);
    chip->setVisibility(highlight ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    row->addView(chip);  // sempre a última: a tela pode mostrá-la depois
    row->registerClickAction([onClick](brls::View*) {
        onClick();
        return true;
    });
    row->addGestureRecognizer(new brls::TapGestureRecognizer(row));
    return row;
}

brls::Box* InfoRow(const std::string& label, const std::string& value, Role valueColor = palette::text) {
    auto* row = new brls::Box(brls::Axis::COLUMN);
    row->setWidth(kInfoWidth);
    row->setMarginBottom(8);
    row->setMarginRight(16);
    row->addView(MakeLabel(label, 14, palette::muted));
    auto* text = MakeLabel(value.empty() ? "—" : value, 19, valueColor, true);
    text->setWidth(kInfoWidth);
    text->setLineHeight(1.15f);
    row->addView(text);
    return row;
}

std::string Coalesce(const std::string& a, const std::string& b) { return a.empty() ? b : a; }

class Paper : public brls::Box {
public:
    Paper() : brls::Box(brls::Axis::COLUMN) {}
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, width, height);
        nvgFillColor(vg, a(palette::background()));
        nvgFill(vg);
        brls::Box::draw(vg, x, y, width, height, style, ctx);
    }
};

}  // namespace

// Download em andamento: a lâmpada enche de luz sobre a retícula vermelha.
class DownloadStage : public brls::Box {
public:
    DownloadStage(float left, float width) : brls::Box(brls::Axis::COLUMN) {
        setPositionType(brls::PositionType::ABSOLUTE);
        setPositionLeft(left);
        setPositionTop(0);
        setWidth(width);
        setHeight(kPageHeight);
        lamp_ = new LampView(500);
        lamp_->setMarginTop(26);
        lamp_->setMarginLeft(196);
        addView(lamp_);
        slab_ = new SlantBox(brls::Axis::ROW, palette::black);
        slab_->setPadding(18, 44, 12, 44);
        slab_->setPositionType(brls::PositionType::ABSOLUTE);
        slab_->setPositionRight(24);
        slab_->setPositionBottom(24);
        percent_ = MakeTitle("0%", 104, palette::yellow);
        slab_->addView(percent_);
        addView(slab_);
    }
    // fraction < 0: etapa sem medida (fila, extração, remoção).
    void set(float fraction, bool full) {
        lamp_->setLevel(fraction < 0 ? (full ? 1.0f : 0.02f) : std::max(0.02f, fraction));
        slab_->setVisibility(fraction < 0 ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
        percent_->setText(std::to_string(static_cast<int>(100 * std::max(0.0f, fraction))) + "%");
    }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + height * kSlant, y);
        nvgLineTo(vg, x + width, y);
        nvgLineTo(vg, x + width, y + height);
        nvgLineTo(vg, x, y + height);
        nvgClosePath(vg);
        nvgFillColor(vg, a(palette::red()));
        nvgFill(vg);
        nvgFillPaint(vg, a(comic::Halftone(vg, nvgRGBA(10, 10, 10, 190))));
        nvgFill(vg);
        NVGcolor none = palette::red();
        none.a = 0;
        nvgFillPaint(vg, a(nvgLinearGradient(vg, x, y + height * 0.42f, x + width * 0.3f, y + height, palette::red(), none)));
        nvgFill(vg);
        brls::Box::draw(vg, x, y, width, height, style, ctx);
    }

private:
    LampView* lamp_;
    SlantBox* slab_;
    TitleLabel* percent_;
};

DetailsActivity::DetailsActivity(std::string entryId) : entryId_(std::move(entryId)) {}

DetailsActivity::~DetailsActivity() {
    *alive_ = false;
    if (listener_ != 0) {
        DownloadManager::instance().removeListener(listener_);
    }
}

brls::View* DetailsActivity::createContentView() {
    const mil::CatalogEntry* entry = FindEntry(entryId_);
    auto* root = new Paper();
    if (!entry) {
        root->addView(MakeLabel("Entrada não encontrada.", 22, palette::text));
        return root;
    }
    CatalogStore& store = CatalogStore::instance();

    auto* page = new brls::Box(brls::Axis::ROW);
    page->setGrow(1);
    const float artLeft = kPanel - kPageHeight * kSlant;
    auto* art = new ArtView(artLeft, 1280 - artLeft);
    ShowEntryArt(art, *entry);
    page->addView(art);
    stage_ = new DownloadStage(artLeft, 1280 - artLeft);
    stage_->setVisibility(brls::Visibility::GONE);
    page->addView(stage_);
    page->addView(new SidePanel(kPanel, false));

    // Coluna de texto, com rolagem: o "B Voltar" está na barra de baixo.
    auto* left = new brls::Box(brls::Axis::COLUMN);
    left->setPadding(28, 0, 40, 44);

    auto* chips = new brls::Box(brls::Axis::ROW);
    chips->setWidth(kTextWidth + 40);
    chips->setMarginBottom(8);
    chips->addView(MakeChip(ContentTypeLabel(*entry), palette::yellow, palette::black));
    if (!entry->language.empty()) {
        chips->addView(MakeChip(entry->language, palette::surfaceStrong, palette::text));
    }
    for (const auto& tag : entry->tags) {
        chips->addView(MakeChip(tag, palette::surfaceStrong, palette::text));
    }
    left->addView(chips);
    auto* title = MakeTitle(entry->name, 48, palette::text, true);
    title->setWidth(kTextWidth);
    title->setMarginTop(8);
    left->addView(title);
    auto* author = MakeLabel("por " + Coalesce(entry->author, "M.I.L."), 19, palette::muted);
    author->setMarginTop(6);
    left->addView(author);
    auto* intro = MakeLabel(Coalesce(entry->introPtBr, entry->intro), 22, palette::text, true);
    intro->setWidth(kTextWidth);
    intro->setMarginTop(12);
    left->addView(intro);

    auto* buttons = new brls::Box(brls::Axis::ROW);
    buttons->setWidth(kTextWidth);
    buttons->setMarginTop(20);
    buttons->setAlignItems(brls::AlignItems::CENTER);
    const std::string id = entry->id;
    actionButton_ = new PillButton("Instalar", true, [this, id]() {
        const mil::CatalogEntry* current = FindEntry(id);
        if (!current) {
            return;
        }
        DownloadItem item;
        const bool hasItem = DownloadManager::instance().findForEntry(id, item);
        const bool active = hasItem && (item.state == DownloadState::Queued || item.state == DownloadState::Downloading ||
                                        item.state == DownloadState::Installing);
        if (active) {
            DownloadManager::instance().cancel(item.id);
        } else if (CatalogStore::instance().isInstalled(*current)) {
            DownloadManager::instance().enqueueUninstall(*current);
        } else if (current->section == mil::ContentSection::Cheats) {
            if (const mil::CheatBuildRecord* build = suggestedCheatBuild()) {
                DownloadManager::instance().enqueueCheat(*current, *build);
            }
        } else if (current->section == mil::ContentSection::SaveGames) {
            // Sem save aplicado o botão fica oculto: a escolha é feita na lista de variantes.
        } else if (mil::EntryHasVariants(*current)) {
            // Um arquivo por versão do jogo: instala a que bate com o jogo; senão a lista decide.
            if (const mil::CatalogVariant* variant = suggestedVariant()) {
                DownloadManager::instance().enqueueInstall(*current, variant);
            }
        } else {
            DownloadManager::instance().enqueueInstall(*current);
        }
    });
    // largura mínima vem do padding do botão
    buttons->addView(actionButton_);
    // Situação ao lado do botão (antes ficava embaixo, empurrando o resto).
    statusLabel_ = MakeLabel("", 19, palette::muted, true);
    statusLabel_->setMarginLeft(18);
    statusLabel_->setShrink(1);
    buttons->addView(statusLabel_);
    left->addView(buttons);

    // Dados do pacote, numa faixa sobre a arte.
    auto* panel = new SlantBox(brls::Axis::ROW, palette::panel);
    panel_ = panel;
    panel->setPositionType(brls::PositionType::ABSOLUTE);
    panel->setPositionRight(20);
    panel->setPositionBottom(24);
    panel->setWidth(560);
    panel->setPadding(16, 44, 8, 56);
    brls::Box* columns[2] = {new brls::Box(brls::Axis::COLUMN), new brls::Box(brls::Axis::COLUMN)};
    panel->addView(columns[0]);
    panel->addView(columns[1]);
    auto addInfo = [&columns, next = 0](brls::Box* row) mutable {
        columns[next]->addView(row);
        next = 1 - next;
    };
    addInfo(InfoRow("TITLE ID", entry->titleId));
    if (!IsExtra(*entry)) {
        addInfo(InfoRow("VERSÃO DO PACOTE", entry->packageVersion));
    }
    const mil::InstalledTitle* installedGame = store.installedTitleFor(*entry);
    if (entry->section == mil::ContentSection::Cheats) {
        if (const mil::CheatTitleRecord* cheat = store.cheatTitle(entry->titleId)) {
            int total = 0;
            for (const auto& build : cheat->builds) {
                total += build.cheatCount;
            }
            addInfo(InfoRow("BUILDS DISPONÍVEIS", std::to_string(cheat->builds.size())));
            addInfo(InfoRow("TRAPAÇAS", std::to_string(total)));
        }
        if (installedGame) {
            auto* row = InfoRow("BUILD DO SEU JOGO", "");
            gameBuild_ = static_cast<ThemedLabel*>(row->getChildren().back());
            addInfo(row);
        }
        if (const mil::InstallReceipt* receipt = store.receiptFor(*entry)) {
            addInfo(InfoRow("INSTALADO", "Build " + receipt->packageVersion, palette::ok));
        }
    } else if (entry->section == mil::ContentSection::SaveGames) {
        if (const mil::SaveTitleRecord* save = store.saveTitle(entry->titleId)) {
            addInfo(InfoRow("VARIANTES", std::to_string(save->variants.size())));
        }
        if (const mil::InstallReceipt* receipt = store.receiptFor(*entry)) {
            addInfo(InfoRow("APLICADO", receipt->variantId.empty() ? "Sim" : receipt->variantId, palette::ok));
        }
    }
    if (entry->size > 0) {
        addInfo(InfoRow("TAMANHO", FormatBytes(entry->size)));
    }
    const auto brDate = [](const std::string& iso) {
        // AAAA-MM-DD -> DD/MM/AAAA
        return iso.size() >= 10 ? iso.substr(8, 2) + "/" + iso.substr(5, 2) + "/" + iso.substr(0, 4) : iso;
    };
    if (!entry->updatedAt.empty()) {
        addInfo(InfoRow("ATUALIZADO EM", brDate(entry->updatedAt)));
    }
    if (!entry->addedAt.empty() && entry->addedAt != entry->updatedAt) {
        addInfo(InfoRow("NO CATÁLOGO DESDE", brDate(entry->addedAt)));
    }
    const std::string compat = mil::CompatibilityRuleLabel(entry->compatibility);
    if (!compat.empty() || mil::EntryHasVariants(*entry)) {
        addInfo(InfoRow("VERSÕES DO JOGO", !compat.empty() ? compat : mil::VariantListSummary(*entry)));
    }
    const mil::InstalledTitle* installed = store.installedTitleFor(*entry);
    if (installed) {
        addInfo(InfoRow("NO SEU CONSOLE", "Jogo instalado" +
                                                     (installed->displayVersion.empty() ? std::string() : " (v" + installed->displayVersion + ")"),
                               palette::ok));
    } else {
        addInfo(InfoRow("NO SEU CONSOLE", "Jogo não encontrado", palette::muted));
    }
    page->addView(panel);

    // Builds de trapaça / variantes de save e "Sobre" ficam na coluna da esquerda,
    // logo abaixo da descrição e dos botões (os dados do pacote seguem ao lado).
    if (entry->section == mil::ContentSection::Cheats) {
        addCheatBuilds(left, *entry);
    } else if (entry->section == mil::ContentSection::SaveGames) {
        addSaveVariants(left, *entry);
    } else if (mil::EntryHasVariants(*entry)) {
        addPackageVariants(left, *entry);
    }

    const std::string summary = Coalesce(entry->summaryPtBr, entry->summary);
    if (!summary.empty()) {
        auto* aboutTitle = MakeTitle(IsExtra(*entry) ? "Como funciona" : "Sobre", 28, palette::accent);
        aboutTitle->setMarginTop(26);
        aboutTitle->setMarginBottom(6);
        left->addView(aboutTitle);
        auto* about = MakeLabel(summary, 20, palette::text, true);
        about->setWidth(kTextWidth);
        left->addView(about);
    }

    auto* scroller = new brls::ScrollingFrame();
    scroller->setWidth(kPanel - 60);
    scroller->setScrollingIndicatorVisible(false);
    scroller->setContentView(left);
    page->addView(scroller);
    root->addView(page);
    root->addView(new HubBottomBar());

    root->registerAction("Voltar", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });
    root->registerAction("Tema", brls::BUTTON_RSB, [](brls::View*) {
        theme::Toggle();
        return true;
    }, true);

    listener_ = DownloadManager::instance().addListener([this]() { refreshAction(); });
    refreshAction();
    if (gameBuild_) {
        refreshGameBuild(true);
        std::shared_ptr<bool> alive = alive_;
        store.resolveBuildIdAsync(*entry, [this, alive]() {
            if (*alive) {
                refreshGameBuild(false);
                refreshAction();  // o build sugerido pode ter mudado
            }
        });
    }
    return root;
}

void DetailsActivity::refreshGameBuild(bool searching) {
    const mil::CatalogEntry* entry = FindEntry(entryId_);
    const mil::InstalledTitle* installed = entry ? CatalogStore::instance().installedTitleFor(*entry) : nullptr;
    const std::string mine = installed ? Lower(installed->buildIdHex) : std::string();
    gameBuild_->setText(!mine.empty() ? mine : searching ? "Procurando..." : "Não detectado");
    for (const auto& [build, chip] : buildChips_) {
        chip->setVisibility(!mine.empty() && build == mine ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    }
}

void DetailsActivity::refreshAction() {
    const mil::CatalogEntry* entry = FindEntry(entryId_);
    if (!entry || !actionButton_) {
        return;
    }
    DownloadItem item;
    const bool hasItem = DownloadManager::instance().findForEntry(entryId_, item);
    const bool active = hasItem && (item.state == DownloadState::Queued || item.state == DownloadState::Downloading ||
                                    item.state == DownloadState::Installing);
    const bool installed = CatalogStore::instance().isInstalled(*entry);

    float fraction = 0;
    if (active) {
        actionButton_->setVisibility(brls::Visibility::VISIBLE);
        statusLabel_->setMarginLeft(18);
        actionButton_->setText(item.state == DownloadState::Installing ? (item.uninstall ? "Removendo..." : "Instalando...")
                                                                       : "Cancelar");
        actionButton_->setPrimary(false);
        if (item.state == DownloadState::Queued) {
            statusLabel_->setText("Na fila de downloads");
        } else if (item.totalBytes > 0) {
            fraction = static_cast<float>(item.downloadedBytes) / item.totalBytes;
            statusLabel_->setText("Baixando " + FormatBytes(item.downloadedBytes) + " de " + FormatBytes(item.totalBytes));
        } else {
            statusLabel_->setText(item.state == DownloadState::Installing ? "Extraindo arquivos..." : "Conectando...");
        }
        stage_->set(item.state == DownloadState::Downloading && item.totalBytes > 0 ? std::min(1.0f, fraction) : -1.0f,
                    item.state == DownloadState::Installing && !item.uninstall);
    } else {
        std::string idleText = installed ? "Instalada no cartão SD." : "";
        bool showButton = true;
        if (entry->section == mil::ContentSection::Cheats) {
            const mil::CheatBuildRecord* suggested = suggestedCheatBuild();
            actionButton_->setText(installed ? "Remover trapaças" : "Instalar trapaças");
            showButton = installed || suggested != nullptr;
            idleText = installed       ? "Trapaças instaladas. Ative-as no menu de trapaças do Atmosphère."
                       : suggested     ? "Será instalado o build " + suggested->buildId + "."
                                       : "Escolha um build na lista abaixo.";
        } else if (entry->section == mil::ContentSection::SaveGames) {
            actionButton_->setText("Restaurar save original");
            showButton = installed;
            idleText = installed ? "Save aplicado. O backup do seu save original está guardado."
                                 : "Escolha uma variante na lista abaixo. Seu save atual vai para backup antes.";
        } else if (mil::EntryHasVariants(*entry) && !installed) {
            const mil::CatalogVariant* suggested = suggestedVariant();
            actionButton_->setText("Instalar");
            showButton = suggested != nullptr;
            idleText = suggested ? "Será instalada a versão " + mil::VariantDisplayLabel(*suggested) + ", igual à do seu jogo."
                                 : "Escolha a versão do seu jogo na lista abaixo.";
        } else {
            actionButton_->setText(installed ? "Remover" : "Instalar");
        }
        actionButton_->setPrimary(!installed);
        if (!showButton && brls::Application::getCurrentFocus() == actionButton_ && getContentView()) {
            brls::Application::giveFocus(getContentView());  // não esconder o botão com o foco nele
        }
        actionButton_->setVisibility(showButton ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
        statusLabel_->setMarginLeft(showButton ? 18 : 0);
        if (hasItem && item.state == DownloadState::Failed) {
            statusLabel_->setText("Falhou: " + item.message);
        } else if (hasItem && item.state == DownloadState::Cancelled) {
            statusLabel_->setText("Operação cancelada.");
        } else {
            statusLabel_->setText(idleText);
        }
    }
    stage_->setVisibility(active ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    panel_->setVisibility(active ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
}

const mil::CheatBuildRecord* DetailsActivity::suggestedCheatBuild() const {
    CatalogStore& store = CatalogStore::instance();
    const mil::CatalogEntry* entry = FindEntry(entryId_);
    const mil::CheatTitleRecord* cheat = entry ? store.cheatTitle(entry->titleId) : nullptr;
    if (!cheat || cheat->builds.empty()) {
        return nullptr;
    }
    const mil::InstalledTitle* installed = store.installedTitleFor(*entry);
    if (installed && !installed->buildIdHex.empty()) {
        for (const auto& build : cheat->builds) {
            if (Lower(build.buildId) == Lower(installed->buildIdHex)) {
                return &build;
            }
        }
        return nullptr;  // build do jogo conhecido e sem trapaças para ele: escolha manual
    }
    return cheat->builds.size() == 1 ? &cheat->builds.front() : nullptr;
}

const mil::CatalogVariant* DetailsActivity::suggestedVariant() const {
    const mil::CatalogEntry* entry = FindEntry(entryId_);
    if (!entry) {
        return nullptr;
    }
    const auto compatible = mil::FindCompatibleVariants(*entry, CatalogStore::instance().installedTitleFor(*entry));
    if (compatible.size() == 1) {
        return compatible.front();
    }
    const auto all = mil::CollectAllVariants(*entry);
    return all.size() == 1 ? all.front() : nullptr;
}

void DetailsActivity::addPackageVariants(brls::Box* container, const mil::CatalogEntry& entry) {
    auto* title = MakeTitle("Versões do pacote", 28, palette::accent);
    title->setMarginTop(30);
    title->setMarginBottom(4);
    container->addView(title);
    auto* hint = MakeLabel("Cada versão do jogo tem o seu arquivo; instale a mesma versão do jogo no console.", 15,
                           palette::muted, true);
    hint->setWidth(kTextWidth);
    hint->setMarginBottom(12);
    container->addView(hint);
    const auto compatible = mil::FindCompatibleVariants(entry, CatalogStore::instance().installedTitleFor(entry));
    const std::string id = entry.id;
    for (const mil::CatalogVariant* variant : mil::CollectAllVariants(entry)) {
        const bool mine = std::find(compatible.begin(), compatible.end(), variant) != compatible.end();
        std::vector<std::string> parts;
        const std::string rule = mil::CompatibilityRuleLabel(variant->compatibility);
        if (!rule.empty()) {
            parts.push_back("jogo " + rule);
        }
        if (variant->size > 0) {
            parts.push_back(FormatBytes(variant->size));
        }
        const std::string variantId = variant->id;
        container->addView(OptionRow("Versão " + mil::VariantDisplayLabel(*variant), Join(parts, "  •  "), mine,
                                     [id, variantId]() {
                                         const mil::CatalogEntry* current = FindEntry(id);
                                         if (!current) {
                                             return;
                                         }
                                         if (CatalogStore::instance().isInstalled(*current)) {
                                             auto* dialog = new brls::Dialog(
                                                 "Este pacote já está instalado. Remova-o antes de instalar outra versão.");
                                             dialog->addButton("OK", []() {});
                                             dialog->open();
                                             return;
                                         }
                                         if (const mil::CatalogVariant* v = mil::FindVariantById(*current, variantId)) {
                                             DownloadManager::instance().enqueueInstall(*current, v);
                                         }
                                     }));
    }
}

void DetailsActivity::addCheatBuilds(brls::Box* container, const mil::CatalogEntry& entry) {
    CatalogStore& store = CatalogStore::instance();
    const mil::CheatTitleRecord* cheat = store.cheatTitle(entry.titleId);
    if (!cheat) {
        return;
    }
    auto* title = MakeTitle("Builds disponíveis", 28, palette::accent);
    title->setMarginTop(30);
    title->setMarginBottom(4);
    container->addView(title);
    auto* hint = MakeLabel("Cada atualização do jogo tem um build diferente; trapaças de outro build normalmente não funcionam.",
                           19, palette::muted, true);
    hint->setWidth(kTextWidth);
    hint->setMarginBottom(12);
    container->addView(hint);
    const std::string id = entry.id;
    for (const auto& build : cheat->builds) {
        std::vector<std::string> parts;
        parts.push_back(std::to_string(build.cheatCount) + (build.cheatCount == 1 ? " trapaça" : " trapaças"));
        parts.push_back(Join(build.categories, ", "));
        parts.push_back("fontes: " + Join(build.sources, ", "));
        if (build.size > 0) {
            parts.push_back(FormatBytes(build.size));
        }
        const std::string buildId = build.buildId;
        auto* row = OptionRow("Build " + build.buildId, Join(parts, "  •  "), false,
                                     [id, buildId]() {
                                         CatalogStore& s = CatalogStore::instance();
                                         const mil::CatalogEntry* current = s.findEntry(id);
                                         const mil::CheatTitleRecord* t = current ? s.cheatTitle(current->titleId) : nullptr;
                                         if (!t) {
                                             return;
                                         }
                                         for (const auto& b : t->builds) {
                                             if (b.buildId == buildId) {
                                                 DownloadManager::instance().enqueueCheat(*current, b);
                                             }
                                         }
                                     });
        buildChips_.emplace_back(Lower(buildId), row->getChildren().back());
        container->addView(row);
    }
}

void DetailsActivity::addSaveVariants(brls::Box* container, const mil::CatalogEntry& entry) {
    CatalogStore& store = CatalogStore::instance();
    const mil::SaveTitleRecord* save = store.saveTitle(entry.titleId);
    if (!save) {
        return;
    }
    auto* title = MakeTitle("Variantes de save", 28, palette::accent);
    title->setMarginTop(30);
    title->setMarginBottom(12);
    container->addView(title);
    const mil::InstallReceipt* receipt = store.receiptFor(entry);
    const std::string id = entry.id;
    for (const auto& variant : save->variants) {
        std::vector<std::string> parts{SaveCategoryLabel(variant.category),
                                       variant.saveKind == "device" ? "save do console" : "save da conta",
                                       variant.author.empty() ? Join(variant.origins, ", ") : variant.author,
                                       variant.language.empty() ? "" : "idioma: " + variant.language,
                                       variant.size > 0 ? FormatBytes(variant.size) : ""};
        const std::string variantId = variant.id;
        const bool applied = receipt && receipt->variantId == variant.id;
        auto* row = OptionRow((variant.label.empty() ? variant.id : variant.label) + (applied ? "  (aplicado)" : ""),
                              Join(parts, "  •  "), false, [id, variantId]() {
                                  CatalogStore& s = CatalogStore::instance();
                                  const mil::CatalogEntry* current = s.findEntry(id);
                                  const mil::SaveTitleRecord* t = current ? s.saveTitle(current->titleId) : nullptr;
                                  if (!t) {
                                      return;
                                  }
                                  for (const auto& v : t->variants) {
                                      if (v.id == variantId) {
                                          DownloadManager::instance().enqueueSave(*current, v);
                                      }
                                  }
                              });
        container->addView(row);
    }
}

}  // namespace hub
