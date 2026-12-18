#pragma once

// The pieces the enrollment screens are built from. Sizes are in units
// (Theme::Px), colors come from Theme::Colors().

#include "Theme.h"
#include <cstddef>

namespace UI {

enum class Icon { Phone, YubiKey, Check, ChevronRight, Warning };
enum class ButtonKind { Primary, Secondary, Quiet };
enum class StepState { Pending, Active, Done, Failed };

// --- Drawing ---------------------------------------------------------------

ImU32 Mix(ImU32 a, ImU32 b, float t);

// A line through the points with round ends and joints; fraction < 1 draws
// only the first part of its length.
void StrokePath(ImDrawList* drawList, const ImVec2* points, int count, ImU32 color, float thickness, float fraction = 1.0f);

void DrawIcon(ImDrawList* drawList, Icon icon, ImVec2 center, float size, ImU32 color);

// The DoubleCheck mark: one check for the password, a second stroke for the
// second factor. size is the side of the square it fills.
void DrawMark(ImDrawList* drawList, ImVec2 topLeft, float size, ImU32 first, ImU32 second,
              float firstDrawn = 1.0f, float secondDrawn = 1.0f);

void DrawSpinner(ImDrawList* drawList, ImVec2 center, float radius, ImU32 color);
void DrawShadow(ImDrawList* drawList, ImVec2 min, ImVec2 max, float rounding);

ImVec2 Measure(ImFont* font, float size, const char* text, float wrapWidth = 0.0f);
void PaintText(ImDrawList* drawList, ImVec2 position, ImFont* font, float size, ImU32 color, const char* text, float wrapWidth = 0.0f);

// --- Layout items ----------------------------------------------------------

// A paragraph at the cursor.
void Text(const char* text, ImFont* font, float size, ImU32 color, float wrapWidth = 0.0f);

// Vertical space.
void Space(float units);

float ButtonWidth(const char* label, ButtonKind kind);

// isDefault: Enter presses it while no other control has the keyboard.
bool Button(const char* label, ButtonKind kind, bool enabled = true, bool isDefault = false);

// For the rest of this frame Enter presses no default button: the key press
// that led to another screen is not also that screen's answer.
void IgnoreEnterThisFrame();

// A way to go on: icon, title, a sentence, and the whole row is the button.
bool OptionRow(const char* id, Icon icon, const char* title, const char* description, float width);

// One of several answers; returns true when it is picked. Rows next to each
// other get the height of the highest (ChoiceRowHeight).
float ChoiceRowHeight(const char* title, const char* description, float width);
bool ChoiceRow(const char* id, const char* title, const char* description, bool selected, float width, float height = 0.0f);

bool Link(const char* label);

bool TextField(const char* id, char* buffer, size_t bufferSize, float width);

// One box per digit. buffer holds digits + 1 chars. Returns true when the
// last digit was entered or Enter was pressed.
bool CodeInput(const char* id, char* buffer, int digits, bool failed, bool enabled, bool takeFocus);

// The field a YubiKey types its one-time password into when it is touched
// (Yubico OTP, 44 characters). Returns true when Enter was pressed, which the
// key does after the password.
bool KeyOTPField(const char* id, char* buffer, size_t bufferSize, float width, bool enabled, bool takeFocus);

// What went wrong and what to do about it.
void Notice(const char* text, float width);

// One line of a list of steps, with its state in front.
void Step(StepState state, const char* label);

// A spinner with a sentence next to it.
void Busy(const char* text);

} // namespace UI
