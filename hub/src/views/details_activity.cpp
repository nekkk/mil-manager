#include "views/details_activity.hpp"

#include <algorithm>
#include <cctype>

#include "app/services.hpp"
#include "mil/compatibility.hpp"
#include "views/widgets.hpp"

namespace hub {

namespace {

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
    auto* row = new brls::Box(brls::Axis::ROW);
    row->setAlignItems(brls::AlignItems::CENTER);
    row->setPadding(12, 18, 12, 18);
    row->setMarginBottom(8);
    row->setCornerRadius(12);
    row->setHighlightCornerRadius(12);
    row->setBackgroundColor(highlight ? nvgRGBA(213, 180, 93, 40) : palette::surface());
    row->setFocusable(true);
    auto* texts = new brls::Box(brls::Axis::COLUMN);
    texts->setGrow(1);
    texts->addView(MakeLabel(title, 18, palette::text()));
    auto* sub = MakeLabel(subtitle, 14, palette::muted());
    sub->setMarginTop(3);
    texts->addView(sub);
    row->addView(texts);
    if (highlight) {
        row->addView(MakeChip("Seu jogo", palette::accent(), palette::accentText()));
    }
    row->registerClickAction([onClick](brls::View*) {
        onClick();
        return true;
    });
    row->addGestureRecognizer(new brls::TapGestureRecognizer(row));
    return row;
}

brls::Box* InfoRow(const std::string& label, const std::string& value, NVGcolor valueColor = palette::text()) {
    auto* row = new brls::Box(brls::Axis::COLUMN);
    row->setMarginBottom(16);
    row->addView(MakeLabel(label, 12, palette::muted()));
    auto* text = MakeLabel(value.empty() ? "—" : value, 17, valueColor, true);
    text->setWidth(300);
    text->setMarginTop(4);
    row->addView(text);
    return row;
}

std::string Coalesce(const std::string& a, const std::string& b) { return a.empty() ? b : a; }

}  // namespace

DetailsActivity::DetailsActivity(std::string entryId) : entryId_(std::move(entryId)) {}

DetailsActivity::~DetailsActivity() {
    if (listener_ != 0) {
        DownloadManager::instance().removeListener(listener_);
    }
}

brls::View* DetailsActivity::createContentView() {
    const mil::CatalogEntry* entry = FindEntry(entryId_);
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setBackgroundColor(palette::background());
    if (!entry) {
        root->addView(MakeLabel("Entrada não encontrada.", 22, palette::text()));
        return root;
    }
    CatalogStore& store = CatalogStore::instance();

    // Fundo: capa desfocada pela própria redução + degradês.
    auto* backdrop = new RemoteImage();
    backdrop->setPositionType(brls::PositionType::ABSOLUTE);
    backdrop->setPositionTop(0);
    backdrop->setPositionLeft(0);
    backdrop->setWidth(1280);
    backdrop->setHeight(420);
    backdrop->setUrl(Coalesce(entry->cardUrl, Coalesce(entry->coverUrl, entry->thumbnailUrl)), 320, 105);  // baixa resolução = efeito de desfoque
    root->addView(backdrop);
    auto* shade = new Gradient(nvgRGBA(14, 17, 22, 150), palette::background(), false);
    shade->setPositionType(brls::PositionType::ABSOLUTE);
    shade->setPositionTop(0);
    shade->setPositionLeft(0);
    shade->setWidth(1280);
    shade->setHeight(420);
    root->addView(shade);

    // Sem cabeçalho: o "B Voltar" já está na barra de baixo e o nome aparece logo abaixo.
    auto* scrollContent = new brls::Box(brls::Axis::COLUMN);
    scrollContent->setPadding(32, 40, 40, 40);

    // Linha principal: texto + painel de informações
    auto* main = new brls::Box(brls::Axis::ROW);
    auto* left = new brls::Box(brls::Axis::COLUMN);
    left->setGrow(1);
    left->setMarginRight(30);

    auto* chips = new brls::Box(brls::Axis::ROW);
    chips->setMarginBottom(10);
    chips->addView(MakeChip(ContentTypeLabel(*entry), palette::accent(), palette::accentText()));
    if (!entry->language.empty()) {
        chips->addView(MakeChip(entry->language, palette::surfaceStrong(), palette::text()));
    }
    for (const auto& tag : entry->tags) {
        chips->addView(MakeChip(tag, palette::surfaceStrong(), palette::text()));
    }
    left->addView(chips);
    auto* title = MakeLabel(entry->name, 38, palette::text(), true);
    title->setLineHeight(1.15f);  // nomes longos quebram em 2 linhas sem espaço sobrando
    title->setWidth(760);
    left->addView(title);
    auto* author = MakeLabel("por " + Coalesce(entry->author, "M.I.L."), 16, palette::muted());
    author->setMarginTop(4);
    left->addView(author);
    auto* intro = MakeLabel(Coalesce(entry->introPtBr, entry->intro), 18, palette::text(), true);
    intro->setWidth(760);
    intro->setMarginTop(14);
    left->addView(intro);

    auto* buttons = new brls::Box(brls::Axis::ROW);
    buttons->setMarginTop(22);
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
    statusLabel_ = MakeLabel("", 15, palette::muted());
    statusLabel_->setMarginLeft(18);
    statusLabel_->setShrink(1);
    buttons->addView(statusLabel_);
    left->addView(buttons);
    progressTrack_ = new brls::Box(brls::Axis::ROW);
    progressTrack_->setHeight(6);
    progressTrack_->setWidth(420);
    progressTrack_->setMarginTop(8);
    progressTrack_->setCornerRadius(3);
    progressTrack_->setBackgroundColor(palette::surfaceStrong());
    progressFill_ = new brls::Box();
    progressFill_->setHeight(6);
    progressFill_->setWidth(0);
    progressFill_->setCornerRadius(3);
    progressFill_->setBackgroundColor(palette::accent());
    progressTrack_->addView(progressFill_);
    left->addView(progressTrack_);
    main->addView(left);

    // Painel lateral
    auto* panel = new brls::Box(brls::Axis::COLUMN);
    panel->setWidth(340);
    panel->setPadding(18, 18, 8, 18);
    panel->setCornerRadius(16);
    panel->setBackgroundColor(nvgRGBA(20, 24, 30, 230));
    panel->setBorderColor(palette::border());
    panel->setBorderThickness(1);
    auto* icon = new RemoteImage();
    icon->setWidth(96);
    icon->setHeight(96);
    icon->setCornerRadius(14);
    icon->setMarginBottom(18);
    icon->setUrl(Coalesce(entry->iconUrl, entry->thumbnailUrl), 96, 96);
    panel->addView(icon);
    panel->addView(InfoRow("TITLE ID", entry->titleId));
    if (!IsExtra(*entry)) {
        panel->addView(InfoRow("VERSÃO DO PACOTE", entry->packageVersion));
    }
    const mil::InstalledTitle* installedGame = store.installedTitleFor(*entry);
    if (entry->section == mil::ContentSection::Cheats) {
        if (const mil::CheatTitleRecord* cheat = store.cheatTitle(entry->titleId)) {
            int total = 0;
            for (const auto& build : cheat->builds) {
                total += build.cheatCount;
            }
            panel->addView(InfoRow("BUILDS DISPONÍVEIS", std::to_string(cheat->builds.size())));
            panel->addView(InfoRow("TRAPAÇAS", std::to_string(total)));
        }
        if (installedGame) {
            panel->addView(InfoRow("BUILD DO SEU JOGO",
                                   installedGame->buildIdHex.empty() ? "Não detectado" : installedGame->buildIdHex));
        }
        if (const mil::InstallReceipt* receipt = store.receiptFor(*entry)) {
            panel->addView(InfoRow("INSTALADO", "Build " + receipt->packageVersion, palette::ok()));
        }
    } else if (entry->section == mil::ContentSection::SaveGames) {
        if (const mil::SaveTitleRecord* save = store.saveTitle(entry->titleId)) {
            panel->addView(InfoRow("VARIANTES", std::to_string(save->variants.size())));
        }
        if (const mil::InstallReceipt* receipt = store.receiptFor(*entry)) {
            panel->addView(InfoRow("APLICADO", receipt->variantId.empty() ? "Sim" : receipt->variantId, palette::ok()));
        }
    }
    if (entry->size > 0) {
        panel->addView(InfoRow("TAMANHO", FormatBytes(entry->size)));
    }
    const auto brDate = [](const std::string& iso) {
        // AAAA-MM-DD -> DD/MM/AAAA
        return iso.size() >= 10 ? iso.substr(8, 2) + "/" + iso.substr(5, 2) + "/" + iso.substr(0, 4) : iso;
    };
    if (!entry->updatedAt.empty()) {
        panel->addView(InfoRow("ATUALIZADO EM", brDate(entry->updatedAt)));
    }
    if (!entry->addedAt.empty() && entry->addedAt != entry->updatedAt) {
        panel->addView(InfoRow("NO CATÁLOGO DESDE", brDate(entry->addedAt)));
    }
    const std::string compat = mil::CompatibilityRuleLabel(entry->compatibility);
    if (!compat.empty() || mil::EntryHasVariants(*entry)) {
        panel->addView(InfoRow("VERSÕES DO JOGO", !compat.empty() ? compat : mil::VariantListSummary(*entry)));
    }
    const mil::InstalledTitle* installed = store.installedTitleFor(*entry);
    if (installed) {
        panel->addView(InfoRow("NO SEU CONSOLE", "Jogo instalado" +
                                                     (installed->displayVersion.empty() ? std::string() : " (v" + installed->displayVersion + ")"),
                               palette::ok()));
    } else {
        panel->addView(InfoRow("NO SEU CONSOLE", "Jogo não encontrado", palette::muted()));
    }
    main->addView(panel);
    scrollContent->addView(main);

    // Builds de trapaça / variantes de save e "Sobre" ficam na coluna da esquerda,
    // logo abaixo da descrição e dos botões (o painel da direita segue ao lado).
    if (entry->section == mil::ContentSection::Cheats) {
        addCheatBuilds(left, *entry);
    } else if (entry->section == mil::ContentSection::SaveGames) {
        addSaveVariants(left, *entry);
    } else if (mil::EntryHasVariants(*entry)) {
        addPackageVariants(left, *entry);
    }

    const std::string summary = Coalesce(entry->summaryPtBr, entry->summary);
    if (!summary.empty()) {
        auto* aboutTitle = MakeLabel(IsExtra(*entry) ? "Como funciona" : "Sobre", 20, palette::text());
        aboutTitle->setMarginTop(26);
        aboutTitle->setMarginBottom(6);
        left->addView(aboutTitle);
        auto* about = MakeLabel(summary, 16, palette::muted(), true);
        about->setWidth(760);
        left->addView(about);
    }

    auto* scroller = new brls::ScrollingFrame();
    scroller->setGrow(1);
    scroller->setContentView(scrollContent);
    root->addView(scroller);
    root->addView(new brls::BottomBar());

    root->registerAction("Voltar", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });

    listener_ = DownloadManager::instance().addListener([this]() { refreshAction(); });
    refreshAction();
    return root;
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
        progressTrack_->setVisibility(brls::Visibility::VISIBLE);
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
        progressTrack_->setVisibility(brls::Visibility::GONE);
    }
    progressFill_->setWidth(420 * std::min(1.0f, fraction));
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
    auto* title = MakeLabel("Versões do pacote", 22, palette::text());
    title->setMarginTop(30);
    title->setMarginBottom(4);
    container->addView(title);
    auto* hint = MakeLabel("Cada versão do jogo tem o seu arquivo; instale a mesma versão do jogo no console.", 15,
                           palette::muted(), true);
    hint->setWidth(760);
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
    auto* title = MakeLabel("Builds disponíveis", 22, palette::text());
    title->setMarginTop(30);
    title->setMarginBottom(4);
    container->addView(title);
    auto* hint = MakeLabel("Cada atualização do jogo tem um build diferente; trapaças de outro build normalmente não funcionam.",
                           15, palette::muted(), true);
    hint->setWidth(760);
    hint->setMarginBottom(12);
    container->addView(hint);
    const mil::InstalledTitle* installed = store.installedTitleFor(entry);
    const std::string mine = installed ? Lower(installed->buildIdHex) : std::string();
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
        container->addView(OptionRow("Build " + build.buildId, Join(parts, "  •  "), !mine.empty() && Lower(buildId) == mine,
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
                                     }));
    }
}

void DetailsActivity::addSaveVariants(brls::Box* container, const mil::CatalogEntry& entry) {
    CatalogStore& store = CatalogStore::instance();
    const mil::SaveTitleRecord* save = store.saveTitle(entry.titleId);
    if (!save) {
        return;
    }
    auto* title = MakeLabel("Variantes de save", 22, palette::text());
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
