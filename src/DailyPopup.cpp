#include "DailyPopup.hpp"
#include "Stats.hpp"
#include "FeatureFlags.hpp"
#include "Screenshot.hpp"
#include "PopupKit.hpp"
#include <Geode/ui/TextArea.hpp>
#include <Geode/ui/Notification.hpp>
using namespace geode::prelude;

namespace {
class DailyPopup : public tg::ui::PopupKit {
    tg::LevelRef m_level;
    tg::stats::Config m_cfg;
    tg::stats::Ratings m_ratings;
    SimpleTextArea* m_text = nullptr;
    std::string m_message;
    bool m_sent = false;
    CCLabelBMFont* m_values[2]{};

    void changed() override {
        m_message = tg::stats::dailyReport(m_level, m_cfg, m_ratings);
        m_text->setText(m_message.empty()
            ? "Enable a daily metric in Stats, or select a rating."
            : m_message);
    }
    bool init(tg::LevelRef const& level) {
        tg::ui::refreshTheme();
        if (!Popup::init(350.f, 280.f, tg::ui::theme().popupTexture)) return false;
        m_width = 326.f;
        m_level = level;
        m_cfg = tg::stats::loadDaily();
        setTitle("Daily report", "bigFont.fnt", .6f, 20.f);
        m_text = SimpleTextArea::create("", "chatFont.fnt", .65f, 310.f);
        m_text->setAlignment(kCCTextAlignmentLeft);
        m_text->setWrappingMode(WORD_WRAP);
        m_text->setMaxLines(12);
        m_text->setAnchorPoint({0.f, 1.f});
        m_text->setPosition({20.f, 244.f});
        m_mainLayer->addChild(m_text);
        for (int i = 0; i < 2; ++i) {
            if ((i == 0 && !m_cfg.askEnjoyment) || (i == 1 && !m_cfg.askExperience)) continue;
            float y = 78.f - i * 26.f;
            label(m_mainLayer, i == 0 ? "Enjoyment" : "Experience", 20.f, y, .28f);
            auto minus = button(m_mainLayer, "-", {200.f, y},
                menu_selector(DailyPopup::onChange), 26.f, 20.f);
            minus->setTag(i * 2);
            auto plus = button(m_mainLayer, "+", {310.f, y},
                menu_selector(DailyPopup::onChange), 26.f, 20.f);
            plus->setTag(i * 2 + 1);
            m_values[i] = label(m_mainLayer, "-/10", 252.f, y, .32f, false);
        }
        button(m_mainLayer, "Send", {175.f, 24.f},
            menu_selector(DailyPopup::onSend), 100.f, 23.f);
        changed();
        return true;
    }
public:
    void onChange(CCObject* sender) {
        if (m_sent) return;
        int i = sender->getTag() / 2;
        auto& v = i == 0 ? m_ratings.enjoyment : m_ratings.experience;
        v = v ? std::clamp(*v + (sender->getTag() % 2 ? 1 : -1), 0, 10) : 0;
        m_values[i]->setString(fmt::format("{}/10", *v).c_str());
        changed();
    }
    void onSend(CCObject*) {
        if (m_sent) return;
        if (!tg::featureEnabled("daily-enabled") || !tg::featureEnabled("journal-enabled")) {
            Notification::create("Daily reports or collection are disabled", NotificationIcon::Info)->show();
            return;
        }
        if (m_message.empty()) {
            Notification::create("Select daily metrics first", NotificationIcon::Info)->show();
            return;
        }
        tg::sendTelegramText(m_message);
        m_sent = true;
        Notification::create("Daily report submitted to the upload queue", NotificationIcon::Info)->show();
        onClose(nullptr);
    }
    static DailyPopup* create(tg::LevelRef const& ref) {
        auto p = new DailyPopup();
        if (p->init(ref)) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
};
}
void tg::openDailyReport(LevelRef const& level) {
    if (!featureEnabled("daily-enabled") || !featureEnabled("journal-enabled")) {
        Notification::create(
            "Enable mod, local statistics and daily reports; press Apply",
            NotificationIcon::Info)->show();
        return;
    }
    if (auto p = DailyPopup::create(level)) p->show();
}
