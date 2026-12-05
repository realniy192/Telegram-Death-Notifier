#include "Theme.hpp"

#include <algorithm>
#include <cmath>

namespace tg::ui {

namespace {

// Same brightness calculation as the random-theme picker.
float luma(ccColor3B c) {
    return .299f * c.r + .587f * c.g + .114f * c.b;
}

ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return {
        (GLubyte)std::lround(a.r + (b.r - (int)a.r) * t),
        (GLubyte)std::lround(a.g + (b.g - (int)a.g) * t),
        (GLubyte)std::lround(a.b + (b.b - (int)a.b) * t)
    };
}

ccColor3B brighten(ccColor3B c, float t) { return mix(c, {255, 255, 255}, t); }
ccColor3B darken(ccColor3B c, float t) { return mix(c, {0, 0, 0}, t); }

// The original warm look that matches the brown GD popup.
Theme classic() {
    Theme t;
    t.popupTexture = "GJ_square01.png";
    t.popupTint = {255, 255, 255};
    t.cardColor = {0, 0, 0};
    t.cardOpacity = 70;
    t.idleTexture = "GJ_button_01.png";
    t.activeTexture = "GJ_button_02.png";
    t.dangerTexture = "GJ_button_06.png";
    t.neutralTexture = "GJ_button_04.png";
    t.idleFont = "goldFont.fnt";
    t.activeFont = "bigFont.fnt";
    t.titleFont = "goldFont.fnt";
    t.hint = {245, 230, 205};
    t.muted = {200, 168, 130};
    t.bright = {255, 255, 255};
    t.accent = {255, 214, 70};
    t.preview = {230, 210, 175};
    t.ok = {120, 230, 140};
    t.warn = {255, 205, 90};
    t.error = {255, 110, 110};
    t.bar = {255, 200, 60, 210};
    t.chip = {255, 190, 50};
    t.chipOpacity = 50;
    return t;
}

Theme ocean() {
    Theme t = classic();
    t.popupTexture = "GJ_square02.png";
    t.cardColor = {0, 15, 50};
    t.cardOpacity = 80;
    t.idleTexture = "GJ_button_02.png";
    t.activeTexture = "GJ_button_01.png";
    t.hint = {225, 240, 255};
    t.muted = {150, 195, 235};
    t.accent = {120, 225, 255};
    t.preview = {205, 228, 250};
    t.bar = {120, 225, 255, 210};
    t.chip = {90, 200, 255};
    t.chipOpacity = 55;
    return t;
}

Theme dark() {
    Theme t = classic();
    // Check in game: if this square is not dark enough, tint it instead,
    // e.g. GJ_square02.png with popupTint {70, 70, 75}.
    t.popupTexture = "GJ_square05.png";
    t.cardColor = {0, 0, 0};
    t.cardOpacity = 100;
    t.idleTexture = "GJ_button_04.png";
    t.activeTexture = "GJ_button_01.png";
    t.idleFont = "bigFont.fnt";
    t.titleFont = "bigFont.fnt";
    t.hint = {225, 225, 230};
    t.muted = {150, 150, 160};
    t.accent = {255, 160, 70};
    t.preview = {200, 200, 205};
    t.bar = {255, 160, 70, 210};
    t.chip = {255, 160, 70};
    return t;
}

// Telegram dark mode: navy background, #5EB5F7 accent.
Theme telegram() {
    Theme t = classic();
    t.popupTexture = "GJ_square02.png";
    t.popupTint = {110, 130, 160}; // darkens the blue square toward navy
    t.cardColor = {0, 0, 0};
    t.cardOpacity = 90;
    t.idleTexture = "GJ_button_04.png";
    t.activeTexture = "GJ_button_02.png";
    t.idleFont = "bigFont.fnt";
    t.titleFont = "bigFont.fnt";
    t.hint = {235, 242, 250};
    t.muted = {130, 160, 190};
    t.accent = {94, 181, 247};
    t.preview = {200, 215, 235};
    t.bar = {94, 181, 247, 220};
    t.chip = {94, 181, 247};
    t.chipOpacity = 60;
    return t;
}

// Custom: the player's three colors drive what they actually look at —
// every button, a visible backdrop panel, and the three matching preview
// samples — while the popup's own drawn frame (GD artwork: a painted
// border/bevel, never a flat color even when "neutral") stays the same
// dark panel Dark uses. Tinting that frame with an arbitrary color was an
// earlier bug: its own baked-in shading fought the tint.
//
// Row cards (the translucent inset bar behind every toggle, on every tab,
// built into PopupKit::card()) are NOT "Background color": that was a
// second bug — a literal, fully-opaque fill there turned every row on
// every tab solid, however loud the picked color. They stay a subtle
// translucent panel instead, light-on-dark or dark-on-light depending on
// the background's own brightness, so they read against any background.
Theme custom(ThemeCfg const& cfg) {
    Theme t = classic();
    t.popupTexture = "GJ_square05.png"; // same neutral dark frame as Dark
    t.popupTint = {255, 255, 255};      // left untinted: see comment above
    t.customBackdrop = true;
    t.backdropColor = cfg.backgroundColor;
    bool backgroundIsDark = luma(cfg.backgroundColor) < 128.f;
    t.cardColor = backgroundIsDark ? ccColor3B{255, 255, 255} : ccColor3B{0, 0, 0};
    t.cardOpacity = 60;
    t.idleTexture = "GJ_button_04.png"; // grey; tinted below via buttonTint
    t.activeTexture = "GJ_button_04.png"; // same grey; tinted via activeTint,
                                           // so "selected" stays the player's
                                           // own color family, just brighter
    t.buttonTint = cfg.buttonColor;
    t.activeTint = brighten(cfg.buttonColor, .5f);
    // goldFont has a built-in gradient that a multiply tint can't fully
    // override; bigFont is flat white and tints cleanly.
    t.idleFont = "bigFont.fnt";
    t.activeFont = "bigFont.fnt";
    t.titleFont = "bigFont.fnt";
    t.hint = cfg.textColor;
    t.muted = mix(cfg.textColor, cfg.backgroundColor, .45f);
    t.preview = mix(cfg.textColor, cfg.backgroundColor, .25f);
    t.accent = brighten(cfg.buttonColor, .35f);
    t.bar = { t.accent.r, t.accent.g, t.accent.b, 210 };
    t.chip = cfg.buttonColor;
    t.chipOpacity = 55;
    return t;
}

Theme s_theme = classic();

}

Theme buildTheme(ThemeCfg const& cfg) {
    if (cfg.preset == "Ocean") return ocean();
    if (cfg.preset == "Dark") return dark();
    if (cfg.preset == "Telegram") return telegram();
    if (cfg.preset == "Custom") return custom(cfg);
    return classic();
}

Theme const& theme() {
    return s_theme;
}

void refreshTheme() {
    s_theme = buildTheme(tg::loadGlobalCfg().theme);
}

}
