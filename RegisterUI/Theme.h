#pragma once

// Colors, type and scale of the enrollment screens.
//
// The palette is the console's (web/src/index.css): pine for the brand, brass
// for the second factor, in a light and a dark set that follow Windows.
// Sizes are written in units of one pixel at 100 % display scaling.

#include "external/imgui/imgui.h"

struct Palette {
    ImU32 backdrop;        // the screen behind the card
    ImU32 backdropMark;    // the large mark on it
    ImU32 onBackdrop;
    ImU32 onBackdropMuted;

    ImU32 card;
    ImU32 text;
    ImU32 muted;
    ImU32 line;            // borders and dividers
    ImU32 surface;         // icon tiles, hovered rows
    ImU32 surfaceText;
    ImU32 field;           // input background
    ImU32 fieldBorder;

    ImU32 primary;         // the main button, selection, focus
    ImU32 primaryHover;
    ImU32 onPrimary;

    ImU32 markTile;        // the square behind the mark
    ImU32 onMarkTile;
    ImU32 brass;
    ImU32 brassSoft;
    ImU32 ok;
    ImU32 okSoft;
    ImU32 fail;
    ImU32 failSoft;
};

namespace Theme {

// Type scale. ImGui measures a font by its line height, which for Segoe UI is
// 4/3 of the size that Windows and CSS name: these are 13, 15, 17 and 25 px.
const float TextSmall = 17.0f;
const float TextBody = 20.0f;
const float TextLead = 23.0f;
const float TextTitle = 33.0f;

// Loads the fonts and sets the ImGui style. scale: pixels per unit.
void Apply(float scale, bool dark);

// Whether Windows is set to dark apps.
bool WindowsUsesDarkMode();

const Palette& Colors();
bool IsDark();
float Scale();

// Units to whole pixels.
float Px(float units);

ImFont* Regular();
ImFont* Semibold();
ImFont* Mono();

} // namespace Theme
