// Detail page (movie / series). Layout after wiliwili's video / bangumi page: blurred-dark backdrop,
// poster on the left, title / meta / overview / buttons on the right, seasons + episode grid below.
#include <algorithm>

#include "app/activities.hpp"
#include "app/session.hpp"
#include "app/ui.hpp"

using namespace brls;

namespace app {

namespace {

std::string jobName(const std::string& j) {
    if (j == "Director") return "导演";
    if (j == "Actor") return "演员";
    if (j == "Writer") return "编剧";
    if (j == "Producer") return "制片";
    return j;
}

class DetailActivity : public Activity {
public:
    explicit DetailActivity(fn::MediaItem item) : item(std::move(item)) {}
    ~DetailActivity() override { alive->store(false); }

    View* createContentView() override {
        auto* root = new Box(Axis::COLUMN);
        root->setBackgroundColor(nvgRGB(0x10, 0x12, 0x16));

        backdrop = new Image();
        backdrop->setPositionType(PositionType::ABSOLUTE);
        backdrop->setPositionTop(0);
        backdrop->setPositionLeft(0);
        backdrop->setWidthPercentage(100);
        backdrop->setHeightPercentage(100);
        backdrop->setScalingType(ImageScalingType::FILL);
        root->addView(backdrop);
        auto* dim = new Box();
        dim->setPositionType(PositionType::ABSOLUTE);
        dim->setPositionTop(0);
        dim->setPositionLeft(0);
        dim->setWidthPercentage(100);
        dim->setHeightPercentage(100);
        dim->setBackgroundColor(nvgRGBA(10, 12, 16, 236));
        root->addView(dim);

        state = new ui::StateView();
        root->addView(state);
        state->loading();
        registerBack(root);
        load();
        return root;
    }

    void willAppear(bool resetState) override {
        Activity::willAppear(resetState);
        if (appearedOnce) refreshProgress();  // came back from the player
        appearedOnce = true;
    }

private:
    struct Data {
        fn::MediaItem detail;
        fn::PlayInfo pi;
        bool havePi = false;
        std::vector<fn::Season> seasons;
        std::vector<fn::MediaItem> eps;
        int seasonIdx = 0;
        std::vector<fn::Person> persons;
    };

    void registerBack(View* root) {
        root->registerAction("返回", BUTTON_B, [](View*) {
            Application::popActivity(TransitionAnimation::FADE);
            return true;
        });
    }

    void load() {
        state->loading();
        bool series = item.type == "TV";
        std::string guid = item.guid;
        fn::async<Data>(
            [guid, series] {
                Data d;
                auto& c = client();
                d.detail = c.itemDetail(guid);
                if (d.detail.type.empty()) d.detail.type = series ? "TV" : "Movie";
                try { d.pi = c.playInfo(guid); d.havePi = true; } catch (const fn::FnError& e) { if (e.kind == fn::FnError::Expired) throw; }
                if (d.detail.type == "TV") {
                    d.seasons = c.seasons(guid);
                    if (d.havePi && d.pi.item.type == "Episode")
                        for (size_t i = 0; i < d.seasons.size(); i++)
                            if (d.seasons[i].number == d.pi.item.seasonNumber) d.seasonIdx = (int)i;
                    if (!d.seasons.empty()) d.eps = c.episodes(d.seasons[d.seasonIdx].guid);
                }
                try { d.persons = c.persons(guid, 30); } catch (const fn::FnError& e) { if (e.kind == fn::FnError::Expired) throw; }
                return d;
            },
            [this](fn::Result<Data> r) {
                if (!r.ok) return state->error(app::errorText(r.error), [this] { load(); });
                data = r.value;
                build();
            },
            alive);
    }

    std::string playLabel() const {
        if (!data.havePi) return "播放";
        auto& it = data.pi.item;
        std::string ep;
        if (data.detail.type == "TV" && it.type == "Episode")
            ep = " S" + std::to_string(it.seasonNumber) + "E" + std::to_string(it.episodeNumber);
        bool resume = data.pi.ts > 5 && !(it.duration > 0 && data.pi.ts >= it.duration - 30);
        return resume ? "继续播放" + ep + " " + ui::fmtTime(data.pi.ts) : "播放" + ep;
    }

    void build() {
        auto& d = data.detail;
        // backdrop: wide still if available, else the poster
        std::string bg = !d.still.empty() ? d.still : d.poster;
        ui::loadImage(backdrop, bg, 1280, alive);

        Box* col;
        auto* sc = ui::scroller(&col, 36, 60);

        auto* top = new Box(Axis::ROW);
        // poster
        auto* pf = new Box();
        pf->setWidth(210);
        pf->setHeight(315);
        pf->setCornerRadius(10);
        pf->setBackgroundColor(ui::placeholderBg());
        auto* pimg = new Image();
        pimg->setWidth(210);
        pimg->setHeight(315);
        pimg->setCornerRadius(10);
        pimg->setScalingType(ImageScalingType::FILL);
        pf->addView(pimg);
        ui::loadImage(pimg, d.poster, 500, alive);
        top->addView(pf);

        auto* info = new Box(Axis::COLUMN);
        info->setGrow(1.0f);
        info->setMarginLeft(32);
        auto* title = ui::label(d.title, 38);
        title->setSingleLine(true);
        info->addView(title);
        std::string meta;
        auto add = [&](const std::string& s) {
            if (s.empty()) return;
            if (!meta.empty()) meta += "  ·  ";
            meta += s;
        };
        add(d.year);
        add(d.type == "TV" ? "剧集" : "电影");
        if (d.type == "TV" && d.seasons > 0) add(std::to_string(d.seasons) + " 季 " + std::to_string(d.episodes) + " 集");
        if (d.type != "TV") add(ui::fmtDuration(d.duration));
        if (d.rating > 0) {
            char r[24];
            snprintf(r, sizeof r, "评分 %.1f", d.rating);
            add(r);
        }
        auto* ml = ui::label(meta, 20, ui::textDim());
        ml->setMarginTop(10);
        info->addView(ml);
        if (!d.genres.empty()) {
            std::string g;
            for (auto& s : d.genres) g += (g.empty() ? "" : " / ") + s;
            auto* gl = ui::label(g, 18, ui::accent());
            gl->setMarginTop(8);
            info->addView(gl);
        }
        overview = new Box(Axis::COLUMN);
        overview->setFocusable(true);
        overview->setMarginTop(14);
        overview->setPadding(4, 8, 4, 8);
        overview->setCornerRadius(6);
        overview->setHeight(96);
        auto* ol = ui::label(d.overview.empty() ? "暂无简介" : d.overview, 18, nvgRGB(0xD0, 0xD5, 0xDD));
        ol->setIsWrapping(true);
        ol->setLineHeight(1.4f);
        overview->addView(ol);
        overview->registerAction("展开/收起简介", BUTTON_A, [this](View*) {
            expanded = !expanded;
            overview->setHeight(expanded ? View::AUTO : 96);
            return true;
        });
        info->addView(overview);

        auto* btns = new Box(Axis::ROW);
        btns->setMarginTop(20);
        playBtn = ui::accentButton(playLabel(), 270, 52, [this] { playMain(); });
        btns->addView(playBtn);
        auto* wb = ui::accentButton("标记已看", 160, 52, [this] {
            std::string g = data.havePi && data.detail.type == "TV" ? data.pi.itemGuid : data.detail.guid;
            fn::async<int>([g] { client().markWatched(g); return 0; },
                           [](fn::Result<int> r) { Application::notify(r.ok ? "已标记为已看" : r.error); }, alive);
        }, false);
        wb->setMarginLeft(16);
        btns->addView(wb);
        info->addView(btns);
        top->addView(info);
        col->addView(top);

        if (d.type == "TV") {
            col->addView(ui::sectionTitle("剧集"));
            seasonRow = new Box(Axis::ROW);
            seasonRow->setMargins(0, 4, 8, 4);
            col->addView(seasonRow);
            epHolder = new Box(Axis::COLUMN);
            col->addView(epHolder);
            rebuildSeasons();
            buildEpisodes();
        }
        if (!data.persons.empty()) {
            col->addView(ui::sectionTitle("演职员"));
            auto* h = new HScrollingFrame();
            h->setHeight(150);
            auto* row = new Box(Axis::ROW);
            for (auto& p : data.persons) {
                auto* c = new Box(Axis::COLUMN);
                c->setFocusable(true);
                c->setWidth(118);
                c->setPadding(8, 8, 8, 8);
                c->setAlignItems(AlignItems::CENTER);
                c->setCornerRadius(8);
                auto* av = new Image();
                av->setWidth(72);
                av->setHeight(72);
                av->setCornerRadius(36);
                av->setScalingType(ImageScalingType::FILL);
                av->setBackgroundColor(ui::placeholderBg());
                ui::loadImage(av, p.profile, 200, alive);
                c->addView(av);
                auto* n = ui::label(p.name, 16);
                n->setSingleLine(true);
                n->setMarginTop(6);
                c->addView(n);
                c->addView(ui::label(jobName(p.job), 13, ui::textDim()));
                row->addView(c);
            }
            h->setContentView(row);
            col->addView(h);
        }
        state->content(sc);
        Application::giveFocus(playBtn);
    }

    void rebuildSeasons() {
        auto& kids = seasonRow->getChildren();
        if (kids.size() == data.seasons.size()) {  // restyle in place: the clicked season holds the focus
            for (size_t i = 0; i < kids.size(); i++)
                kids[i]->setBackgroundColor((int)i == data.seasonIdx ? ui::accent() : nvgRGBA(255, 255, 255, 24));
            return;
        }
        ui::moveFocusOutOf(seasonRow, nullptr);
        seasonRow->clearViews();
        for (size_t i = 0; i < data.seasons.size(); i++) {
            auto* b = new Box(Axis::ROW);
            b->setFocusable(true);
            b->setPadding(8, 20, 8, 20);
            b->setMarginRight(10);
            b->setCornerRadius(18);
            b->setBackgroundColor((int)i == data.seasonIdx ? ui::accent() : nvgRGBA(255, 255, 255, 24));
            b->setHideHighlightBackground(true);
            b->addView(ui::label(data.seasons[i].title, 18));
            int idx = (int)i;
            b->registerClickAction([this, idx](View*) {
                if (idx == data.seasonIdx) return true;
                data.seasonIdx = idx;
                rebuildSeasons();
                loadEpisodes();
                return true;
            });
            seasonRow->addView(b);
        }
    }

    void loadEpisodes() {
        if (!seasonRow->getChildren().empty())
            ui::moveFocusOutOf(epHolder, seasonRow->getChildren()[data.seasonIdx]);
        epHolder->clearViews();
        auto* sv = new ui::StateView();
        sv->setHeight(120);
        epHolder->addView(sv);
        sv->loading();
        int idx = data.seasonIdx;
        std::string sg = data.seasons[idx].guid;
        fn::async<std::vector<fn::MediaItem>>(
            [sg] { return client().episodes(sg); },
            [this, idx, sv](fn::Result<std::vector<fn::MediaItem>> r) {
                if (idx != data.seasonIdx) return;
                if (!r.ok) return sv->error(app::errorText(r.error), [this] { loadEpisodes(); });
                data.eps = r.value;
                buildEpisodes();
            },
            alive);
    }

    void buildEpisodes() {
        if (!seasonRow->getChildren().empty())
            ui::moveFocusOutOf(epHolder, seasonRow->getChildren()[data.seasonIdx]);
        epHolder->clearViews();
        if (data.eps.empty()) {
            epHolder->addView(ui::label("这一季还没有可播放的剧集", 18, ui::textDim()));
            return;
        }
        auto* grid = new ui::CardGrid(5);
        for (size_t i = 0; i < data.eps.size(); i++) {
            auto* c = new ui::MediaCard(data.eps[i], ui::CardShape::Landscape, 218, true);
            int idx = (int)i;
            c->setOnClick([this, idx] { playEpisode(idx); });
            grid->add(c);
        }
        epHolder->addView(grid);
    }

    void playEpisode(int idx) {
        PlayRequest r;
        r.itemGuid = data.eps[idx].guid;
        r.playlist = data.eps;
        r.index = idx;
        openPlayer(r);
    }

    void playMain() {
        PlayRequest r;
        if (data.detail.type == "TV") {
            if (!data.havePi) {
                if (!data.eps.empty()) return playEpisode(0);
                return;
            }
            r.itemGuid = data.pi.itemGuid;
            // the playlist is the selected season when the resume episode is in it
            for (size_t i = 0; i < data.eps.size(); i++)
                if (data.eps[i].guid == r.itemGuid) { r.playlist = data.eps; r.index = (int)i; }
        } else {
            r.itemGuid = data.detail.guid;
        }
        openPlayer(r);
    }

    // After the player closes: refresh the resume position and the episode progress.
    void refreshProgress() {
        if (data.detail.guid.empty()) return;
        std::string guid = item.guid;
        bool series = data.detail.type == "TV";
        std::string sg = series && !data.seasons.empty() ? data.seasons[data.seasonIdx].guid : "";
        struct R { fn::PlayInfo pi; bool ok = false; std::vector<fn::MediaItem> eps; };
        fn::async<R>(
            [guid, sg] {
                R r;
                try { r.pi = client().playInfo(guid); r.ok = true; } catch (const fn::FnError&) {}
                if (!sg.empty()) try { r.eps = client().episodes(sg); } catch (const fn::FnError&) {}
                return r;
            },
            [this, series](fn::Result<R> r) {
                if (!r.ok) return;
                if (r.value.ok) {
                    data.pi = r.value.pi;
                    data.havePi = true;
                    ui::setButtonText(playBtn, playLabel());
                }
                if (series && !r.value.eps.empty()) {
                    data.eps = r.value.eps;
                    buildEpisodes();
                }
            },
            alive);
    }

    fn::MediaItem item;
    Data data;
    ui::StateView* state = nullptr;
    Image* backdrop = nullptr;
    Box* playBtn = nullptr;
    Box *overview = nullptr, *seasonRow = nullptr, *epHolder = nullptr;
    bool expanded = false, appearedOnce = false;
    fn::Alive alive = fn::makeAlive();
};

}  // namespace

void openDetail(const fn::MediaItem& item) { Application::pushActivity(new DetailActivity(item)); }

void openDetailGuid(const std::string& guid) {
    fn::MediaItem m;
    m.guid = guid;
    m.type = "";  // resolved from the server
    Application::pushActivity(new DetailActivity(m));
}

}  // namespace app
