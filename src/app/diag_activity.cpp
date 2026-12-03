// 设置 → 连接诊断: runs fn::runDiagnostics against the logged-in server and shows ✓ / ✗ per step.
#include "app/activities.hpp"
#include "app/session.hpp"
#include "app/ui.hpp"
#include "core/diag.hpp"
#include "core/log.hpp"

using namespace brls;

namespace app {

namespace {

class DiagActivity : public Activity {
public:
    ~DiagActivity() override { alive->store(false); }

    View* createContentView() override {
        auto* root = new Box(Axis::COLUMN);
        root->setBackgroundColor(nvgRGB(0x14, 0x17, 0x1C));
        root->setPadding(36, 60, 24, 60);
        root->addView(ui::label("连接诊断", 34, ui::accent()));
        status = ui::label("正在检测…", 18, ui::textDim());
        status->setMarginTop(6);
        status->setMarginBottom(10);
        root->addView(status);
        auto* sc = new ScrollingFrame();
        sc->setGrow(1.0f);
        list = new Box(Axis::COLUMN);
        sc->setContentView(list);
        root->addView(sc);
        auto* btns = new Box(Axis::ROW);
        btns->setMarginTop(10);
        again = ui::accentButton("重新检测", 200, 46, [this] { run(); });
        btns->addView(again);
        auto* hint = ui::label("结果同时写入 " + fn::log::path() + "，反馈问题时请附上日志", 15, ui::textDim());
        hint->setMarginLeft(18);
        hint->setSingleLine(true);
        btns->addView(hint);
        root->addView(btns);
        root->registerAction("返回", BUTTON_B, [](View*) {
            Application::popActivity(TransitionAnimation::FADE);
            return true;
        });
        run();
        return root;
    }

private:
    void run() {
        if (running) return;
        running = true;
        list->clearViews();
        status->setTextColor(ui::textDim());
        status->setText("正在检测…  服务器 " + client().server());
        auto a = alive;
        fn::ThreadPool::instance().post([this, a] {
            auto steps = fn::runDiagnostics(client(), [this, a](const fn::DiagStep& s) {
                fn::runOnMain([this, a, s] {
                    if (!a->load()) return;
                    addRow(s);
                });
            });
            std::string sum = fn::diagSummary(steps);
            bool bad = false;
            for (auto& s : steps) bad |= !s.ok && !s.skipped;
            fn::runOnMain([this, a, sum, bad] {
                if (!a->load()) return;
                running = false;
                status->setTextColor(bad ? nvgRGB(0xFF, 0x7A, 0x7A) : nvgRGB(0x4C, 0xD9, 0x7B));
                status->setText(sum);
            });
        });
    }

    void addRow(const fn::DiagStep& s) {
        auto* row = new Box(Axis::ROW);
        row->setFocusable(true);
        row->setPadding(8, 14, 8, 14);
        row->setMargins(1, 0, 1, 0);
        row->setCornerRadius(6);
        row->setAlignItems(AlignItems::FLEX_START);
        NVGcolor c = s.ok ? nvgRGB(0x4C, 0xD9, 0x7B) : s.skipped ? ui::textDim() : nvgRGB(0xFF, 0x7A, 0x7A);
        auto* mark = ui::label(s.ok ? "✓" : s.skipped ? "-" : "✗", 24, c);
        mark->setWidth(34);
        row->addView(mark);
        auto* name = ui::label(s.name, 20);
        name->setWidth(300);
        row->addView(name);
        auto* msg = ui::label(s.message, 18, s.ok ? nvgRGB(0xD0, 0xD5, 0xDD) : c);
        msg->setGrow(1.0f);
        msg->setIsWrapping(true);
        row->addView(msg);
        auto* ms = ui::label(std::to_string(s.ms) + " ms", 16, ui::textDim());
        ms->setWidth(90);
        ms->setHorizontalAlign(HorizontalAlign::RIGHT);
        row->addView(ms);
        list->addView(row);
        if (list->getChildren().size() == 1) Application::giveFocus(row);
    }

    Label* status = nullptr;
    Box *list = nullptr, *again = nullptr;
    bool running = false;
    fn::Alive alive = fn::makeAlive();
};

}  // namespace

void openDiagnostics() { Application::pushActivity(new DiagActivity()); }

}  // namespace app
