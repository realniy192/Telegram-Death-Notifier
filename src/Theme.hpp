#pragma once

// Look of the mod's popups. Every color, texture and font of the UI comes
// from here. Classic/Ocean/Dark/Telegram are fixed presets; Custom is built
// from the three colors the player picks in the Themes tab.
#include <Geode/Geode.hpp>
#include "Settings.hpp"

namespace tg::ui {

using namespace geode::prelude;

// Keep in sync with the tag order of the preset buttons in buildThemes()
// and with onThemePreset() in SettingsPopup.cpp.
constexpr char const* kThemePresets[] = { "Classic", "Ocean", "Dark", "Telegram", "Custom" };
constexpr int kThemePresetCount = 5;

struct Theme {
    // Popup frame (vanilla GJ_square textures) and a multiply tint for it.
    char const* popupTexture;
    ccColor3B popupTint;
    // Translucent rows behind controls (PopupKit::card).
    ccColor3B cardColor;
    GLubyte cardOpacity;
    // Buttons.
    char const* idleTexture;
    char const* activeTexture;
    char const* dangerTexture;
    char const* neutralTexture;
    char const* idleFont;
    char const* activeFont;
    char const* titleFont;
    // Multiply tint applied to every IDLE button sprite (buttonSprite() in
    // PopupKit.hpp). White = no visible change; only Custom sets this to
    // the player's picked button color, so the four fixed presets keep
    // their hand-picked vanilla button look untouched.
    ccColor3B buttonTint = {255, 255, 255};
    // Same, but for the ACTIVE/selected look of a two-state choice button
    // (a selected tab, the selected Runs mode, etc). Kept separate from
    // buttonTint so "selected" still visibly differs from "idle" even when
    // both are derived from the same picked button color.
    ccColor3B activeTint = {255, 255, 255};
    // When true, a flat rectangle of backdropColor is drawn behind the
    // popup's own content (SettingsPopup::init()), so "Background color"
    // is visible somewhere literal instead of only implied by row cards.
    ccColor3B frameColor = {255, 255, 255};
    ccColor3B buttonText = {255, 255, 255};
    ccColor3B activeText = {255, 255, 255};
    bool customBackdrop = false;
    ccColor3B backdropColor = {0, 0, 0};
    // Text.
    ccColor3B hint;    // main explanation text
    ccColor3B muted;   // secondary notes
    ccColor3B bright;  // *keyword* in rich text
    ccColor3B accent;  // [value] in rich text
    ccColor3B preview;
    ccColor3B ok;
    ccColor3B warn;
    ccColor3B error;
    // Accent decorations.
    ccColor4B bar;     // vertical bar of info boxes
    ccColor3B chip;    // placeholder pill background
    GLubyte chipOpacity;
};

// Builds a Theme from a saved/staged ThemeCfg. Pure function: used both for
// the popup's own skin (theme()/refreshTheme(), below) and for the Themes
// tab's live preview of an not-yet-applied selection.
Theme buildTheme(ThemeCfg const& cfg);

// Main thread only. Popups call refreshTheme() when they open, so a changed
// setting applies the next time a popup is opened.
Theme const& theme();
void refreshTheme();

}
