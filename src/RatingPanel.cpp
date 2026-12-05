#include "RatingPanel.hpp"
#include "FeatureFlags.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>
using namespace geode::prelude;

namespace {
class RatingPanel : public CCNode {
    std::function<void(tg::RatingResult)> m_done;
    bool m_finished = false;
    std::optional<int> m_values[2];
    CCLabelBMFont* m_labels[2]{};

    void finish(bool skip) {
        if (m_finished) return;
        m_finished = true;
        tg::RatingResult r;
        if (!skip) {
            r.enjoyment = m_values[0];
            r.experience = m_values[1];
        }
        auto done = std::move(m_done);
        if (done) done(r);
    }
    void removeLater() {
        retain();
        geode::queueInMainThread([this] { removeFromParent(); release(); });
    }
    void text(char const* value, CCPoint pos, float scale) {
        auto n = CCLabelBMFont::create(value, "chatFont.fnt");
        n->setScale(scale);
        n->setPosition(pos);
        addChild(n);
    }
    void button(CCMenu* menu, char const* value, CCPoint pos,
                SEL_MenuHandler cb, int tag = 0) {
        auto n = ButtonSprite::create(value, 30, true, "bigFont.fnt",
                                      "GJ_button_04.png", 26.f, .6f);
        n->setScale(.65f);
        auto b = CCMenuItemSpriteExtra::create(n, this, cb);
        b->setPosition(pos);
        b->setTag(tag);
        menu->addChild(b);
    }
    bool init(bool enjoyment, bool experience,
              std::function<void(tg::RatingResult)> done) {
        if (!CCNode::init()) return false;
        m_done = std::move(done);
        float h = 60.f + (enjoyment ? 48.f : 0.f) + (experience ? 48.f : 0.f);
        setContentSize({130.f, h});
        setAnchorPoint({.5f, .5f});
        auto bg = NineSlice::create("square02_001.png");
        bg->setContentSize(getContentSize());
        bg->setOpacity(220);
        bg->setAnchorPoint({0, 0});
        addChild(bg, -1);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        addChild(menu);
        text("Rate this level", {65.f, h - 14.f}, .6f);
        float y = h - 36.f;
        for (int i = 0; i < 2; ++i) {
            if ((i == 0 && !enjoyment) || (i == 1 && !experience)) continue;
            text(i == 0 ? "Enjoyment" : "Experience", {65.f, y}, .55f);
            y -= 20.f;
            button(menu, "-", {20.f, y}, menu_selector(RatingPanel::onChange), i * 2);
            button(menu, "+", {110.f, y}, menu_selector(RatingPanel::onChange), i * 2 + 1);
            auto label = CCLabelBMFont::create("-/10", "bigFont.fnt");
            label->setScale(.4f);
            label->setPosition({65.f, y});
            addChild(label);
            m_labels[i] = label;
            y -= 28.f;
        }
        button(menu, "Send", {35.f, 17.f}, menu_selector(RatingPanel::onSend));
        button(menu, "Skip", {95.f, 17.f}, menu_selector(RatingPanel::onSkip));
        return true;
    }
public:
    void onChange(CCObject* sender) {
        int i = sender->getTag() / 2;
        int step = sender->getTag() % 2 ? 1 : -1;
        m_values[i] = m_values[i] ? std::clamp(*m_values[i] + step, 0, 10) : 0;
        m_labels[i]->setString(fmt::format("{}/10", *m_values[i]).c_str());
    }
    void onSend(CCObject*) { finish(false); removeLater(); }
    void onSkip(CCObject*) { finish(true); removeLater(); }
    void onExit() override { finish(false); CCNode::onExit(); }

    static RatingPanel* create(bool a, bool b,
                               std::function<void(tg::RatingResult)> done) {
        auto p = new RatingPanel();
        if (p->init(a, b, std::move(done))) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
};
}

void tg::showRatingPanel(CCNode* parent, bool enjoyment, bool experience,
                         std::function<void(RatingResult)> done) {
    if (!parent || !masterEnabled() || (!enjoyment && !experience)) {
        if (done) done({});
        return;
    }
    auto panel = RatingPanel::create(enjoyment, experience, done);
    if (!panel) { if (done) done({}); return; }
    auto screen = CCDirector::get()->getWinSize();
    panel->setPosition({73.f, screen.height / 2});
    parent->addChild(panel, 100);
    for (auto n = parent; n; n = n->getParent()) {
        if (typeinfo_cast<EndLevelLayer*>(n)) {
            handleTouchPriority(n, true);
            break;
        }
    }
}
