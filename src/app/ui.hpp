#pragma once
// Shared UI helpers: colours, poster / episode cards, async image loading, loading / error / empty states.
// Layout and look follow wiliwili (https://github.com/xfangfang/wiliwili, GPL-3.0): left sidebar tabs,
// poster grids, landscape continue-watching cards; the accent colour is fnOS blue instead of pink.
#include <borealis.hpp>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/image_cache.hpp"
#include "core/models.hpp"
#include "core/threads.hpp"

namespace ui {

inline NVGcolor accent() { return nvgRGB(0x2F, 0x7B, 0xFF); }
inline NVGcolor textDim() { return nvgRGB(0x9A, 0xA1, 0xAC); }
inline NVGcolor placeholderBg() { return nvgRGB(0x2A, 0x2E, 0x36); }

// Decodes (jpg / png via stb, webp via libwebp) and shows encoded image bytes.
void setImageData(brls::Image* img, const std::string& bytes);
// Fetches a server image path through the image cache, then shows it. `alive` guards destroyed views.
void loadImage(brls::Image* img, const std::string& path, int width, fn::Alive alive);

std::string fmtTime(int seconds);       // 12:34 / 1:02:03
std::string fmtDuration(int seconds);   // 1小时32分

// Section title with an accent bar (wiliwili style).
brls::Box* sectionTitle(const std::string& text);

// ---- cards
enum class CardShape { Poster, Landscape };

class MediaCard : public brls::Box {
public:
    // width = outer card width in px. Poster is 2:3, landscape 16:9.
    // episodeLabel: episode grid style, title "第1集 名称", subtitle duration / progress.
    MediaCard(const fn::MediaItem& item, CardShape shape, int width, bool episodeLabel = false);
    ~MediaCard() override { alive->store(false); }
    void setOnClick(std::function<void()> cb);
    void setOnFocus(std::function<void()> cb);
    const fn::MediaItem& item() const { return item_; }
    static float cardHeight(CardShape shape, int width);

private:
    fn::MediaItem item_;
    fn::Alive alive = fn::makeAlive();
};

// A card-sized "更多" tile.
brls::Box* moreCard(CardShape shape, int width, std::function<void()> onClick);

// Wrapping grid of cards (rows of `perRow`).
class CardGrid : public brls::Box {
public:
    explicit CardGrid(int perRow);
    void add(brls::View* card);
    void clearCards();
    int count() const { return n; }

private:
    int perRow, n = 0;
    brls::Box* row = nullptr;
};

// Content area that is either loading (spinner), an error (message + retry), empty (message) or content.
class StateView : public brls::Box {
public:
    StateView();
    void loading();
    void error(const std::string& msg, std::function<void()> retry);
    void empty(const std::string& msg);
    void content(brls::View* v);
    brls::View* contentView() const { return content_; }

private:
    void reset();
    brls::View* content_ = nullptr;
};

// Accent-coloured (fnOS blue) button; text can be changed with setButtonText.
brls::Box* accentButton(const std::string& text, float width, float height, std::function<void()> onClick, bool primary = true);
void setButtonText(brls::Box* b, const std::string& text);
// If the focus is inside `container`, move it to `fallback`. Call before deleting views that may hold the
// focus: borealis keeps a raw pointer to the focused view and touches it on the next input (use-after-free).
void moveFocusOutOf(brls::View* container, brls::View* fallback);

brls::ScrollingFrame* scroller(brls::Box** column, float padTop = 20, float padSide = 40);
brls::Label* label(const std::string& text, float size, NVGcolor color = nvgRGB(255, 255, 255));
// password = masked system keyboard on Switch (swkbd password preset).
void openKeyboard(const std::string& header, const std::string& initial, std::function<void(std::string)> cb,
                  int maxLen = 64, bool password = false);

}  // namespace ui
