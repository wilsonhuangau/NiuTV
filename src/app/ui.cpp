#include "app/ui.hpp"

#include <glad/glad.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

#include <cstdio>

#include "core/image_decode.hpp"

namespace ui {

using namespace brls;

void setImageData(Image* img, const std::string& bytes) {
    if (bytes.empty()) return;
    if (fn::sniffImage(bytes) == fn::ImageFormat::Webp) {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        if (!fn::decodeWebp(bytes, w, h, px)) return;
        int tex = nvgCreateImageRGBA(Application::getNVGContext(), w, h, 0, px.data());
        if (tex) img->innerSetImage(tex);
        return;
    }
    img->setImageFromMem((const unsigned char*)bytes.data(), (int)bytes.size());
}

void loadImage(Image* img, const std::string& path, int width, fn::Alive alive) {
    if (path.empty()) return;
    fn::ImageCache::instance().getAsync(path, width, alive, [img](fn::ImageData d) {
        if (d) setImageData(img, *d);
    });
}

std::string fmtTime(int s) {
    if (s < 0) s = 0;
    char b[32];
    if (s >= 3600) snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    else snprintf(b, sizeof b, "%02d:%02d", s / 60, s % 60);
    return b;
}

std::string fmtDuration(int s) {
    if (s <= 0) return "";
    int h = s / 3600, m = (s / 60) % 60;
    if (h > 0) return std::to_string(h) + "小时" + (m ? std::to_string(m) + "分" : "");
    return std::to_string(std::max(1, m)) + "分钟";
}

Label* label(const std::string& text, float size, NVGcolor color) {
    auto* l = new Label();
    l->setText(text);
    l->setFontSize(size);
    l->setTextColor(color);
    return l;
}

Box* sectionTitle(const std::string& text) {
    auto* row = new Box(Axis::ROW);
    row->setAlignItems(AlignItems::CENTER);
    row->setMargins(14, 4, 10, 4);
    auto* bar = new Box();
    bar->setWidth(5);
    bar->setHeight(22);
    bar->setCornerRadius(2);
    bar->setBackgroundColor(accent());
    bar->setMarginRight(10);
    row->addView(bar);
    row->addView(label(text, 24));
    return row;
}

Box* accentButton(const std::string& text, float width, float height, std::function<void()> onClick, bool primary) {
    auto* b = new Box(Axis::ROW);
    b->setFocusable(true);
    if (width > 0) b->setWidth(width);
    b->setHeight(height);
    b->setCornerRadius(8);
    b->setJustifyContent(JustifyContent::CENTER);
    b->setAlignItems(AlignItems::CENTER);
    b->setBackgroundColor(primary ? accent() : nvgRGBA(255, 255, 255, 30));
    b->setHideHighlightBackground(true);  // keep the blue fill when focused, only the border shows
    b->addView(label(text, 21));
    b->registerClickAction([onClick](View*) {
        onClick();
        return true;
    });
    return b;
}

static bool isInside(View* v, View* container) {
    for (View* p = v; p; p = p->getParent())
        if (p == container) return true;
    return false;
}

void moveFocusOutOf(View* container, View* fallback) {
    if (!container || !isInside(Application::getCurrentFocus(), container)) return;
    if (fallback && !isInside(fallback->getDefaultFocus(), container)) {
        Application::giveFocus(fallback);
        return;
    }
    // No usable fallback: the nearest ancestor whose default focus lies outside the container (e.g. the tab bar).
    for (View* a = container->getParent(); a; a = a->getParent()) {
        View* df = a->getDefaultFocus();
        if (df && !isInside(df, container)) {
            Application::giveFocus(df);
            return;
        }
    }
}

void setButtonText(Box* b, const std::string& text) {
    if (!b->getChildren().empty()) static_cast<Label*>(b->getChildren()[0])->setText(text);
}

ScrollingFrame* scroller(Box** column, float padTop, float padSide) {
    auto* frame = new ScrollingFrame();
    frame->setGrow(1.0f);
    // CENTERED: borealis' default behaviour refuses to move focus to a row that is not fully visible
    // (it needs a held button to scroll first), which makes tall poster rows unreachable with a tap.
    frame->setScrollingBehavior(ScrollingBehavior::CENTERED);
    auto* box = new Box(Axis::COLUMN);
    box->setPadding(padTop, padSide, 40, padSide);
    frame->setContentView(box);
    *column = box;
    return frame;
}

void openKeyboard(const std::string& header, const std::string& initial, std::function<void(std::string)> cb,
                  int maxLen, bool password) {
#ifdef __SWITCH__
    if (password) {
        SwkbdConfig c;
        if (R_SUCCEEDED(swkbdCreate(&c, 0))) {
            swkbdConfigMakePresetPassword(&c);
            swkbdConfigSetHeaderText(&c, header.c_str());
            swkbdConfigSetInitialText(&c, initial.c_str());
            swkbdConfigSetStringLenMax(&c, maxLen);
            char buf[0x100] = {0};
            if (R_SUCCEEDED(swkbdShow(&c, buf, sizeof buf))) cb(buf);
            swkbdClose(&c);
            return;
        }
    }
#endif
    (void)password;
    Application::getImeManager()->openForText([cb](std::string t) { cb(t); }, header, "", maxLen, initial);
}

// ------------------------------------------------------------------ cards
float MediaCard::cardHeight(CardShape shape, int width) {
    float inner = width - 12;
    float img = shape == CardShape::Poster ? inner * 1.5f : inner * 9.0f / 16.0f;
    return img + 12 + 8 + 20 + 18 + 14;
}

MediaCard::MediaCard(const fn::MediaItem& it, CardShape shape, int width, bool episodeLabel) : Box(Axis::COLUMN), item_(it) {
    setFocusable(true);
    setWidth(width);
    setMargins(0, 6, 10, 6);
    setPadding(6, 6, 6, 6);
    setCornerRadius(8);

    float inner = width - 12;
    float imgH = shape == CardShape::Poster ? inner * 1.5f : inner * 9.0f / 16.0f;

    auto* frame = new Box();
    frame->setWidth(inner);
    frame->setHeight(imgH);
    frame->setCornerRadius(6);
    frame->setBackgroundColor(placeholderBg());
    frame->setJustifyContent(JustifyContent::CENTER);
    frame->setAlignItems(AlignItems::CENTER);
    // placeholder glyph until the picture arrives
    auto* ph = label(it.title.empty() ? "" : it.title.substr(0, 3), 26, nvgRGB(0x55, 0x5C, 0x68));
    ph->setPositionType(PositionType::ABSOLUTE);
    ph->setPositionTop(imgH / 2 - 16);
    frame->addView(ph);

    auto* image = new Image();
    image->setWidth(inner);
    image->setHeight(imgH);
    image->setScalingType(ImageScalingType::FILL);
    image->setCornerRadius(6);
    image->setPositionType(PositionType::ABSOLUTE);
    image->setPositionTop(0);
    image->setPositionLeft(0);
    frame->addView(image);
    std::string path = shape == CardShape::Poster ? it.poster : (it.still.empty() ? it.poster : it.still);
    if (shape == CardShape::Landscape && !it.poster.empty() && it.type == "Episode") path = it.poster;
    loadImage(image, path, shape == CardShape::Poster ? 300 : 400, alive);

    // rating badge (top right) / watched tick (top left)
    if (it.rating > 0 && shape == CardShape::Poster) {
        auto* b = new Box();
        b->setPositionType(PositionType::ABSOLUTE);
        b->setPositionTop(6);
        b->setPositionRight(6);
        b->setPadding(2, 6, 2, 6);
        b->setCornerRadius(4);
        b->setBackgroundColor(nvgRGBA(0, 0, 0, 170));
        char r[16];
        snprintf(r, sizeof r, "%.1f", it.rating);
        b->addView(label(r, 14, nvgRGB(0xFF, 0xC8, 0x3D)));
        frame->addView(b);
    }
    if (it.watched) {
        auto* b = new Box();
        b->setPositionType(PositionType::ABSOLUTE);
        b->setPositionTop(6);
        b->setPositionLeft(6);
        b->setPadding(2, 6, 2, 6);
        b->setCornerRadius(4);
        b->setBackgroundColor(accent());
        b->addView(label("已看", 13));
        frame->addView(b);
    }
    if (it.progress() > 0.01f && !it.watched) {
        auto* bar = new Box();
        bar->setPositionType(PositionType::ABSOLUTE);
        bar->setPositionBottom(0);
        bar->setPositionLeft(0);
        bar->setWidth(inner);
        bar->setHeight(4);
        bar->setBackgroundColor(nvgRGBA(255, 255, 255, 70));
        auto* fill = new Box();
        fill->setWidth(inner * it.progress());
        fill->setHeight(4);
        fill->setBackgroundColor(accent());
        bar->addView(fill);
        frame->addView(bar);
    }
    addView(frame);

    std::string title = it.type == "Episode" && !it.tvTitle.empty() ? it.tvTitle : it.title;
    std::string sub = it.subtitle();
    if (episodeLabel) {
        // "第1集 风起云涌" (server titles are usually just the name)
        title = it.title;
        if (it.episodeNumber > 0 && title.find("第") != 0) title = "第" + std::to_string(it.episodeNumber) + "集 " + title;
        sub = fmtDuration(it.duration);
        if (it.watched) sub += (sub.empty() ? "" : " · ") + std::string("已看");
        else if (it.ts > 0 && it.duration > 0) sub += (sub.empty() ? "" : " · ") + std::string("看到 ") + fmtTime(it.ts);
    } else if (it.type == "Episode") {
        sub = "";
        if (it.seasonNumber > 0) sub += "第" + std::to_string(it.seasonNumber) + "季 ";
        if (it.episodeNumber > 0) sub += "第" + std::to_string(it.episodeNumber) + "集";
        if (it.ts > 0 && it.duration > 0 && !it.watched) sub += " · " + fmtTime(it.ts);
    }
    auto* t = label(title, 16);
    t->setSingleLine(true);
    t->setMarginTop(8);
    addView(t);
    auto* s = label(sub.empty() ? " " : sub, 13, textDim());
    s->setSingleLine(true);
    addView(s);
}

void MediaCard::setOnClick(std::function<void()> cb) {
    registerClickAction([cb](View*) {
        cb();
        return true;
    });
}

void MediaCard::setOnFocus(std::function<void()> cb) { getFocusEvent()->subscribe([cb](View*) { cb(); }); }

Box* moreCard(CardShape shape, int width, std::function<void()> onClick) {
    auto* b = new Box(Axis::COLUMN);
    b->setFocusable(true);
    b->setWidth(width);
    b->setHeight(MediaCard::cardHeight(shape, width) - 40);
    b->setMargins(0, 6, 10, 6);
    b->setCornerRadius(8);
    b->setJustifyContent(JustifyContent::CENTER);
    b->setAlignItems(AlignItems::CENTER);
    b->setBackgroundColor(nvgRGBA(255, 255, 255, 14));
    b->addView(label("更多", 22, textDim()));
    b->addView(label("›", 36, textDim()));
    b->registerClickAction([onClick](View*) {
        onClick();
        return true;
    });
    return b;
}

CardGrid::CardGrid(int perRow) : Box(Axis::COLUMN), perRow(perRow) {}

void CardGrid::add(View* card) {
    if (!row || n % perRow == 0) {
        row = new Box(Axis::ROW);
        addView(row);
    }
    row->addView(card);
    n++;
}

void CardGrid::clearCards() {
    moveFocusOutOf(this, nullptr);
    clearViews();
    row = nullptr;
    n = 0;
}

// ------------------------------------------------------------------ states
StateView::StateView() {
    setAxis(Axis::COLUMN);
    setGrow(1.0f);
}

void StateView::reset() {
    moveFocusOutOf(this, nullptr);
    clearViews();
    content_ = nullptr;
    setJustifyContent(JustifyContent::FLEX_START);
    setAlignItems(AlignItems::STRETCH);
}

void StateView::loading() {
    reset();
    setJustifyContent(JustifyContent::CENTER);
    setAlignItems(AlignItems::CENTER);
    auto* sp = new ProgressSpinner();
    sp->setWidth(48);
    sp->setHeight(48);
    addView(sp);
    auto* l = label("加载中…", 18, textDim());
    l->setMarginTop(14);
    addView(l);
}

void StateView::error(const std::string& msg, std::function<void()> retry) {
    reset();
    setJustifyContent(JustifyContent::CENTER);
    setAlignItems(AlignItems::CENTER);
    auto* l = label(msg, 20, nvgRGB(0xFF, 0x7A, 0x7A));
    l->setIsWrapping(true);
    l->setMaxWidth(700);
    l->setHorizontalAlign(HorizontalAlign::CENTER);
    addView(l);
    auto* b = accentButton("重试", 200, 48, [retry] { brls::sync(retry); });
    b->setMarginTop(24);
    addView(b);
    Application::giveFocus(b);
}

void StateView::empty(const std::string& msg) {
    reset();
    setJustifyContent(JustifyContent::CENTER);
    setAlignItems(AlignItems::CENTER);
    addView(label(msg, 20, textDim()));
}

void StateView::content(View* v) {
    reset();
    v->setGrow(1.0f);
    addView(v);
    content_ = v;
}

}  // namespace ui
