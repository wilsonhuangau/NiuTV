// Main tabs: 首页 / 媒体库 / 搜索 / 我的 / 设置. Layout after wiliwili's recommend / mine pages.
#include "nxzoo/nxzoo.hpp"
#include "app/tabs.hpp"

#include <algorithm>

#include "app/activities.hpp"
#include "app/session.hpp"
#include "app/ui.hpp"
#include "app/version.hpp"
#include "core/config.hpp"
#include "core/log.hpp"

using namespace brls;

namespace app {

std::string FnClient_hostLabel() {
    std::string s = client().server();
    auto p = s.find("://");
    return p == std::string::npos ? s : s.substr(p + 3);
}

namespace {

constexpr int kPosterW = 150;     // poster card outer width (6 per row in the 1080 px content area)
constexpr int kLandscapeW = 236;

void openItem(const fn::MediaItem& m) {
    if (m.type == "Episode") {
        PlayRequest r;
        r.itemGuid = m.guid;
        openPlayer(r);
    } else {
        openDetail(m);
    }
}

Box* cardRow(const std::vector<View*>& cards, float height) {
    auto* h = new HScrollingFrame();
    h->setHeight(height);
    h->setScrollingBehavior(ScrollingBehavior::CENTERED);  // see ui::scroller
    auto* row = new Box(Axis::ROW);
    row->setAlignItems(AlignItems::FLEX_START);  // cards keep their natural height (tight focus frame)
    row->setPadding(0, 4, 0, 4);
    for (auto* c : cards) row->addView(c);
    h->setContentView(row);
    auto* wrap = new Box(Axis::COLUMN);
    wrap->addView(h);
    return wrap;
}

Box* pill(const std::string& text, bool selected, std::function<void()> onClick) {
    auto* b = new Box(Axis::ROW);
    b->setFocusable(true);
    b->setPadding(8, 20, 8, 20);
    b->setMargins(0, 10, 0, 0);
    b->setCornerRadius(18);
    b->setBackgroundColor(selected ? ui::accent() : nvgRGBA(255, 255, 255, 22));
    b->setHideHighlightBackground(true);
    b->addView(ui::label(text, 18));
    b->registerClickAction([onClick](View*) {
        onClick();
        return true;
    });
    return b;
}

// Base for tab pages: a state view that fills the tab and an alive flag for async callbacks.
class TabPage : public Box {
public:
    TabPage() : Box(Axis::COLUMN) {
        setGrow(1.0f);
        state = new ui::StateView();
        addView(state);
    }
    ~TabPage() override { alive->store(false); }
    // Run on the next frame, if the page still exists. Use when a click handler would delete the clicked view.
    void later(std::function<void()> f) {
        fn::Alive a = alive;
        brls::sync([a, f] {
            if (a->load()) f();
        });
    }

protected:
    ui::StateView* state;
    fn::Alive alive = fn::makeAlive();
};

// ============================================================================ 首页
class HomeTab : public TabPage {
public:
    HomeTab() { load(); }

private:
    struct Data {
        std::vector<fn::MediaItem> cont;
        std::vector<fn::Library> libs;
        std::vector<std::vector<fn::MediaItem>> latest;
    };

    void load() {
        state->loading();
        fn::async<Data>(
            [] {
                Data d;
                auto& c = client();
                d.libs = c.libraries();
                try {
                    d.cont = c.playList();
                } catch (const fn::FnError& e) {
                    if (e.kind == fn::FnError::Expired) throw;
                }
                for (auto& l : d.libs) {
                    fn::ItemQuery q;
                    q.ancestorGuid = l.guid;
                    q.pageSize = 12;
                    d.latest.push_back(c.items(q).items);
                }
                return d;
            },
            [this](fn::Result<Data> r) {
                if (!r.ok) return state->error(app::errorText(r.error), [this] { load(); });
                build(r.value);
            },
            alive);
    }

    void build(const Data& d) {
        bool any = !d.cont.empty();
        for (auto& l : d.latest) any |= !l.empty();
        if (!any) return state->empty("媒体库还是空的，先在飞牛影视里添加一些影片吧");
        Box* col;
        auto* sc = ui::scroller(&col, 10, 30);
        if (!d.cont.empty()) {
            col->addView(ui::sectionTitle("继续观看"));
            std::vector<View*> cards;
            for (auto& m : d.cont) {
                auto* c = new ui::MediaCard(m, ui::CardShape::Landscape, kLandscapeW);
                fn::MediaItem copy = m;
                c->setOnClick([copy] { openItem(copy); });
                cards.push_back(c);
            }
            col->addView(cardRow(cards, ui::MediaCard::cardHeight(ui::CardShape::Landscape, kLandscapeW) + 14));
        }
        for (size_t i = 0; i < d.libs.size(); i++) {
            if (d.latest[i].empty()) continue;
            col->addView(ui::sectionTitle(d.libs[i].title + " · 最近添加"));
            std::vector<View*> cards;
            for (auto& m : d.latest[i]) {
                auto* c = new ui::MediaCard(m, ui::CardShape::Poster, kPosterW);
                fn::MediaItem copy = m;
                c->setOnClick([copy] { openItem(copy); });
                cards.push_back(c);
            }
            std::string lg = d.libs[i].guid;
            cards.push_back(ui::moreCard(ui::CardShape::Poster, kPosterW, [lg] { MainActivity::gotoLibrary(lg); }));
            col->addView(cardRow(cards, ui::MediaCard::cardHeight(ui::CardShape::Poster, kPosterW) + 14));
        }
        state->content(sc);
    }
};

// ============================================================================ 媒体库
class LibraryTab : public TabPage {
public:
    LibraryTab() {
        registerAction("排序", BUTTON_Y, [this](View*) {
            openSort();
            return true;
        });
        registerAction("类型", BUTTON_X, [this](View*) {
            openType();
            return true;
        });
        wanted = MainActivity::pendingLibrary;
        MainActivity::pendingLibrary.clear();
        loadLibs();
    }

private:
    static constexpr int kPerRow = 6;
    static constexpr int kPageSize = 36;
    static inline const char* kSortNames[] = {"最近添加", "名称", "评分", "年份"};
    static inline const char* kSortCols[] = {"create_time", "sort_title", "vote_average", "release_date"};
    static inline const char* kSortTypes[] = {"DESC", "ASC", "DESC", "DESC"};
    static inline const char* kTypeNames[] = {"全部", "电影", "剧集"};

    void loadLibs() {
        state->loading();
        fn::async<std::vector<fn::Library>>(
            [] { return client().libraries(); },
            [this](fn::Result<std::vector<fn::Library>> r) {
                if (!r.ok) return state->error(app::errorText(r.error), [this] { loadLibs(); });
                libs = r.value;
                if (libs.empty()) return state->empty("没有媒体库");
                sel = 0;
                for (size_t i = 0; i < libs.size(); i++)
                    if (libs[i].guid == wanted) sel = (int)i;
                buildFrame();
                reload();
            },
            alive);
    }

    void buildFrame() {
        auto* root = new Box(Axis::COLUMN);
        auto* top = new Box(Axis::ROW);
        top->setAlignItems(AlignItems::CENTER);
        top->setPadding(12, 30, 4, 30);
        pills = new Box(Axis::ROW);
        pills->setGrow(1.0f);
        top->addView(pills);
        info = ui::label("", 16, ui::textDim());
        top->addView(info);
        root->addView(top);
        holder = new Box(Axis::COLUMN);
        holder->setGrow(1.0f);
        root->addView(holder);
        state->content(root);
        for (size_t i = 0; i < libs.size(); i++)
            pills->addView(pill(libs[i].title, (int)i == sel, [this, i] {
                if ((int)i == sel) return;
                sel = (int)i;
                rebuildPills();
                reload();
            }));
        rebuildPills();
    }

    // Restyle in place: the pills are never recreated, because the clicked pill holds the focus.
    void rebuildPills() {
        auto& kids = pills->getChildren();
        for (size_t i = 0; i < kids.size(); i++)
            kids[i]->setBackgroundColor((int)i == sel ? ui::accent() : nvgRGBA(255, 255, 255, 22));
        info->setText(std::string(kSortNames[sortIdx]) + " · " + kTypeNames[typeIdx] + "   Y 排序  X 类型");
    }

    void openSort() {
        if (libs.empty()) return;
        std::vector<std::string> v(kSortNames, kSortNames + 4);
        Application::pushActivity(new Activity(new Dropdown("排序", v, [](int) {}, sortIdx, [this](int i) {
            if (i < 0 || i == sortIdx) return;
            sortIdx = i;
            rebuildPills();
            reload();
        })));
    }

    void openType() {
        if (libs.empty()) return;
        std::vector<std::string> v(kTypeNames, kTypeNames + 3);
        Application::pushActivity(new Activity(new Dropdown("类型", v, [](int) {}, typeIdx, [this](int i) {
            if (i < 0 || i == typeIdx) return;
            typeIdx = i;
            rebuildPills();
            reload();
        })));
    }

    void reload() {
        gen++;
        page = 0;
        total = -1;
        loadingMore = false;
        if (!pills->getChildren().empty()) ui::moveFocusOutOf(holder, pills->getChildren()[sel]);
        holder->clearViews();
        grid = nullptr;
        spinnerState = new ui::StateView();
        spinnerState->loading();
        holder->addView(spinnerState);
        loadMore();
    }

    void loadMore() {
        if (loadingMore || (total >= 0 && shown >= total)) return;
        loadingMore = true;
        int myGen = gen, nextPage = page + 1;
        fn::ItemQuery q;
        q.ancestorGuid = libs[sel].guid;
        q.page = nextPage;
        q.pageSize = kPageSize;
        q.sortColumn = kSortCols[sortIdx];
        q.sortType = kSortTypes[sortIdx];
        if (typeIdx == 1) q.types = {"Movie", "Video"};
        else if (typeIdx == 2) q.types = {"TV"};
        fn::async<fn::ItemPage>(
            [q] { return client().items(q); },
            [this, myGen, nextPage](fn::Result<fn::ItemPage> r) {
                if (myGen != gen) return;
                loadingMore = false;
                if (!r.ok) {
                    if (!grid) {
                        ui::moveFocusOutOf(holder, pills->getChildren()[sel]);
                        holder->clearViews();
                        auto* sv = new ui::StateView();
                        holder->addView(sv);
                        sv->error(app::errorText(r.error), [this] { reload(); });
                    } else {
                        Application::notify(r.error);
                    }
                    return;
                }
                page = nextPage;
                total = r.value.total;
                if (!grid) {
                    ui::moveFocusOutOf(holder, pills->getChildren()[sel]);
                    holder->clearViews();
                    if (r.value.items.empty()) {
                        auto* sv = new ui::StateView();
                        holder->addView(sv);
                        sv->empty("这个媒体库里没有内容");
                        return;
                    }
                    Box* col;
                    auto* sc = ui::scroller(&col, 6, 24);
                    grid = new ui::CardGrid(kPerRow);
                    col->addView(grid);
                    holder->addView(sc);
                    shown = 0;
                }
                for (auto& m : r.value.items) {
                    auto* c = new ui::MediaCard(m, ui::CardShape::Poster, kPosterW);
                    fn::MediaItem copy = m;
                    c->setOnClick([copy] { openItem(copy); });
                    // reaching the last rows loads the next page
                    if (shown >= total - kPerRow * 2 || shown >= page * kPageSize - kPerRow * 2) c->setOnFocus([this, myGen] {
                        if (myGen == gen) loadMore();
                    });
                    grid->add(c);
                    shown++;
                }
                info->setText(std::to_string(shown) + "/" + std::to_string(total) + " · " + kSortNames[sortIdx] + " · " +
                              kTypeNames[typeIdx] + "   Y 排序  X 类型");
            },
            alive);
    }

    std::vector<fn::Library> libs;
    std::string wanted;
    int sel = 0, sortIdx = 0, typeIdx = 0, page = 0, total = -1, shown = 0, gen = 0;
    bool loadingMore = false;
    Box *pills = nullptr, *holder = nullptr;
    Label* info = nullptr;
    ui::CardGrid* grid = nullptr;
    ui::StateView* spinnerState = nullptr;
};

// ============================================================================ 搜索
class SearchTab : public TabPage {
public:
    SearchTab() {
        auto* root = new Box(Axis::COLUMN);
        auto* top = new Box(Axis::ROW);
        top->setPadding(14, 30, 6, 30);
        top->setAlignItems(AlignItems::CENTER);
        inputBox = new Box(Axis::ROW);
        inputBox->setFocusable(true);
        inputBox->setGrow(1.0f);
        inputBox->setHeight(48);
        inputBox->setCornerRadius(24);
        inputBox->setPadding(0, 22, 0, 22);
        inputBox->setAlignItems(AlignItems::CENTER);
        inputBox->setBackgroundColor(nvgRGBA(255, 255, 255, 22));
        inputLabel = ui::label("搜索片名（按 A 输入）", 20, ui::textDim());
        inputBox->addView(inputLabel);
        inputBox->registerClickAction([this](View*) {
            ui::openKeyboard("搜索", query, [this](std::string t) { run(t); });
            return true;
        });
        top->addView(inputBox);
        root->addView(top);
        results = new Box(Axis::COLUMN);
        results->setGrow(1.0f);
        root->addView(results);
        state->content(root);
        showHistory();
        if (!args().query.empty()) run(args().query);
    }

private:
    void showHistory() {
        ui::moveFocusOutOf(results, inputBox);
        results->clearViews();
        auto hist = fn::Config::instance().get().searchHistory;
        if (hist.empty()) {
            auto* sv = new ui::StateView();
            results->addView(sv);
            sv->empty("输入片名搜索媒体库");
            return;
        }
        Box* col;
        auto* sc = ui::scroller(&col, 6, 30);
        col->addView(ui::sectionTitle("搜索历史"));
        Box* chips = nullptr;
        size_t used = 0;
        for (auto& h : hist) {
            std::string k = h;
            size_t w = k.size() / 3 * 2 + 4;  // rough width in latin-character units
            if (!chips || used + w > 38) {
                chips = new Box(Axis::ROW);
                col->addView(chips);
                used = 0;
            }
            used += w;
            auto* p = pill(k, false, [this, k] { later([this, k] { run(k); }); });
            p->setMargins(0, 10, 10, 0);
            chips->addView(p);
        }
        auto* clear = pill("清空历史", false, [this] {
            later([this] {
                fn::Config::instance().update([](fn::Settings& s) { s.searchHistory.clear(); });
                showHistory();
            });
        });
        clear->setMarginTop(10);
        col->addView(clear);
        results->addView(sc);
    }

    void run(const std::string& q) {
        if (q.empty()) return;
        query = q;
        inputLabel->setText(q);
        inputLabel->setTextColor(nvgRGB(255, 255, 255));
        fn::Config::instance().update([&](fn::Settings& s) {
            s.searchHistory.erase(std::remove(s.searchHistory.begin(), s.searchHistory.end(), q), s.searchHistory.end());
            s.searchHistory.insert(s.searchHistory.begin(), q);
            if (s.searchHistory.size() > 12) s.searchHistory.resize(12);
        });
        ui::moveFocusOutOf(results, inputBox);
        results->clearViews();
        auto* sv = new ui::StateView();
        results->addView(sv);
        sv->loading();
        int myGen = ++gen;
        fn::async<std::vector<fn::MediaItem>>(
            [q] { return client().search(q); },
            [this, myGen, q, sv](fn::Result<std::vector<fn::MediaItem>> r) {
                if (myGen != gen) return;
                if (!r.ok) return sv->error(app::errorText(r.error), [this, q] { run(q); });
                if (r.value.empty()) return sv->empty("没有找到「" + q + "」");
                Box* col;
                auto* sc = ui::scroller(&col, 6, 24);
                auto* grid = new ui::CardGrid(6);
                for (auto& m : r.value) {
                    auto* c = new ui::MediaCard(m, ui::CardShape::Poster, kPosterW);
                    fn::MediaItem copy = m;
                    c->setOnClick([copy] { openItem(copy); });
                    grid->add(c);
                }
                col->addView(ui::label("找到 " + std::to_string(r.value.size()) + " 个结果", 16, ui::textDim()));
                col->addView(grid);
                sv->content(sc);
            },
            alive);
    }

    Box *inputBox = nullptr, *results = nullptr;
    Label* inputLabel = nullptr;
    std::string query;
    int gen = 0;
};

// ============================================================================ 我的
class MineTab : public TabPage {
public:
    MineTab() { load(); }

private:
    void load() {
        state->loading();
        fn::async<std::vector<fn::MediaItem>>(
            [] { return client().playList(); },
            [this](fn::Result<std::vector<fn::MediaItem>> r) {
                if (!r.ok) return state->error(app::errorText(r.error), [this] { load(); });
                Box* col;
                auto* sc = ui::scroller(&col, 14, 30);
                auto* head = new Box(Axis::ROW);
                head->setAlignItems(AlignItems::CENTER);
                head->setMargins(0, 4, 8, 4);
                auto* avatar = new Box();
                avatar->setWidth(64);
                avatar->setHeight(64);
                avatar->setCornerRadius(32);
                avatar->setBackgroundColor(ui::accent());
                avatar->setJustifyContent(JustifyContent::CENTER);
                avatar->setAlignItems(AlignItems::CENTER);
                std::string u = client().username();
                avatar->addView(ui::label(u.empty() ? "?" : std::string(1, (char)toupper((unsigned char)u[0])), 30));
                head->addView(avatar);
                auto* who = new Box(Axis::COLUMN);
                who->setMarginLeft(16);
                who->addView(ui::label(u.empty() ? "已登录" : u, 26));
                who->addView(ui::label(FnClient_hostLabel(), 16, ui::textDim()));
                head->addView(who);
                col->addView(head);
                col->addView(ui::sectionTitle("观看历史"));
                if (r.value.empty()) {
                    col->addView(ui::label("还没有观看记录。看过的内容会出现在这里，也会显示在首页的「继续观看」。", 18, ui::textDim()));
                } else {
                    auto* grid = new ui::CardGrid(4);
                    for (auto& m : r.value) {
                        auto* c = new ui::MediaCard(m, ui::CardShape::Landscape, 232);
                        fn::MediaItem copy = m;
                        c->setOnClick([copy] { openItem(copy); });
                        grid->add(c);
                    }
                    col->addView(grid);
                }
                state->content(sc);
            },
            alive);
    }
};

// ============================================================================ 设置
class SettingsTab : public TabPage {
public:
    SettingsTab() {
        Box* col;
        auto* sc = ui::scroller(&col, 10, 30);
        fn::Settings s = fn::Config::instance().get();

        col->addView(headerCell("账号"));
        col->addView(info("服务器", FnClient_hostLabel()));
        col->addView(info("用户名", s.username.empty() ? "-" : s.username));
        versionCell = info("服务器版本", "获取中…");
        col->addView(versionCell);

        col->addView(headerCell("播放"));
        auto* q = new SelectorCell();
        static const char* names[] = {"原画", "1080P", "720P", "480P"};
        static const char* vals[] = {"原画", "1080", "720", "480"};
        int cur = 0;
        for (int i = 0; i < 4; i++)
            if (s.quality == vals[i]) cur = i;
        q->init("默认画质", std::vector<std::string>(names, names + 4), cur, [](int i) {
            fn::Config::instance().update([i](fn::Settings& st) { st.quality = vals[i]; });
        });
        col->addView(q);
        auto* hw = new BooleanCell();
        hw->init("硬件解码", s.hwdec, [](bool on) { fn::Config::instance().update([on](fn::Settings& st) { st.hwdec = on; }); });
        col->addView(hw);
        auto* an = new BooleanCell();
        an->init("自动连播下一集", s.autoNext, [](bool on) { fn::Config::instance().update([on](fn::Settings& st) { st.autoNext = on; }); });
        col->addView(an);

        col->addView(headerCell("连接与日志"));
        auto* diag = new DetailCell();
        diag->setText("连接诊断");
        diag->setDetailText("逐步测试服务器接口、播放和图片");
        diag->registerClickAction([](View*) {
            openDiagnostics();
            return true;
        });
        col->addView(diag);
        auto* vl = new BooleanCell();
        vl->init("详细日志", s.verboseLog, [](bool on) {
            fn::Config::instance().update([on](fn::Settings& st) { st.verboseLog = on; });
            fn::log::setVerbose(on);
        });
        col->addView(vl);
        col->addView(info("日志文件", fn::log::path()));

        col->addView(headerCell("账号操作"));
        auto* out = new DetailCell();
        out->setText("退出登录");
        out->setDetailText("清除保存的登录状态");
        out->registerClickAction([](View*) {
            auto* d = new Dialog("确定退出登录吗？");
            d->addButton("取消", [] {});
            d->addButton("退出", [] { logout(); });
            d->open();
            return true;
        });
        col->addView(out);

        col->addView(headerCell("关于"));
        col->addView(info("版本", fn::versionLabel()));
        col->addView(info("GitHub", nxzoo::repoLabel()));
        col->addView(info("开源协议", "GPL-3.0"));
        col->addView(info("界面参考", "wiliwili · borealis · mpv"));
        col->addView(headerCell("更新与反馈"));
        for (auto* v : nxzoo::settingsCells()) col->addView(v);
        state->content(sc);

        fn::async<fn::Json>(
            [] { return client().sysVersion(); },
            [this](fn::Result<fn::Json> r) {
                if (!r.ok) return versionCell->setDetailText("获取失败");
                std::string v = fn::jStr(r.value, {"version"});
                std::string m = fn::jStr(r.value, {"mediasrvVersion"});
                versionCell->setDetailText(v + (m.empty() ? "" : "（mediasrv " + m + "）"));
            },
            alive);
    }

private:
    static Header* headerCell(const std::string& t) {
        auto* h = new Header();
        h->setTitle(t);
        return h;
    }
    static DetailCell* info(const std::string& t, const std::string& d) {
        auto* c = new DetailCell();
        c->setText(t);
        c->setDetailText(d);
        return c;
    }
    DetailCell* versionCell = nullptr;
};

}  // namespace

View* createHomeTab() { return new HomeTab(); }
View* createLibraryTab() { return new LibraryTab(); }
View* createSearchTab() { return new SearchTab(); }
View* createMineTab() { return new MineTab(); }
View* createSettingsTab() { return new SettingsTab(); }

}  // namespace app
