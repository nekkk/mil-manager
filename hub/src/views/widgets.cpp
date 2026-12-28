#include "views/widgets.hpp"

#include <algorithm>
#include <cmath>

#include "app/services.hpp"
#include "views/details_activity.hpp"

namespace hub {

SlantBox* MakeChip(const std::string& text, Role background, Role foreground) {
    auto* chip = new SlantBox(brls::Axis::ROW, background);
    chip->setPadding(3, 13, 4, 13);
    chip->setMarginRight(6);
    chip->setShrink(0);
    chip->setAlignItems(brls::AlignItems::CENTER);
    chip->addView(MakeLabel(text, 16, foreground));
    return chip;
}

// ------------------------------------------------------------------ PillButton
PillButton::PillButton(const std::string& text, bool primary, std::function<void()> onClick)
    : SlantBox(brls::Axis::ROW, palette::red) {
    setAlignItems(brls::AlignItems::CENTER);
    setJustifyContent(brls::JustifyContent::CENTER);
    setHeight(48);
    setShrink(0);  // nunca espremer o texto do botão
    setPadding(0, 28, 0, 28);
    setFocusable(true);
    label_ = MakeLabel(text, 21, palette::white);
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
    primary_ = primary;
    repaint();
}

void PillButton::repaint() {
    const bool focus = isFocused();
    setBackground(focus ? palette::yellow : primary_ ? palette::red : palette::surfaceStrong);
    label_->setRole(focus ? palette::black : primary_ ? palette::white : palette::text);
}

void PillButton::onFocusGained() {
    SlantBox::onFocusGained();
    repaint();
}

void PillButton::onFocusLost() {
    SlantBox::onFocusLost();
    repaint();
}

// -------------------------------------------------------------------- BandItem
BandItem::BandItem(const std::string& text, const Look& look, std::function<void()> onClick)
    : text_(comic::Upper(text)), look_(look) {
    setHeight(look.height);
    setFocusable(true);
    setHideHighlight(true);
    registerClickAction([onClick](brls::View*) {
        onClick();
        return true;
    });
    addGestureRecognizer(new brls::TapGestureRecognizer(this));
}

void BandItem::onFocusGained() {
    brls::View::onFocusGained();
    focusAmount_.reset();
    focusAmount_.addStep(1.0f, 110, tweeny::easing::quadraticOut);
    focusAmount_.start();
    if (onFocus_) {
        onFocus_();
    }
}

void BandItem::onFocusLost() {
    brls::View::onFocusLost();
    focusAmount_.reset();
    focusAmount_.addStep(0.0f, 110, tweeny::easing::quadraticOut);
    focusAmount_.start();
}

// Nomes compridos: a letra encolhe um pouco e, se ainda não couber, o fim é cortado.
// Em foco a letra cresce só até onde o nome ainda cabe.
const std::string& BandItem::fit(NVGcontext* vg, float maxWidth) {
    if (fittedWidth_ >= 0) {
        return fitted_;
    }
    fitted_ = text_;
    fittedWidth_ = nvgTextBounds(vg, 0, 0, fitted_.c_str(), nullptr, nullptr);
    if (fittedWidth_ > maxWidth) {
        const float shrink = std::max(0.76f, maxWidth / fittedWidth_);
        look_.size *= shrink;
        nvgFontSize(vg, look_.size);
        fittedWidth_ = nvgTextBounds(vg, 0, 0, fitted_.c_str(), nullptr, nullptr);
    }
    std::string cut = text_;
    while (fittedWidth_ > maxWidth + 0.5f && cut.size() > 1) {
        do {
            cut.pop_back();
        } while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0x80) != 0);
        fitted_ = cut + "…";
        fittedWidth_ = nvgTextBounds(vg, 0, 0, fitted_.c_str(), nullptr, nullptr);
    }
    return fitted_;
}

void BandItem::draw(NVGcontext* vg, float x, float y, float, float height, brls::Style, brls::FrameContext*) {
    const float focus = focusAmount_.getValue();
    const float middle = y + height / 2;
    if (focus > 0.01f) {
        const float bandHeight = height + (look_.bandHeight - height) * focus;
        // A faixa termina na borda inclinada do painel, onde começa a figura.
        const float top = middle - bandHeight / 2;
        const float right = x + look_.panel - top * kSlant - 80 * (1 - focus);
        NVGcolor band = look_.band();
        band.a *= focus;
        nvgBeginPath(vg);
        nvgMoveTo(vg, x, middle - bandHeight / 2);
        nvgLineTo(vg, right, top);
        nvgLineTo(vg, right - bandHeight * kSlant, middle + bandHeight / 2);
        nvgLineTo(vg, x, middle + bandHeight / 2);
        nvgClosePath(vg);
        nvgFillColor(vg, a(band));
        nvgFill(vg);
    }

    nvgSave(vg);
    nvgTranslate(vg, x + look_.textX, middle);
    nvgSkewX(vg, -std::atan(kSlant));
    nvgFontFaceId(vg, comic::TitleFont());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFontSize(vg, look_.size);
    const float room = look_.textWidth - look_.textX - 36 - (mark_ ? 34 : 0) - (badge_.empty() ? 0 : 70);
    const std::string& text = fit(vg, room);
    const float grown = std::min(look_.focusSize, look_.size * room / std::max(1.0f, fittedWidth_));
    const float size = look_.size + (std::max(look_.size, grown) - look_.size) * focus;
    nvgFontSize(vg, size);
    nvgFillColor(vg, a(focus > 0.5f ? look_.bandText() : palette::text()));
    nvgText(vg, 0, size * 0.045f, text.c_str(), nullptr);  // centro visual das maiúsculas
    float cursor = fittedWidth_ * size / look_.size + 18;

    if (mark_) {
        const NVGcolor ink = a(focus > 0.5f ? look_.bandText() : palette::ok());
        nvgLineCap(vg, NVG_BUTT);
        nvgLineJoin(vg, NVG_MITER);
        nvgBeginPath(vg);
        nvgMoveTo(vg, cursor, 0);
        nvgLineTo(vg, cursor + 6, 7);
        nvgLineTo(vg, cursor + 18, -8);
        nvgStrokeWidth(vg, 5);
        nvgStrokeColor(vg, ink);
        nvgStroke(vg);
        cursor += 34;
    }
    if (!badge_.empty()) {
        nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
        nvgFontSize(vg, 23);
        const float badgeWidth = nvgTextBounds(vg, 0, 0, badge_.c_str(), nullptr, nullptr) + 24;
        nvgBeginPath(vg);
        nvgRect(vg, cursor, -16, badgeWidth, 32);
        nvgFillColor(vg, a(palette::yellow()));
        nvgFill(vg);
        nvgFillColor(vg, a(palette::black()));
        nvgText(vg, cursor + 12, 0, badge_.c_str(), nullptr);
    }
    nvgRestore(vg);
}

// ------------------------------------------------------------------- ThumbCard
ThumbCard::ThumbCard(const mil::CatalogEntry& entry, std::function<void()> onFocus)
    : onFocus_(std::move(onFocus)), installed_(CatalogStore::instance().isInstalled(entry)) {
    setWidth(kWidth);
    setHeight(kHeight);
    setMarginRight(4);
    setFocusable(true);
    setHideHighlight(true);
    // cardUrl: capa já reduzida pelo catálogo (~35 KB em vez de ~500 KB).
    setUrl(!entry.cardUrl.empty()    ? entry.cardUrl
           : !entry.coverUrl.empty() ? entry.coverUrl
                                     : entry.thumbnailUrl,
           static_cast<int>(kWidth), static_cast<int>(kHeight));
    const std::string id = entry.id;
    registerClickAction([id](brls::View*) {
        OpenDetails(id);
        return true;
    });
    addGestureRecognizer(new brls::TapGestureRecognizer(this));
}

void ThumbCard::onFocusGained() {
    SlantImage::onFocusGained();
    if (onFocus_) {
        onFocus_();
    }
}

void ThumbCard::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                     brls::FrameContext* ctx) {
    comic::FillSlant(vg, x, y, width, height, a(isFocused() ? palette::yellow() : palette::black()));
    SlantImage::draw(vg, x + 6, y + 5, width - 12, height - 10, style, ctx);
    if (installed_) {
        comic::FillSlant(vg, x + width - 50, y + 5, 42, 28, a(palette::ok()));
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + width - 37, y + 19);
        nvgLineTo(vg, x + width - 31, y + 25);
        nvgLineTo(vg, x + width - 20, y + 12);
        nvgStrokeWidth(vg, 4);
        nvgStrokeColor(vg, a(palette::okText()));
        nvgStroke(vg);
    }
}

// --------------------------------------------------------------------- Rótulos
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

std::string EntrySubtitle(const mil::CatalogEntry& entry) {
    std::string text = ContentTypeLabel(entry);
    if (!entry.packageVersion.empty()) {
        text += "  •  v" + entry.packageVersion;
    }
    if (entry.size > 0) {
        text += "  •  " + FormatBytes(entry.size);
    }
    return text;
}

void ShowEntryArt(ArtView* art, const mil::CatalogEntry& entry) {
    const bool extra = entry.section == mil::ContentSection::Cheats || entry.section == mil::ContentSection::SaveGames;
    if (extra && !entry.iconUrl.empty() && entry.iconUrl != entry.coverUrl) {
        // Trapaças e saves: primeiro o ícone (do próprio console, se o jogo está nele),
        // que fica na tela se a capa não carregar.
        art->show(entry.iconUrl, entry.coverUrl, true);
    } else if (entry.cardUrl.empty() && entry.coverUrl.empty()) {
        art->show(!entry.iconUrl.empty() ? entry.iconUrl : entry.thumbnailUrl, "", true);
    } else {
        art->show(entry.cardUrl, entry.coverUrl, false);
    }
}

void OpenDetails(const std::string& entryId) { brls::Application::pushActivity(new DetailsActivity(entryId)); }

}  // namespace hub
