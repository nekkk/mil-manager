#include "views/widgets.hpp"

#include "app/services.hpp"
#include "views/details_activity.hpp"

namespace hub {

Gradient::Gradient(NVGcolor from, NVGcolor to, bool horizontal) : from_(from), to_(to), horizontal_(horizontal) {
    setFocusable(false);
}

void Gradient::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) {
    const NVGpaint paint = horizontal_ ? nvgLinearGradient(vg, x, y, x + width, y, from_, to_)
                                       : nvgLinearGradient(vg, x, y, x, y + height, from_, to_);
    nvgBeginPath(vg);
    nvgRect(vg, x, y, width, height);
    nvgFillPaint(vg, paint);
    nvgFill(vg);
}

brls::Label* MakeLabel(const std::string& text, float size, NVGcolor color, bool wrap) {
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(size);
    label->setTextColor(color);
    label->setSingleLine(!wrap);
    if (wrap) {
        label->setShrink(0);  // texto longo cresce em altura, não é cortado pelo pai
    }
    return label;
}

brls::Box* MakeChip(const std::string& text, NVGcolor background, NVGcolor foreground) {
    auto* chip = new brls::Box(brls::Axis::ROW);
    chip->setBackgroundColor(background);
    chip->setCornerRadius(10);
    chip->setPadding(3, 10, 3, 10);
    chip->setMarginRight(8);
    chip->setAlignItems(brls::AlignItems::CENTER);
    chip->addView(MakeLabel(text, 13, foreground));
    return chip;
}

// ------------------------------------------------------------------ PillButton
PillButton::PillButton(const std::string& text, bool primary, std::function<void()> onClick) {
    setAxis(brls::Axis::ROW);
    setAlignItems(brls::AlignItems::CENTER);
    setJustifyContent(brls::JustifyContent::CENTER);
    setHeight(50);
    setShrink(0);  // nunca espremer o texto do botão
    setPadding(0, 28, 0, 28);
    setCornerRadius(25);
    setHighlightCornerRadius(25);
    setFocusable(true);
    setHideHighlightBackground(true);
    label_ = MakeLabel(text, 18, palette::text());
    label_->setShrink(0);
    addView(label_);
    setPrimary(primary);
    registerClickAction([onClick](brls::View*) {
        onClick();
        return true;
    });
    addGestureRecognizer(new brls::TapGestureRecognizer(this));
}

void PillButton::setText(const std::string& text) {
    if (label_->getFullText() == text) {
        return;
    }
    label_->setText(text);
    label_->invalidate();  // remede o rótulo: o botão acompanha o novo texto
    invalidate();
}

void PillButton::setPrimary(bool primary) {
    setBackgroundColor(primary ? palette::accent() : palette::surfaceStrong());
    label_->setTextColor(primary ? palette::accentText() : palette::text());
}

// ------------------------------------------------------------------ EntryCard
std::string SectionName(mil::ContentSection section) {
    switch (section) {
        case mil::ContentSection::Translations:
            return "Tradução";
        case mil::ContentSection::ModsTools:
            return "Modificação";
        case mil::ContentSection::Cheats:
            return "Trapaça";
        case mil::ContentSection::SaveGames:
            return "Save";
        default:
            return "";
    }
}

std::string ContentTypeLabel(const mil::CatalogEntry& entry) {
    for (const auto& type : entry.contentTypes) {
        if (type == "dub" || type == "dubbing") {
            return "Dublagem";
        }
    }
    return SectionName(entry.section);
}

std::string EntryCard::Subtitle(const mil::CatalogEntry& entry) {
    std::string text = ContentTypeLabel(entry);
    if (!entry.packageVersion.empty()) {
        text += "  •  v" + entry.packageVersion;
    }
    if (entry.size > 0) {
        text += "  •  " + FormatBytes(entry.size);
    }
    return text;
}

EntryCard::EntryCard(const mil::CatalogEntry& entry, float width, float height) : entryId_(entry.id) {
    setWidth(width);
    setHeight(height);
    setMarginRight(18);
    setCornerRadius(12);
    setHighlightCornerRadius(14);
    setBackgroundColor(palette::surface());
    setFocusable(true);
    setClipsToBounds(true);
    setAxis(brls::Axis::COLUMN);
    setJustifyContent(brls::JustifyContent::FLEX_END);

    auto* image = new RemoteImage();
    image->setPositionType(brls::PositionType::ABSOLUTE);
    image->setPositionTop(0);
    image->setPositionLeft(0);
    image->setWidth(width);
    image->setHeight(height);
    image->setCornerRadius(12);
    // cardUrl: capa já reduzida pelo catálogo (~35 KB em vez de ~500 KB).
    const std::string& url = !entry.cardUrl.empty()    ? entry.cardUrl
                             : !entry.coverUrl.empty() ? entry.coverUrl
                                                       : entry.thumbnailUrl;
    image->setUrl(url, static_cast<int>(width), static_cast<int>(height));
    addView(image);

    auto* shade = new Gradient(nvgRGBA(0, 0, 0, 0), nvgRGBA(0, 0, 0, 220), false);
    shade->setPositionType(brls::PositionType::ABSOLUTE);
    shade->setPositionTop(height * 0.35f);
    shade->setPositionLeft(0);
    shade->setWidth(width);
    shade->setHeight(height * 0.65f);
    addView(shade);

    auto* texts = new brls::Box(brls::Axis::COLUMN);
    texts->setPadding(0, 14, 12, 14);
    auto* title = MakeLabel(entry.name, 18, palette::text());
    title->setWidth(width - 28);
    texts->addView(title);
    texts->addView(MakeLabel(Subtitle(entry), 13, palette::muted()));
    addView(texts);

    if (CatalogStore::instance().isInstalled(entry)) {
        auto* badge = MakeChip("Instalado", palette::ok(), palette::accentText());
        badge->setPositionType(brls::PositionType::ABSOLUTE);
        badge->setPositionTop(10);
        badge->setPositionLeft(10);
        addView(badge);
    }

    const std::string id = entry.id;
    registerClickAction([id](brls::View*) {
        OpenDetails(id);
        return true;
    });
    addGestureRecognizer(new brls::TapGestureRecognizer(this));
}

IconCard::IconCard(const mil::CatalogEntry& entry) {
    setWidth(kWidth);
    setHeight(kHeight);
    setMarginRight(18);
    setPadding(12, 12, 10, 12);
    setCornerRadius(12);
    setHighlightCornerRadius(14);
    setBackgroundColor(palette::surface());
    setFocusable(true);
    setAxis(brls::Axis::COLUMN);
    setAlignItems(brls::AlignItems::CENTER);

    constexpr float kIcon = kWidth - 24;
    auto* image = new RemoteImage();
    image->setWidth(kIcon);
    image->setHeight(kIcon);
    image->setCornerRadius(10);
    image->setUrl(!entry.iconUrl.empty() ? entry.iconUrl : entry.thumbnailUrl, static_cast<int>(kIcon), static_cast<int>(kIcon));
    addView(image);

    auto* title = MakeLabel(entry.name, 14, palette::text(), true);
    title->setWidth(kIcon);
    title->setLineHeight(1.2f);
    title->setMarginTop(8);
    title->setHeight(36);  // até 2 linhas
    addView(title);

    if (CatalogStore::instance().isInstalled(entry)) {
        auto* badge = MakeChip(entry.section == mil::ContentSection::SaveGames ? "Aplicado" : "Instalado", palette::ok(),
                               palette::accentText());
        badge->setPositionType(brls::PositionType::ABSOLUTE);
        badge->setPositionTop(16);
        badge->setPositionLeft(16);
        addView(badge);
    }

    const std::string id = entry.id;
    registerClickAction([id](brls::View*) {
        OpenDetails(id);
        return true;
    });
    addGestureRecognizer(new brls::TapGestureRecognizer(this));
}

brls::Box* MakeCarouselRow(const std::string& title, const std::vector<const mil::CatalogEntry*>& entries, float cardWidth,
                           float cardHeight) {
    auto* row = new brls::Box(brls::Axis::COLUMN);
    row->setMarginBottom(26);
    auto* heading = MakeLabel(title, 22, palette::text());
    heading->setMarginLeft(40);
    heading->setMarginBottom(12);
    row->addView(heading);

    auto* scroller = new brls::HScrollingFrame();
    scroller->setHeight(cardHeight + 12);
    scroller->setScrollingIndicatorVisible(false);
    auto* strip = new brls::Box(brls::Axis::ROW);
    strip->setPadding(6, 40, 6, 40);
    for (const auto* entry : entries) {
        strip->addView(new EntryCard(*entry, cardWidth, cardHeight));
    }
    scroller->setContentView(strip);
    row->addView(scroller);
    return row;
}

void OpenDetails(const std::string& entryId) { brls::Application::pushActivity(new DetailsActivity(entryId)); }

}  // namespace hub
