#include "views/details_activity.hpp"

#include "app/services.hpp"
#include "mil/compatibility.hpp"
#include "views/widgets.hpp"

namespace hub {

namespace {

const mil::CatalogEntry* FindEntry(const std::string& id) {
    for (const auto& entry : CatalogStore::instance().catalog().entries) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

brls::Box* InfoRow(const std::string& label, const std::string& value, NVGcolor valueColor = palette::text()) {
    auto* row = new brls::Box(brls::Axis::COLUMN);
    row->setMarginBottom(12);
    row->addView(MakeLabel(label, 12, palette::muted()));
    auto* text = MakeLabel(value.empty() ? "—" : value, 16, valueColor, true);
    text->setWidth(300);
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
    backdrop->setUrl(Coalesce(entry->coverUrl, entry->thumbnailUrl), 320, 105);  // baixa resolução = efeito de desfoque
    root->addView(backdrop);
    auto* shade = new Gradient(nvgRGBA(14, 17, 22, 150), palette::background(), false);
    shade->setPositionType(brls::PositionType::ABSOLUTE);
    shade->setPositionTop(0);
    shade->setPositionLeft(0);
    shade->setWidth(1280);
    shade->setHeight(420);
    root->addView(shade);

    // Cabeçalho
    auto* header = new brls::Box(brls::Axis::ROW);
    header->setHeight(64);
    header->setPadding(0, 40, 0, 40);
    header->setAlignItems(brls::AlignItems::CENTER);
    header->addView(MakeChip("B  Voltar", palette::surfaceStrong(), palette::text()));
    auto* headTitle = MakeLabel(entry->name, 18, palette::text());
    headTitle->setMarginLeft(12);
    header->addView(headTitle);
    root->addView(header);

    auto* scrollContent = new brls::Box(brls::Axis::COLUMN);
    scrollContent->setPadding(10, 40, 40, 40);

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
        } else {
            DownloadManager::instance().enqueueInstall(*current);
        }
    });
    // largura mínima vem do padding do botão
    buttons->addView(actionButton_);
    left->addView(buttons);

    statusLabel_ = MakeLabel("", 15, palette::muted());
    statusLabel_->setMarginTop(12);
    left->addView(statusLabel_);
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
    icon->setMarginBottom(14);
    icon->setUrl(Coalesce(entry->iconUrl, entry->thumbnailUrl), 96, 96);
    panel->addView(icon);
    panel->addView(InfoRow("TITLE ID", entry->titleId));
    panel->addView(InfoRow("VERSÃO DO PACOTE", entry->packageVersion));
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

    // Sobre
    const std::string summary = Coalesce(entry->summaryPtBr, entry->summary);
    if (!summary.empty()) {
        auto* aboutTitle = MakeLabel("Sobre esta tradução", 22, palette::text());
        aboutTitle->setMarginTop(30);
        aboutTitle->setMarginBottom(10);
        scrollContent->addView(aboutTitle);
        auto* about = MakeLabel(summary, 17, palette::muted(), true);
        about->setWidth(1180);
        scrollContent->addView(about);
    }

    // Mídia
    if (!entry->coverUrl.empty()) {
        auto* mediaTitle = MakeLabel("Mídia", 22, palette::text());
        mediaTitle->setMarginTop(30);
        mediaTitle->setMarginBottom(10);
        scrollContent->addView(mediaTitle);
        auto* media = new RemoteImage();
        media->setWidth(640);
        media->setHeight(360);
        media->setCornerRadius(12);
        media->setUrl(entry->coverUrl, 640, 360);
        media->setFocusable(true);
        media->setHighlightCornerRadius(12);
        scrollContent->addView(media);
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
        actionButton_->setText(item.state == DownloadState::Installing ? "Instalando..." : "Cancelar");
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
        actionButton_->setText(installed ? "Remover" : "Instalar");
        actionButton_->setPrimary(!installed);
        if (hasItem && item.state == DownloadState::Failed) {
            statusLabel_->setText("Falhou: " + item.message);
        } else if (hasItem && item.state == DownloadState::Cancelled) {
            statusLabel_->setText("Download cancelado.");
        } else {
            statusLabel_->setText(installed ? "Instalada no cartão SD." : "");
        }
        progressTrack_->setVisibility(brls::Visibility::GONE);
    }
    progressFill_->setWidth(420 * std::min(1.0f, fraction));
}

}  // namespace hub
