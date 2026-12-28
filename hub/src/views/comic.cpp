#include "views/comic.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <utility>
#include <vector>

#include "app/services.hpp"

#if defined(__SWITCH__)
#include <switch.h>
#endif

namespace hub {

namespace comic {

int TitleFont() {
    static int font = -1;
    if (font < 0) {
        if (brls::Application::loadFontFromFile("mil-title", BRLS_ASSET("font/anton.ttf"))) {
            font = brls::Application::getFont("mil-title");
            // Nomes com letras fora da Anton (japonês, símbolos) caem na fonte do sistema.
            nvgAddFallbackFontId(brls::Application::getNVGContext(), font, brls::Application::getFont(brls::FONT_REGULAR));
        } else {
            font = brls::Application::getFont(brls::FONT_REGULAR);
        }
    }
    return font;
}

std::string Upper(const std::string& text) {
    std::string out = text;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(out[i]);
        if (c >= 'a' && c <= 'z') {
            out[i] = static_cast<char>(c - 32);
        } else if (c == 0xC3 && i + 1 < out.size()) {
            const unsigned char next = static_cast<unsigned char>(out[++i]);
            if (next >= 0xA0 && next <= 0xBE && next != 0xB7) {  // à..þ, menos ÷
                out[i] = static_cast<char>(next - 0x20);
            }
        } else if (c >= 0xC2) {
            // Outra sequência UTF-8: pula os bytes de continuação.
            while (i + 1 < out.size() && (static_cast<unsigned char>(out[i + 1]) & 0xC0) == 0x80) {
                ++i;
            }
        }
    }
    return out;
}

std::string Shorten(const std::string& text, std::size_t maxChars) {
    std::size_t chars = 0;
    std::size_t lastSpace = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) {
            continue;
        }
        if (chars++ >= maxChars) {
            return text.substr(0, lastSpace > 0 ? lastSpace : i) + "…";
        }
        if (text[i] == ' ') {
            lastSpace = i;
        }
    }
    return text;
}

void SlantPath(NVGcontext* vg, float x, float y, float width, float height) {
    const float k = height * kSlant;
    nvgBeginPath(vg);
    nvgMoveTo(vg, x + k, y);
    nvgLineTo(vg, x + width, y);
    nvgLineTo(vg, x + width - k, y + height);
    nvgLineTo(vg, x, y + height);
    nvgClosePath(vg);
}

void FillSlant(NVGcontext* vg, float x, float y, float width, float height, NVGcolor color) {
    if (color.a <= 0) {
        return;
    }
    SlantPath(vg, x, y, width, height);
    nvgFillColor(vg, color);
    nvgFill(vg);
}

NVGpaint Halftone(NVGcontext* vg, NVGcolor color) {
    constexpr int kTile = 16;
    static int texture = 0;
    if (texture == 0) {
        // Dois pontos por azulejo, desencontrados.
        std::vector<unsigned char> pixels(kTile * kTile * 4, 255);
        for (int y = 0; y < kTile; ++y) {
            for (int x = 0; x < kTile; ++x) {
                float cover = 0;
                for (const auto& [cx, cy] : {std::pair<float, float>{4, 4}, {12, 12}}) {
                    const float distance = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                    cover = std::max(cover, std::clamp(3.1f - distance, 0.0f, 1.0f));
                }
                pixels[(y * kTile + x) * 4 + 3] = static_cast<unsigned char>(cover * 255);
            }
        }
        texture = nvgCreateImageRGBA(vg, kTile, kTile, NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY, pixels.data());
    }
    NVGpaint paint = nvgImagePattern(vg, 0, 0, kTile, kTile, 0, texture, 1);
    paint.innerColor = color;
    paint.outerColor = color;
    return paint;
}

namespace {

// Mesmo traçado do logo do site (viewBox 105 105 780 1185).
void Bulb(NVGcontext* vg) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, 442, 922);
    nvgBezierTo(vg, 400, 855, 320, 790, 262, 712);
    nvgBezierTo(vg, 210, 642, 181, 570, 181, 495);
    nvgArc(vg, 492, 495, 311, NVG_PI, 2 * NVG_PI, NVG_CW);
    nvgBezierTo(vg, 803, 580, 775, 650, 738, 712);
    nvgBezierTo(vg, 700, 775, 680, 830, 674, 885);
    nvgClosePath(vg);
}

void Polygon(NVGcontext* vg, std::initializer_list<std::pair<float, float>> points) {
    bool first = true;
    for (const auto& [x, y] : points) {
        first ? nvgMoveTo(vg, x, y) : nvgLineTo(vg, x, y);
        first = false;
    }
    nvgClosePath(vg);
}

void Base(NVGcontext* vg) {
    nvgBeginPath(vg);
    Polygon(vg, {{422, 940}, {710, 890}, {737, 1066}, {706, 1135}, {670, 1200}, {582, 1217}, {513, 1160}, {474, 1143}});
}

void Wires(NVGcontext* vg) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, 280, 655);
    nvgBezierTo(vg, 300, 745, 372, 735, 430, 792);
    nvgBezierTo(vg, 470, 830, 478, 872, 488, 925);
    nvgMoveTo(vg, 746, 606);
    nvgBezierTo(vg, 740, 684, 680, 700, 632, 746);
    nvgBezierTo(vg, 586, 790, 588, 842, 594, 905);
}

void Letters(NVGcontext* vg) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, 272, 630);
    nvgBezierTo(vg, 258, 606, 284, 604, 285, 578);
    nvgLineTo(vg, 300, 428);
    nvgLineTo(vg, 374, 540);
    nvgLineTo(vg, 443, 400);
    nvgLineTo(vg, 487, 584);
    nvgQuadTo(vg, 490, 598, 500, 598);
    nvgMoveTo(vg, 517, 396);
    nvgLineTo(vg, 542, 389);
    nvgMoveTo(vg, 529, 394);
    nvgLineTo(vg, 556, 574);
    nvgMoveTo(vg, 533, 581);
    nvgLineTo(vg, 580, 569);
    nvgMoveTo(vg, 607, 364);
    nvgLineTo(vg, 633, 561);
    nvgLineTo(vg, 736, 532);
    nvgBezierTo(vg, 776, 524, 778, 568, 750, 580);
}

void Stroke(NVGcontext* vg, float width, NVGcolor color) {
    nvgStrokeWidth(vg, width);
    nvgStrokeColor(vg, color);
    nvgStroke(vg);
}

}  // namespace

void Lamp(NVGcontext* vg, float x, float y, float height, float level, float alpha) {
    const NVGcolor white = palette::white();
    const NVGcolor black = palette::black();
    const NVGcolor yellow = palette::yellow();
    const bool lit = level > 0.001f;
    const NVGcolor amber = lit ? nvgRGB(255, 168, 0) : nvgRGB(141, 141, 141);
    const NVGcolor core = lit ? yellow : nvgRGB(189, 189, 189);
    const float scale = height / 1185.0f;

    nvgSave(vg);
    nvgGlobalAlpha(vg, alpha);
    nvgTranslate(vg, x, y);
    nvgScale(vg, scale, scale);
    nvgTranslate(vg, -105, -105);
    nvgLineJoin(vg, NVG_ROUND);
    nvgLineCap(vg, NVG_ROUND);

    // Contorno branco e traço preto, por fora do vidro e da rosca.
    for (const auto& [width, color] : {std::pair<float, NVGcolor>{112, white}, {60, black}}) {
        for (auto* shape : {&Bulb, &Base}) {
            shape(vg);
            nvgFillColor(vg, color);
            nvgFill(vg);
            Stroke(vg, width, color);
        }
    }
    Bulb(vg);
    nvgFillColor(vg, nvgRGB(220, 220, 220));
    nvgFill(vg);
    if (lit) {
        nvgSave(vg);
        const float top = 180 + (1 - std::min(1.0f, level)) * 740;
        nvgIntersectScissor(vg, 105, top, 780, 1185);
        Bulb(vg);
        nvgFillColor(vg, yellow);
        nvgFill(vg);
        nvgRestore(vg);
    }
    nvgBeginPath(vg);
    nvgMoveTo(vg, 241, 390);
    nvgBezierTo(vg, 268, 322, 318, 268, 388, 242);
    Stroke(vg, 34, white);

    Wires(vg);
    Stroke(vg, 54, black);
    Stroke(vg, 32, amber);
    Stroke(vg, 13, white);
    Letters(vg);
    Stroke(vg, 88, black);
    Stroke(vg, 62, amber);
    Stroke(vg, 46, core);
    Stroke(vg, 27, white);

    nvgBeginPath(vg);
    Polygon(vg, {{422, 940}, {710, 890}, {720, 938}, {437, 1020}});
    Polygon(vg, {{438, 1036}, {725, 953}, {734, 1000}, {447, 1085}});
    Polygon(vg, {{458, 1097}, {727, 1018}, {737, 1066}, {474, 1143}});
    Polygon(vg, {{513, 1160}, {712, 1102}, {706, 1135}, {670, 1200}, {582, 1217}});
    nvgFillColor(vg, white);
    nvgFill(vg);
    nvgRestore(vg);
}

}  // namespace comic

// --------------------------------------------------------------------- Rótulos
void ThemedLabel::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                       brls::FrameContext* ctx) {
    textColor = color_();
    brls::Label::draw(vg, x, y, width, height, style, ctx);
}

TitleLabel::TitleLabel(const std::string& text, float size, Role color) : ThemedLabel(color) {
    font = comic::TitleFont();
    setFontSize(size);
    setTitle(text);
}

void TitleLabel::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                      brls::FrameContext* ctx) {
    nvgSave(vg);
    nvgTranslate(vg, x, y + height / 2);
    nvgSkewX(vg, -std::atan(kSlant));
    nvgTranslate(vg, -x, -(y + height / 2));
    ThemedLabel::draw(vg, x, y, width, height, style, ctx);
    nvgRestore(vg);
}

namespace {
template <typename T>
T* Configure(T* label, bool wrap) {
    label->setSingleLine(!wrap);
    if (wrap) {
        label->setLineHeight(1.35f);
        label->setShrink(0);  // texto longo cresce em altura, não é cortado pelo pai
    }
    return label;
}
}  // namespace

ThemedLabel* MakeLabel(const std::string& text, float size, Role color, bool wrap) {
    auto* label = new ThemedLabel(color);
    label->setText(text);
    label->setFontSize(size);
    return Configure(label, wrap);
}

TitleLabel* MakeTitle(const std::string& text, float size, Role color, bool wrap) {
    auto* label = Configure(new TitleLabel(text, size, color), wrap);
    if (wrap) {
        label->setLineHeight(1.12f);  // só o que os acentos pedem
    }
    return label;
}

// ------------------------------------------------------------------- Faixas
SlantBox::SlantBox(brls::Axis axis, Role background) : brls::Box(axis), background_(background) {
    setHideHighlight(true);  // o contorno de foco é desenhado aqui, inclinado
}

void SlantBox::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                    brls::FrameContext* ctx) {
    comic::FillSlant(vg, x, y, width, height, a(background_()));
    if (isFocused()) {
        comic::SlantPath(vg, x + 2, y + 2, width - 4, height - 4);
        nvgLineJoin(vg, NVG_MITER);
        nvgStrokeWidth(vg, 5);
        nvgStrokeColor(vg, a(palette::accent()));
        nvgStroke(vg);
    }
    brls::Box::draw(vg, x, y, width, height, style, ctx);
}

SidePanel::SidePanel(float top, bool halftone) : halftone_(halftone) {
    setPositionType(brls::PositionType::ABSOLUTE);
    setPositionTop(0);
    setPositionLeft(0);
    setWidth(top);
    setHeight(kPageHeight);
}

void SidePanel::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) {
    const float bottom = width - height * kSlant;
    const auto path = [&](float extra) {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x, y);
        nvgLineTo(vg, x + width + extra, y);
        nvgLineTo(vg, x + bottom + extra, y + height);
        nvgLineTo(vg, x, y + height);
        nvgClosePath(vg);
    };
    path(9);
    nvgFillColor(vg, a(halftone_ ? palette::white() : palette::edge()));
    nvgFill(vg);
    path(0);
    nvgFillColor(vg, a(halftone_ ? palette::red() : palette::panel()));
    nvgFill(vg);
    if (halftone_) {
        nvgFillPaint(vg, a(comic::Halftone(vg, nvgRGBA(10, 10, 10, 190))));
        nvgFill(vg);
        // A retícula some em direção ao alto.
        NVGcolor none = palette::red();
        none.a = 0;
        nvgFillPaint(vg, a(nvgLinearGradient(vg, x + width * 0.35f, y + height * 0.42f, x, y + height, palette::red(), none)));
        nvgFill(vg);
    }
}

LampView::LampView(float height) {
    setHeight(height);
    setWidth(height * 780 / 1185);
}

void LampView::draw(NVGcontext* vg, float x, float y, float, float height, brls::Style, brls::FrameContext*) {
    level_ += (target_ - level_) * 0.18f;  // enche e esvazia suave
    if (std::fabs(target_ - level_) < 0.005f) {
        level_ = target_;
    }
    comic::Lamp(vg, x, y, height, level_, getAlpha());
}

// ------------------------------------------------------------------- Imagens
namespace {
// Preenche (cover) o retângulo com a textura, centrada.
NVGpaint CoverPaint(NVGcontext* vg, int texture, float iw, float ih, float x, float y, float width, float height) {
    const float scale = std::max(width / iw, height / ih);
    const float w = iw * scale;
    const float h = ih * scale;
    return nvgImagePattern(vg, x + (width - w) / 2, y + (height - h) / 2, w, h, 0, texture, 1);
}
}  // namespace

void SlantImage::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) {
    prepare(vg, x, y, width, height);
    comic::FillSlant(vg, x, y, width, height, a(palette::surfaceStrong()));
    if (texture != 0 && originalImageWidth > 0) {
        comic::SlantPath(vg, x, y, width, height);
        nvgFillPaint(vg, a(CoverPaint(vg, texture, originalImageWidth, originalImageHeight, x, y, width, height)));
        nvgFill(vg);
    }
}

ArtView::ArtView(float left, float width) {
    setPositionType(brls::PositionType::ABSOLUTE);
    setPositionTop(0);
    setPositionLeft(left);
    setWidth(width);
    setHeight(kPageHeight);
}

void ArtView::show(const std::string& preview, const std::string& full, bool icon) {
    if (preview == preview_ && full == full_) {
        return;
    }
    preview_ = preview;
    full_ = full;
    icon_ = icon;
    changedAt_ = brls::getCPUTimeUsec();
    stale_ = true;
    step_ = 0;
}

void ArtView::innerSetImage(int newTexture) {
    brls::Image::innerSetImage(newTexture);
    loaded_ = url();
    shownIsIcon_ = icon_ && loaded_ == preview_;
    if (stale_) {
        loadedAt_ = brls::getCPUTimeUsec();
        stale_ = false;
    }
}

void ArtView::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) {
    const brls::Time now = brls::getCPUTimeUsec();
    // Só pede a arte quando o foco para um instante: percorrer a lista não baixa tudo.
    if (step_ == 0 && now - changedAt_ > 160000) {
        const std::string& first = preview_.empty() ? full_ : preview_;
        step_ = (preview_.empty() || full_.empty() || full_ == preview_) ? 2 : 1;
        if (texture != 0 && !first.empty() && loaded_ == first && url() == first) {
            stale_ = false;  // voltou para a que já está na tela
        } else {
            setUrl(first, 960, 540);
        }
    } else if (step_ == 1 && !stale_ && now - changedAt_ > 700000) {
        step_ = 2;
        setUrl(full_, 960, 540);
    }
    prepare(vg, x, y, width, height);

    const auto path = [&]() {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + height * kSlant, y);
        nvgLineTo(vg, x + width, y);
        nvgLineTo(vg, x + width, y + height);
        nvgLineTo(vg, x, y + height);
        nvgClosePath(vg);
    };
    path();
    nvgFillColor(vg, a(palette::red()));
    nvgFill(vg);
    nvgFillPaint(vg, a(comic::Halftone(vg, nvgRGBA(10, 10, 10, 90))));
    nvgFill(vg);
    if (texture == 0 || originalImageWidth <= 0) {
        return;
    }
    const float shown = stale_ ? 1.0f - static_cast<float>(now - changedAt_) / 160000.0f
                               : static_cast<float>(now - loadedAt_) / 180000.0f;
    const float alpha = std::clamp(shown, 0.0f, 1.0f);
    if (alpha <= 0) {
        return;
    }
    NVGpaint paint;
    if (shownIsIcon_) {
        constexpr float kSide = 330;
        const float left = x + (width + height * kSlant * 0.6f - kSide) / 2;
        const float top = y + 84;
        comic::FillSlant(vg, left - 7, top - 6, kSide + 14, kSide + 12, a(nvgRGBAf(0.04f, 0.04f, 0.04f, alpha)));
        comic::SlantPath(vg, left, top, kSide, kSide);
        paint = CoverPaint(vg, texture, originalImageWidth, originalImageHeight, left, top, kSide, kSide);
    } else {
        path();
        paint = CoverPaint(vg, texture, originalImageWidth, originalImageHeight, x, y, width, height);
    }
    paint.innerColor.a *= alpha;
    nvgFillPaint(vg, a(paint));
    nvgFill(vg);
}

// ------------------------------------------------------------ Lâmpada do topo
namespace {

struct Activity {
    std::size_t count = 0;  // na fila, baixando ou instalando
    float progress = 0;     // de todos juntos, 0 a 1
};

Activity ActiveDownloads() {
    Activity activity;
    float done = 0;
    for (const DownloadItem& item : DownloadManager::instance().snapshot()) {
        if (item.state == DownloadState::Installing) {
            done += 1;
            ++activity.count;
        } else if (item.state == DownloadState::Queued || item.state == DownloadState::Downloading) {
            done += item.totalBytes > 0 ? static_cast<float>(item.downloadedBytes) / item.totalBytes : 0.0f;
            ++activity.count;
        }
    }
    activity.progress = activity.count > 0 ? done / activity.count : 0.0f;
    return activity;
}

}  // namespace

StatusLamp::StatusLamp(float height) : brls::Box(brls::Axis::ROW) {
    setShrink(0);
    lamp_ = new LampView(height);
    addView(lamp_);
    // O toque é na caixa: uma vista simples só o recebe se puder ter o foco.
    addGestureRecognizer(new brls::TapGestureRecognizer([](brls::TapGestureStatus status, brls::Sound*) {
        if (status.state == brls::GestureState::END) {
            theme::Toggle();
        }
    }));
    refresh();
    listener_ = DownloadManager::instance().addListener([this]() { refresh(); });
}

StatusLamp::~StatusLamp() { DownloadManager::instance().removeListener(listener_); }

void StatusLamp::refresh() {
    const Activity activity = ActiveDownloads();
    lamp_->setLevel(activity.count > 0 ? std::max(0.04f, activity.progress) : 1.0f);
}

// -------------------------------------------------------------- Barra inferior
namespace {

// Rede e bateria: consultadas fora da thread da interface, a cada 5 s.
struct SystemStatus {
    std::atomic<int> wifi{-1};  // -1 sem rede, 0 a 3 sinal, 4 cabo
    std::atomic<int> battery{100};
    std::atomic<bool> charging{false};
    brls::Time checkedAt = 0;
};
SystemStatus g_status;

bool ShowStatus() {
#if defined(__SWITCH__)
    return true;
#else
    // O PC não tem estes dados; os testes ligam com valores fixos para ver a barra completa.
    static const bool fake = std::getenv("MIL_HUB_FAKE_STATUS") != nullptr;
    return fake;
#endif
}

void PollStatus() {
    const brls::Time now = brls::getCPUTimeUsec();
    if (g_status.checkedAt != 0 && now - g_status.checkedAt < 5000000) {
        return;
    }
    g_status.checkedAt = now;
#if defined(__SWITCH__)
    brls::async([]() {
        // Uma chamada só, a que os emuladores também atendem (a mesma do borealis).
        NifmInternetConnectionType type{};
        u32 signal = 0;
        NifmInternetConnectionStatus status{};
        if (R_FAILED(nifmGetInternetConnectionStatus(&type, &signal, &status))) {
            g_status.wifi = -1;
        } else {
            g_status.wifi = type == NifmInternetConnectionType_Ethernet ? 4 : std::min<int>(3, static_cast<int>(signal));
        }
        g_status.battery = brls::Application::getPlatform()->getBatteryLevel();
        g_status.charging = brls::Application::getPlatform()->isBatteryCharging();
    });
#else
    g_status.wifi = 3;
    g_status.battery = 82;
#endif
}

class NetworkIcon : public brls::View {
public:
    NetworkIcon() {
        setWidth(28);
        setHeight(24);
    }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) override {
        PollStatus();
        const int level = g_status.wifi;
        const NVGcolor on = a(palette::text());
        const NVGcolor off = a(palette::surfaceStrong());
        const float cx = x + width / 2;
        const float cy = y + height - 3;
        nvgLineCap(vg, NVG_BUTT);
        if (level == 4) {  // cabo: tomada de rede
            nvgBeginPath(vg);
            nvgRect(vg, cx - 10, y + 3, 20, 14);
            nvgRect(vg, cx - 4, y + 17, 8, 5);
            nvgFillColor(vg, on);
            nvgFill(vg);
            return;
        }
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy - 1, 3);
        nvgFillColor(vg, level >= 0 ? on : off);
        nvgFill(vg);
        for (int i = 1; i <= 3; ++i) {
            nvgBeginPath(vg);
            nvgArc(vg, cx, cy, 2 + i * 5.5f, -NVG_PI * 0.75f, -NVG_PI * 0.25f, NVG_CW);
            nvgStrokeWidth(vg, 3.2f);
            nvgStrokeColor(vg, level >= i ? on : off);
            nvgStroke(vg);
        }
        if (level < 0) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, cx - 10, y + 2);
            nvgLineTo(vg, cx + 10, y + height - 1);
            nvgStrokeWidth(vg, 3);
            nvgStrokeColor(vg, a(palette::danger()));
            nvgStroke(vg);
        }
    }
};

class BatteryIcon : public brls::View {
public:
    BatteryIcon() {
        setWidth(34);
        setHeight(18);
    }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) override {
        const int level = std::clamp<int>(g_status.battery, 0, 100);
        nvgLineJoin(vg, NVG_MITER);
        nvgBeginPath(vg);
        nvgRect(vg, x + 1, y + 1, width - 6, height - 2);
        nvgStrokeWidth(vg, 2);
        nvgStrokeColor(vg, a(palette::text()));
        nvgStroke(vg);
        nvgBeginPath(vg);
        nvgRect(vg, x + width - 4, y + 5, 3, height - 10);
        nvgFillColor(vg, a(palette::text()));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRect(vg, x + 4, y + 4, (width - 12) * level / 100, height - 8);
        nvgFillColor(vg, a(g_status.charging ? palette::ok() : level <= 15 ? palette::danger() : palette::text()));
        nvgFill(vg);
    }
};

class ClockLabel : public ThemedLabel {
public:
    ClockLabel() : ThemedLabel(palette::text) {
        setFontSize(21);
        setSingleLine(true);
        refresh();
    }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override {
        refresh();
        ThemedLabel::draw(vg, x, y, width, height, style, ctx);
    }

private:
    void refresh() {
        const std::time_t now = std::time(nullptr);
        const long minute = static_cast<long>(now / 60);
        if (minute == minute_) {
            return;  // o texto só muda (e remede) uma vez por minuto
        }
        minute_ = minute;
        std::tm local{};
        localtime_r(&now, &local);
        char text[8];
        std::strftime(text, sizeof(text), "%H:%M", &local);
        setText(text);
    }
    long minute_ = -1;
};

}  // namespace

HubBottomBar::HubBottomBar() : brls::Box(brls::Axis::ROW) {
    setHeight(kBarHeight);
    setShrink(0);
    setPadding(0, 24, 0, 30);
    setAlignItems(brls::AlignItems::CENTER);

    auto* storage = new brls::Box(brls::Axis::COLUMN);
    storage->setShrink(0);
    storage->setMarginRight(20);
    sd_ = MakeLabel("", 16, palette::accent);
    nand_ = MakeLabel("", 16, palette::accent);
    storage->addView(sd_);
    storage->addView(nand_);
    addView(storage);

    if (ShowStatus()) {
        auto* network = new NetworkIcon();
        network->setMarginRight(14);
        addView(network);
        auto* battery = new BatteryIcon();
        battery->setMarginRight(14);
        addView(battery);
    }
    auto* clock = new ClockLabel();
    clock->setShrink(0);
    addView(clock);

    auto* spacer = new brls::Box();
    spacer->setGrow(1);
    addView(spacer);
    addView(new brls::Hints());

    refreshStorage();
    activeCount_ = ActiveDownloads().count;
    listener_ = DownloadManager::instance().addListener([this]() {
        // Espaço livre: só quando a fila muda, não a cada progresso.
        const std::size_t active = ActiveDownloads().count;
        if (active != activeCount_) {
            activeCount_ = active;
            refreshStorage();
        }
    });
}

HubBottomBar::~HubBottomBar() { DownloadManager::instance().removeListener(listener_); }

void HubBottomBar::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                        brls::FrameContext* ctx) {
    nvgBeginPath(vg);
    nvgRect(vg, x, y, width, height);
    nvgFillColor(vg, a(palette::panel()));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, x, y, width, 3);
    nvgFillColor(vg, a(palette::edge()));
    nvgFill(vg);
    brls::Box::draw(vg, x, y, width, height, style, ctx);
}

void HubBottomBar::refreshStorage() {
    const auto set = [](ThemedLabel* label, const std::string& text) {
        label->setText(text);
        label->setVisibility(text.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
    };
    set(sd_, FreeSpaceLabel());
    set(nand_, NandFreeSpaceLabel());
}

}  // namespace hub
