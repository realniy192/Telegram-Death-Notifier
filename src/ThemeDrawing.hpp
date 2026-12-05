#pragma once
#include "Theme.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace tg::ui {
inline cocos2d::CCDrawNode* framedPanel(
    cocos2d::CCSize size, ccColor3B fill, ccColor3B border,
    float radius = 7.f, float stroke = 1.2f
) {
    auto node = cocos2d::CCDrawNode::create();
    node->setContentSize(size);
    radius = std::max(0.f, std::min(
        radius, std::min(size.width, size.height) / 2.f - stroke));
    std::array<cocos2d::CCPoint, 36> points;
    constexpr float pi = 3.14159265358979323846f;
    cocos2d::CCPoint centers[] = {
        {size.width - radius - stroke, size.height - radius - stroke},
        {radius + stroke, size.height - radius - stroke},
        {radius + stroke, radius + stroke},
        {size.width - radius - stroke, radius + stroke}
    };
    for (int corner = 0; corner < 4; ++corner) {
        for (int step = 0; step < 9; ++step) {
            float angle = (corner * 90.f + step * 90.f / 8.f) * pi / 180.f;
            points[corner * 9 + step] = centers[corner] +
                cocos2d::CCPoint{std::cos(angle) * radius, std::sin(angle) * radius};
        }
    }
    node->drawPolygon(points.data(), static_cast<unsigned>(points.size()),
        ccc4FFromccc3B(fill), stroke, ccc4FFromccc3B(border));
    return node;
}

inline cocos2d::CCNode* customButton(
    std::string const& title, float width, float height,
    Theme const& t, bool selected = false
) {
    auto holder = cocos2d::CCNode::create();
    holder->setContentSize({width, height});
    holder->setAnchorPoint({.5f, .5f});
    holder->addChild(framedPanel(
        {width, height}, selected ? t.activeTint : t.buttonTint,
        t.frameColor, 4.f, .8f));
    auto text = cocos2d::CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
    text->setColor(selected ? t.activeText : t.buttonText);
    text->limitLabelWidth(width - 10.f, .48f, .18f);
    float h = text->getScaledContentHeight();
    if (h > height - 8.f) text->setScale(text->getScale() * (height - 8.f) / h);
    text->setPosition({width / 2, height / 2});
    holder->addChild(text, 1);
    return holder;
}
}
