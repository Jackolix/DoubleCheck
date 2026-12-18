#include "Widgets.h"
#include "external/imgui/imgui_internal.h"
#include <cmath>
#include <cstring>

using Theme::Px;

namespace {

const Palette& P() { return Theme::Colors(); }

// The color with the current alpha (dimmed inside BeginDisabled).
ImU32 Alpha(ImU32 color) { return ImGui::GetColorU32(color); }

float Length(ImVec2 a, ImVec2 b) {
    return std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
}

int g_frameWithoutEnter = -1;

// Enter, for the default button: only while no control owns the keyboard.
bool EnterPressed() {
    const ImGuiContext& g = *GImGui;
    if (g.NavCursorVisible || ImGui::IsAnyItemActive() || g.FrameCount == g_frameWithoutEnter) return false;
    return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
}

int DigitsOnly(ImGuiInputTextCallbackData* data) {
    return (data->EventChar >= '0' && data->EventChar <= '9') ? 0 : 1;
}

} // namespace

namespace UI {

ImU32 Mix(ImU32 a, ImU32 b, float t) {
    const ImVec4 x = ImGui::ColorConvertU32ToFloat4(a);
    const ImVec4 y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t,
                                                 x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t));
}

void StrokePath(ImDrawList* drawList, const ImVec2* points, int count, ImU32 color, float thickness, float fraction) {
    if (count < 2 || count > 8 || fraction <= 0.0f) return;

    float total = 0.0f;
    for (int i = 1; i < count; i++) total += Length(points[i - 1], points[i]);
    float remaining = total * (fraction < 1.0f ? fraction : 1.0f);

    ImVec2 drawn[8];
    int drawnCount = 0;
    drawn[drawnCount++] = points[0];
    for (int i = 1; i < count; i++) {
        const float length = Length(points[i - 1], points[i]);
        if (remaining >= length) {
            drawn[drawnCount++] = points[i];
            remaining -= length;
        } else {
            const float t = length > 0.0f ? remaining / length : 0.0f;
            drawn[drawnCount++] = ImVec2(points[i - 1].x + (points[i].x - points[i - 1].x) * t,
                                         points[i - 1].y + (points[i].y - points[i - 1].y) * t);
            break;
        }
    }

    drawList->AddPolyline(drawn, drawnCount, color, 0, thickness);
    for (int i = 0; i < drawnCount; i++) drawList->AddCircleFilled(drawn[i], thickness * 0.5f, color);
}

void DrawIcon(ImDrawList* drawList, Icon icon, ImVec2 c, float s, ImU32 color) {
    const float t = s * 0.075f > Px(1.5f) ? s * 0.075f : Px(1.5f);
    switch (icon) {
    case Icon::Phone: {
        const float w = s * 0.46f, h = s * 0.78f;
        drawList->AddRect(ImVec2(c.x - w / 2, c.y - h / 2), ImVec2(c.x + w / 2, c.y + h / 2), color, s * 0.1f, 0, t);
        const ImVec2 home[] = {ImVec2(c.x - s * 0.07f, c.y + h / 2 - s * 0.12f), ImVec2(c.x + s * 0.07f, c.y + h / 2 - s * 0.12f)};
        StrokePath(drawList, home, 2, color, t);
        break;
    }
    case Icon::YubiKey: {
        // A USB key seen from above: the plug, the body, and the disc you touch
        const float plugW = s * 0.28f, bodyW = s * 0.46f;
        drawList->AddRect(ImVec2(c.x - plugW / 2, c.y - s * 0.42f), ImVec2(c.x + plugW / 2, c.y - s * 0.2f), color, s * 0.03f, 0, t);
        drawList->AddRect(ImVec2(c.x - bodyW / 2, c.y - s * 0.2f), ImVec2(c.x + bodyW / 2, c.y + s * 0.42f), color, s * 0.1f, 0, t);
        drawList->AddCircle(ImVec2(c.x, c.y + s * 0.1f), s * 0.1f, color, 0, t);
        break;
    }
    case Icon::Check: {
        const ImVec2 check[] = {ImVec2(c.x - s * 0.28f, c.y + s * 0.02f), ImVec2(c.x - s * 0.08f, c.y + s * 0.22f), ImVec2(c.x + s * 0.3f, c.y - s * 0.2f)};
        StrokePath(drawList, check, 3, color, t * 1.3f);
        break;
    }
    case Icon::ChevronRight: {
        const ImVec2 chevron[] = {ImVec2(c.x - s * 0.12f, c.y - s * 0.24f), ImVec2(c.x + s * 0.12f, c.y), ImVec2(c.x - s * 0.12f, c.y + s * 0.24f)};
        StrokePath(drawList, chevron, 3, color, t);
        break;
    }
    case Icon::Warning: {
        const ImVec2 stroke[] = {ImVec2(c.x, c.y - s * 0.26f), ImVec2(c.x, c.y + s * 0.06f)};
        StrokePath(drawList, stroke, 2, color, t * 1.3f);
        drawList->AddCircleFilled(ImVec2(c.x, c.y + s * 0.27f), t * 0.85f, color);
        break;
    }
    }
}

void DrawMark(ImDrawList* drawList, ImVec2 o, float size, ImU32 first, ImU32 second, float firstDrawn, float secondDrawn) {
    // The paths of web/public/favicon.svg, on its 32 x 32 grid
    const float u = size / 32.0f;
    const ImVec2 check[] = {ImVec2(o.x + 5.5f * u, o.y + 17.0f * u), ImVec2(o.x + 10.0f * u, o.y + 21.5f * u), ImVec2(o.x + 19.0f * u, o.y + 10.5f * u)};
    const ImVec2 stroke[] = {ImVec2(o.x + 14.5f * u, o.y + 21.5f * u), ImVec2(o.x + 23.5f * u, o.y + 10.5f * u)};
    StrokePath(drawList, check, 3, first, 3.0f * u, firstDrawn);
    StrokePath(drawList, stroke, 2, second, 3.0f * u, secondDrawn);
}

void DrawSpinner(ImDrawList* drawList, ImVec2 center, float radius, ImU32 color) {
    const float thickness = radius * 0.28f > Px(2) ? radius * 0.28f : Px(2);
    const float start = static_cast<float>(ImGui::GetTime()) * 5.5f;
    drawList->AddCircle(center, radius, (color & 0x00FFFFFF) | 0x30000000, 0, thickness);
    drawList->PathArcTo(center, radius, start, start + IM_PI * 0.6f, 24);
    drawList->PathStroke(color, 0, thickness);
}

void DrawShadow(ImDrawList* drawList, ImVec2 min, ImVec2 max, float rounding) {
    const int layers = 12;
    for (int i = 0; i < layers; i++) {
        const float spread = Px(2.0f * (i + 1));
        const float drop = Px(6);
        drawList->AddRectFilled(ImVec2(min.x - spread, min.y - spread + drop), ImVec2(max.x + spread, max.y + spread + drop),
                                IM_COL32(0, 0, 0, 5), rounding + spread);
    }
}

ImVec2 Measure(ImFont* font, float size, const char* text, float wrapWidth) {
    ImGui::PushFont(font, size);
    const ImVec2 result = ImGui::CalcTextSize(text, nullptr, false, wrapWidth);
    ImGui::PopFont();
    return result;
}

void PaintText(ImDrawList* drawList, ImVec2 position, ImFont* font, float size, ImU32 color, const char* text, float wrapWidth) {
    ImGui::PushFont(font, size);
    // On whole pixels, or the text gets soft
    position = ImVec2(std::floor(position.x), std::floor(position.y));
    drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), position, color, text, nullptr, wrapWidth);
    ImGui::PopFont();
}

void Text(const char* text, ImFont* font, float size, ImU32 color, float wrapWidth) {
    const ImVec2 extent = Measure(font, size, text, wrapWidth);
    PaintText(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), font, size, Alpha(color), text, wrapWidth);
    ImGui::Dummy(extent);
}

void Space(float units) {
    ImGui::Dummy(ImVec2(0, Px(units)));
}

float ButtonWidth(const char* label, ButtonKind kind) {
    const float padding = Px(kind == ButtonKind::Quiet ? 14.0f : 24.0f);
    const float width = Measure(Theme::Semibold(), Theme::TextBody, label).x + padding * 2;
    const float minimum = kind == ButtonKind::Quiet ? 0.0f : Px(112);
    return width > minimum ? width : minimum;
}

bool Button(const char* label, ButtonKind kind, bool enabled, bool isDefault) {
    const Palette& p = P();
    const ImVec2 size(ButtonWidth(label, kind), Px(42));
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + size.x, min.y + size.y);

    ImGui::BeginDisabled(!enabled);
    bool pressed = ImGui::InvisibleButton(label, size, ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = Px(8);
    ImU32 textColor = p.text;
    switch (kind) {
    case ButtonKind::Primary:
        drawList->AddRectFilled(min, max, Alpha(hovered && !held ? p.primaryHover : p.primary), rounding);
        textColor = p.onPrimary;
        break;
    case ButtonKind::Secondary:
        drawList->AddRectFilled(min, max, Alpha(hovered ? p.surface : p.card), rounding);
        drawList->AddRect(min, max, Alpha(p.fieldBorder), rounding, 0, Px(1));
        break;
    case ButtonKind::Quiet:
        if (hovered) drawList->AddRectFilled(min, max, Alpha(p.surface), rounding);
        textColor = hovered ? p.text : p.muted;
        break;
    }

    const ImVec2 textSize = Measure(Theme::Semibold(), Theme::TextBody, label);
    PaintText(drawList, ImVec2(min.x + (size.x - textSize.x) * 0.5f, min.y + (size.y - textSize.y) * 0.5f),
             Theme::Semibold(), Theme::TextBody, Alpha(textColor), label);
    ImGui::EndDisabled();

    if (isDefault && enabled && EnterPressed()) pressed = true;
    return pressed;
}

void IgnoreEnterThisFrame() {
    g_frameWithoutEnter = ImGui::GetFrameCount();
}

bool OptionRow(const char* id, Icon icon, const char* title, const char* description, float width) {
    const Palette& p = P();
    const float pad = Px(20), tile = Px(48), gap = Px(16), chevron = Px(40);
    const float textWidth = width - pad - tile - gap - chevron;
    const ImVec2 titleSize = Measure(Theme::Semibold(), Theme::TextLead, title);
    const ImVec2 descriptionSize = Measure(Theme::Regular(), Theme::TextSmall, description, textWidth);
    const float textHeight = titleSize.y + Px(3) + descriptionSize.y;
    const float height = (textHeight > tile ? textHeight : tile) + pad * 2;

    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + width, min.y + height);
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = Px(12);
    drawList->AddRectFilled(min, max, hovered ? Mix(p.card, p.surface, 0.45f) : p.card, rounding);
    drawList->AddRect(min, max, hovered ? p.primary : p.line, rounding, 0, hovered ? Px(1.5f) : Px(1));

    const ImVec2 tileMin(min.x + pad, min.y + (height - tile) * 0.5f);
    drawList->AddRectFilled(tileMin, ImVec2(tileMin.x + tile, tileMin.y + tile), p.surface, Px(10));
    DrawIcon(drawList, icon, ImVec2(tileMin.x + tile * 0.5f, tileMin.y + tile * 0.5f), Px(30), p.surfaceText);

    const float textX = tileMin.x + tile + gap;
    const float textY = min.y + (height - textHeight) * 0.5f;
    PaintText(drawList, ImVec2(textX, textY), Theme::Semibold(), Theme::TextLead, p.text, title);
    PaintText(drawList, ImVec2(textX, textY + titleSize.y + Px(3)), Theme::Regular(), Theme::TextSmall, p.muted, description, textWidth);

    DrawIcon(drawList, Icon::ChevronRight, ImVec2(max.x - Px(28), min.y + height * 0.5f), Px(22), hovered ? p.primary : p.muted);
    return pressed;
}

float ChoiceRowHeight(const char* title, const char* description, float width) {
    const float padX = Px(16), padY = Px(13), radio = Px(20), gap = Px(14);
    const float textWidth = width - padX * 2 - radio - gap;
    return Measure(Theme::Semibold(), Theme::TextBody, title).y + Px(2) +
           Measure(Theme::Regular(), Theme::TextSmall, description, textWidth).y + padY * 2;
}

bool ChoiceRow(const char* id, const char* title, const char* description, bool selected, float width, float height) {
    const Palette& p = P();
    const float padX = Px(16), padY = Px(13), radio = Px(20), gap = Px(14);
    const float textWidth = width - padX * 2 - radio - gap;
    const ImVec2 titleSize = Measure(Theme::Semibold(), Theme::TextBody, title);
    if (height <= 0.0f) height = ChoiceRowHeight(title, description, width);

    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + width, min.y + height);
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = Px(10);
    drawList->AddRectFilled(min, max, selected || hovered ? Mix(p.card, p.surface, 0.45f) : p.card, rounding);
    drawList->AddRect(min, max, selected ? p.primary : p.line, rounding, 0, selected ? Px(1.5f) : Px(1));

    const ImVec2 center(min.x + padX + radio * 0.5f, min.y + padY + titleSize.y * 0.5f);
    drawList->AddCircle(center, radio * 0.5f, selected ? p.primary : p.fieldBorder, 0, Px(1.5f));
    if (selected) drawList->AddCircleFilled(center, radio * 0.26f, p.primary);

    const float textX = min.x + padX + radio + gap;
    PaintText(drawList, ImVec2(textX, min.y + padY), Theme::Semibold(), Theme::TextBody, p.text, title);
    PaintText(drawList, ImVec2(textX, min.y + padY + titleSize.y + Px(2)), Theme::Regular(), Theme::TextSmall, p.muted, description, textWidth);
    return pressed && !selected;
}

bool Link(const char* label) {
    const Palette& p = P();
    const ImVec2 size = Measure(Theme::Regular(), Theme::TextSmall, label);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, size, ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    PaintText(drawList, min, Theme::Regular(), Theme::TextSmall, p.surfaceText, label);
    // Underlined like a link; stronger under the pointer
    const float y = min.y + size.y - Px(1);
    drawList->AddLine(ImVec2(min.x, y), ImVec2(min.x + size.x, y), hovered ? p.surfaceText : Mix(p.card, p.surfaceText, 0.4f), Px(1));
    return pressed;
}

bool TextField(const char* id, char* buffer, size_t bufferSize, float width) {
    const Palette& p = P();
    ImGui::SetNextItemWidth(width);
    const bool changed = ImGui::InputText(id, buffer, bufferSize);
    if (ImGui::IsItemActive()) {
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), p.primary,
                                            ImGui::GetStyle().FrameRounding, 0, Px(1.5f));
    }
    return changed;
}

bool KeyOTPField(const char* id, char* buffer, size_t bufferSize, float width, bool enabled, bool takeFocus) {
    const Palette& p = P();
    // As in CodeInput: the input's own copy of the text must not outlive a check
    if (!enabled && ImGui::GetActiveID() == ImGui::GetID(id)) ImGui::ClearActiveID();

    ImGui::BeginDisabled(!enabled);
    ImGui::PushFont(Theme::Mono(), Theme::TextBody);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(Px(12), Px(12)));
    ImGui::SetNextItemWidth(width);
    if (takeFocus) ImGui::SetKeyboardFocusHere();
    const bool entered = ImGui::InputText(id, buffer, bufferSize, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemActive()) {
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), p.primary,
                                            ImGui::GetStyle().FrameRounding, 0, Px(1.5f));
    }
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::EndDisabled();
    return entered && enabled;
}

bool CodeInput(const char* id, char* buffer, int digits, bool failed, bool enabled, bool takeFocus) {
    const Palette& p = P();
    const float boxWidth = Px(48), boxHeight = Px(58), gap = Px(8), groupGap = Px(22);
    const float width = boxWidth * digits + gap * (digits - 1) + (groupGap - gap);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const size_t before = strlen(buffer);

    // A text input that is being typed in keeps its own copy of the text and
    // writes it back over the buffer. While the code is checked, and when the
    // caller empties the buffer afterwards, that copy must be gone.
    if (!enabled && ImGui::GetActiveID() == ImGui::GetID(id)) ImGui::ClearActiveID();

    // The text input itself is invisible; the boxes are drawn over it
    ImGui::BeginDisabled(!enabled);
    const ImVec4 none(0, 0, 0, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, none);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, none);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, none);
    ImGui::PushStyleColor(ImGuiCol_Border, none);
    ImGui::PushStyleColor(ImGuiCol_Text, none);
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, none);
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, none);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, none);
    ImGui::PushFont(Theme::Semibold(), Theme::TextTitle);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, (boxHeight - ImGui::GetFontSize()) * 0.5f));
    ImGui::SetNextItemWidth(width);
    if (takeFocus) ImGui::SetKeyboardFocusHere();
    const bool entered = ImGui::InputText(id, buffer, static_cast<size_t>(digits) + 1,
        ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_EnterReturnsTrue, DigitsOnly);
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(8);

    const size_t length = strlen(buffer);
    const size_t current = length < static_cast<size_t>(digits) ? length : static_cast<size_t>(digits) - 1;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    for (int i = 0; i < digits; i++) {
        const float x = origin.x + i * (boxWidth + gap) + (i >= digits / 2 ? groupGap - gap : 0.0f);
        const ImVec2 min(x, origin.y), max(x + boxWidth, origin.y + boxHeight);
        const bool isCurrent = active && static_cast<size_t>(i) == current;

        drawList->AddRectFilled(min, max, Alpha(p.field), Px(8));
        drawList->AddRect(min, max, Alpha(failed ? p.fail : isCurrent ? p.primary : p.fieldBorder), Px(8), 0,
                          failed || isCurrent ? Px(2) : Px(1));

        if (static_cast<size_t>(i) < length) {
            const char digit[2] = {buffer[i], 0};
            const ImVec2 size = ImGui::CalcTextSize(digit);
            drawList->AddText(ImVec2(x + (boxWidth - size.x) * 0.5f, origin.y + (boxHeight - size.y) * 0.5f), Alpha(p.text), digit);
        } else if (isCurrent && std::fmod(ImGui::GetTime(), 1.1) < 0.6) {
            const float caret = Px(24);
            drawList->AddLine(ImVec2(x + boxWidth * 0.5f, origin.y + (boxHeight - caret) * 0.5f),
                              ImVec2(x + boxWidth * 0.5f, origin.y + (boxHeight + caret) * 0.5f), p.text, Px(1.5f));
        }
    }
    ImGui::PopFont();
    ImGui::EndDisabled();

    return entered || (length == static_cast<size_t>(digits) && before != length);
}

void Notice(const char* text, float width) {
    const Palette& p = P();
    const float pad = Px(14), badge = Px(22), gap = Px(12);
    const float textWidth = width - pad * 2 - badge - gap;
    const ImVec2 textSize = Measure(Theme::Regular(), Theme::TextBody, text, textWidth);
    const float height = (textSize.y > badge ? textSize.y : badge) + pad * 2;

    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(min, ImVec2(min.x + width, min.y + height), p.failSoft, Px(10));
    const ImVec2 center(min.x + pad + badge * 0.5f, min.y + pad + badge * 0.5f);
    drawList->AddCircleFilled(center, badge * 0.5f, p.fail);
    DrawIcon(drawList, Icon::Warning, center, badge * 0.9f, p.failSoft);
    PaintText(drawList, ImVec2(min.x + pad + badge + gap, min.y + (height - textSize.y) * 0.5f),
             Theme::Regular(), Theme::TextBody, p.text, text, textWidth);
    ImGui::Dummy(ImVec2(width, height));
}

void Step(StepState state, const char* label) {
    const Palette& p = P();
    const float badge = Px(22), gap = Px(14), height = Px(36);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 center(min.x + badge * 0.5f, min.y + height * 0.5f);
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    ImU32 textColor = p.text;
    switch (state) {
    case StepState::Pending:
        drawList->AddCircle(center, badge * 0.5f - Px(1), p.fieldBorder, 0, Px(1.5f));
        textColor = p.muted;
        break;
    case StepState::Active:
        DrawSpinner(drawList, center, badge * 0.5f - Px(1.5f), p.primary);
        break;
    case StepState::Done:
        drawList->AddCircleFilled(center, badge * 0.5f, p.ok);
        DrawIcon(drawList, Icon::Check, center, badge * 0.8f, p.card);
        break;
    case StepState::Failed:
        drawList->AddCircleFilled(center, badge * 0.5f, p.fail);
        DrawIcon(drawList, Icon::Warning, center, badge * 0.9f, p.card);
        break;
    }

    ImFont* font = state == StepState::Active ? Theme::Semibold() : Theme::Regular();
    const ImVec2 size = Measure(font, Theme::TextBody, label);
    PaintText(drawList, ImVec2(min.x + badge + gap, min.y + (height - size.y) * 0.5f), font, Theme::TextBody, textColor, label);
    ImGui::Dummy(ImVec2(badge + gap + size.x, height));
}

void Busy(const char* text) {
    const Palette& p = P();
    const float spinner = Px(18), gap = Px(12);
    const ImVec2 size = Measure(Theme::Regular(), Theme::TextBody, text);
    const float height = size.y > spinner ? size.y : spinner;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    DrawSpinner(drawList, ImVec2(min.x + spinner * 0.5f, min.y + height * 0.5f), spinner * 0.5f - Px(1.5f), p.primary);
    PaintText(drawList, ImVec2(min.x + spinner + gap, min.y + (height - size.y) * 0.5f), Theme::Regular(), Theme::TextBody, p.muted, text);
    ImGui::Dummy(ImVec2(spinner + gap + size.x, height));
}

} // namespace UI
