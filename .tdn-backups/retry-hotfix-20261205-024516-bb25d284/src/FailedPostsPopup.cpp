#include "FailedPostsPopup.hpp"
#include "Upload.hpp"
#include "FeatureFlags.hpp"
#include "PopupKit.hpp"
#include <Geode/ui/TextArea.hpp>
#include <Geode/ui/Notification.hpp>

using namespace geode::prelude;

namespace {
class FailedPostsPopup : public tg::ui::PopupKit {
    std::vector<tg::upload::FailedPost> m_posts;
    size_t m_index = 0;
    CCNode* m_view = nullptr;
    std::string m_texture;

    void changed() override {}
    void clearTexture() {
        if (m_texture.empty()) return;
        CCTextureCache::sharedTextureCache()->removeTextureForKey(m_texture.c_str());
        m_texture.clear();
    }
    void info(std::string const& text, float x, float y,
              float width, int lines, float scale = .55f) {
        auto n = SimpleTextArea::create(text, "chatFont.fnt", scale, width);
        n->setAlignment(kCCTextAlignmentLeft);
        n->setWrappingMode(WORD_WRAP);
        n->setMaxLines(lines);
        n->setAnchorPoint({0, 1});
        n->setPosition({x, y});
        m_view->addChild(n);
    }
    void refresh() {
        m_posts = tg::upload::failedPosts();
        m_view->removeAllChildrenWithCleanup(true);
        clearTexture();
        button(m_view, "Refresh", {200.f, 14.f},
            menu_selector(FailedPostsPopup::onRefresh), 74.f, 18.f);
        if (m_posts.empty()) {
            info("No failed posts. Nothing is resent automatically after a restart.",
                20.f, 200.f, 350.f, 4, .7f);
            return;
        }
        m_index = std::min(m_index, m_posts.size() - 1);
        auto const& p = m_posts[m_index];
        info(fmt::format("{} / {}   Channel: {}{}", m_index + 1, m_posts.size(),
            p.chat, p.busy ? " (queued/sending)" : ""),
            16.f, 235.f, 365.f, 2, .6f);
        info(p.busy ? "Waiting for the upload result. Press Refresh to update." : p.reason,
            16.f, 209.f, 365.f, 3, .52f);

        bool shown = false;
        if (!p.photo.empty()) {
            std::error_code ec;
            if (std::filesystem::exists(p.photo, ec)) {
                if (auto image = CCSprite::create(p.photo.string().c_str())) {
                    m_texture = p.photo.string();
                    auto size = image->getContentSize();
                    if (size.width > 0 && size.height > 0) {
                        image->setScale(std::min(180.f / size.width, 100.f / size.height));
                        image->setPosition({106.f, 126.f});
                        m_view->addChild(image);
                        shown = true;
                    }
                }
            }
        }
        if (!shown)
            info(p.photo.empty() ? "Text-only post" : "Image preview unavailable",
                20.f, 140.f, 170.f, 3, .6f);

        auto scroll = ScrollLayer::create({174.f, 100.f});
        scroll->setPosition({210.f, 76.f});
        m_view->addChild(scroll);
        auto caption = SimpleTextArea::create(
            p.text.empty() ? "(No caption)" : p.text, "chatFont.fnt", .5f, 166.f);
        caption->setAlignment(kCCTextAlignmentLeft);
        caption->setWrappingMode(WORD_WRAP);
        float h = std::max(100.f, caption->getContentSize().height + 10.f);
        scroll->m_contentLayer->setContentSize({174.f, h});
        caption->setAnchorPoint({0.f, 1.f});
        caption->setPosition({4.f, h - 4.f});
        scroll->m_contentLayer->addChild(caption);
        scroll->scrollToTop();

        auto send = button(m_view, "Send", {150.f, 49.f},
            menu_selector(FailedPostsPopup::onSend), 74.f, 23.f);
        auto del = button(m_view, "Delete", {250.f, 49.f},
            menu_selector(FailedPostsPopup::onDelete), 74.f, 23.f);
        send->setEnabled(!p.busy);
        del->setEnabled(!p.busy);
        button(m_view, "<", {38.f, 49.f},
            menu_selector(FailedPostsPopup::onPrev), 30.f, 23.f);
        button(m_view, ">", {362.f, 49.f},
            menu_selector(FailedPostsPopup::onNext), 30.f, 23.f);
    }
    void refreshLater() {
        retain();
        geode::queueInMainThread([this] {
            if (isRunning()) refresh();
            release();
        });
    }
    bool init() {
        tg::ui::refreshTheme();
        if (!Popup::init(400.f, 280.f, tg::ui::theme().popupTexture)) return false;
        m_width = 376.f;
        setTitle("Failed posts", "bigFont.fnt", .6f, 20.f);
        m_view = CCNode::create();
        m_mainLayer->addChild(m_view);
        refresh();
        return true;
    }
public:
    void onRefresh(CCObject*) { refreshLater(); }
    void onPrev(CCObject*) {
        if (!m_posts.empty()) m_index = (m_index + m_posts.size() - 1) % m_posts.size();
        refreshLater();
    }
    void onNext(CCObject*) {
        if (!m_posts.empty()) m_index = (m_index + 1) % m_posts.size();
        refreshLater();
    }
    void onSend(CCObject*) {
        if (m_posts.empty()) return;
        auto p = m_posts[m_index];
        if (p.busy) return;
        if (!tg::masterEnabled()) {
            Notification::create("Enable the mod first", NotificationIcon::Info)->show();
            return;
        }
        retain();
        createQuickPopup("Send saved post?",
            "Send to the ORIGINAL saved channel? A timed-out request may already exist there.",
            "Cancel", "Send",
            [this, id = p.id](FLAlertLayer*, bool yes) {
                if (yes) {
                    bool ok = tg::upload::retryFailed(id);
                    Notification::create(
                        ok ? "Post queued" : "Could not queue post; check bot and saved status",
                        ok ? NotificationIcon::Info : NotificationIcon::Error)->show();
                }
                refreshLater();
                release();
            });
    }
    void onDelete(CCObject*) {
        if (m_posts.empty()) return;
        auto p = m_posts[m_index];
        if (p.busy) return;
        retain();
        createQuickPopup("Delete saved post?",
            "Remove the local PNG and caption? Messages already in Telegram are not deleted.",
            "Cancel", "Delete",
            [this, id = p.id](FLAlertLayer*, bool yes) {
                if (yes && !tg::upload::deleteFailed(id))
                    Notification::create("Cannot delete this post", NotificationIcon::Error)->show();
                refreshLater();
                release();
            });
    }
    void onClose(CCObject* sender) override {
        clearTexture();
        Popup::onClose(sender);
    }
    static FailedPostsPopup* create() {
        auto p = new FailedPostsPopup();
        if (p->init()) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
};
}
void tg::openFailedPosts() {
    if (auto p = FailedPostsPopup::create()) p->show();
}
