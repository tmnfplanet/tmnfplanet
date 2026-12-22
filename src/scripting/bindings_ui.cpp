#include "scripting/bindings.h"

#include "game/tmnf_state.h"
#include "ui/overlay.h"

#include <imgui.h>
#include <cstring>
#include <string>
#include <vector>

namespace {

using op::script::Vec2;
using op::script::Vec4;

bool UI_IsOverlayShown() {
    return op::Overlay::Instance().IsOverlayVisible();
}

bool UI_IsHudEditMode() {
    return op::Overlay::Instance().IsHudEditMode();
}

void UI_SetHudEditMode(bool enabled) {
    op::Overlay::Instance().SetHudEditMode(enabled);
}

Vec2 UI_HudWidget(const std::string& id, const Vec2& defaultPos, const Vec2& size) {
    float x = defaultPos.x;
    float y = defaultPos.y;
    op::Overlay::Instance().UpdateHudWidget(id, defaultPos.x, defaultPos.y, size.x, size.y, x, y);
    return Vec2{x, y};
}

void UI_SetHudPos(const std::string& id, const Vec2& pos) {
    op::Overlay::Instance().SetHudWidgetPos(id, pos.x, pos.y);
}

void UI_ResetHudPos(const std::string& id) {
    op::Overlay::Instance().ResetHudWidgetPos(id);
}

bool UI_Begin(const std::string& title, int flags) {
    return ImGui::Begin(title.c_str(), nullptr, flags);
}

bool UI_BeginOpen(const std::string& title, bool& open, int flags) {
    return ImGui::Begin(title.c_str(), &open, flags);
}

void UI_End() {
    ImGui::End();
}

void UI_SetNextWindowSize(const Vec2& size) {
    ImGui::SetNextWindowSize(ImVec2(size.x, size.y), ImGuiCond_FirstUseEver);
}

void UI_SetNextWindowPos(const Vec2& pos) {
    ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y), ImGuiCond_FirstUseEver);
}

void UI_Text(const std::string& text) {
    ImGui::TextUnformatted(text.c_str());
}

void UI_TextColored(const Vec4& col, const std::string& text) {
    ImGui::TextColored(ImVec4(col.x, col.y, col.z, col.w), "%s", text.c_str());
}

bool UI_Button(const std::string& label) {
    return ImGui::Button(label.c_str());
}

bool UI_Checkbox(const std::string& label, bool value) {
    ImGui::Checkbox(label.c_str(), &value);
    return value;
}

float UI_SliderFloat(const std::string& label, float value, float minVal, float maxVal) {
    ImGui::SliderFloat(label.c_str(), &value, minVal, maxVal);
    return value;
}

int UI_SliderInt(const std::string& label, int value, int minVal, int maxVal) {
    ImGui::SliderInt(label.c_str(), &value, minVal, maxVal);
    return value;
}

void UI_Separator() { ImGui::Separator(); }
void UI_SameLine() { ImGui::SameLine(); }
void UI_Spacing() { ImGui::Spacing(); }
void UI_Dummy(const Vec2& size) { ImGui::Dummy(ImVec2(size.x, size.y)); }
void UI_SetNextItemWidth(float width) { ImGui::SetNextItemWidth(width); }
bool UI_CollapsingHeader(const std::string& label) { return ImGui::CollapsingHeader(label.c_str()); }
bool UI_Selectable(const std::string& label, bool selected) { return ImGui::Selectable(label.c_str(), selected); }

void UI_BeginChild(const std::string& id, const Vec2& size, bool border) {
    ImGui::BeginChild(id.c_str(), ImVec2(size.x, size.y), border);
}
void UI_EndChild() { ImGui::EndChild(); }

std::string UI_InputText(const std::string& label, const std::string& value) {
    char buf[512] = {};
    std::strncpy(buf, value.c_str(), sizeof(buf) - 1);
    ImGui::InputText(label.c_str(), buf, sizeof(buf));
    return std::string(buf);
}

int UI_Combo(const std::string& label, int currentItem, const std::string& pipeItems) {
    std::vector<std::string> items;
    size_t pos = 0;
    while (pos <= pipeItems.size()) {
        size_t sep = pipeItems.find('|', pos);
        items.push_back(sep == std::string::npos ? pipeItems.substr(pos) : pipeItems.substr(pos, sep - pos));
        if (sep == std::string::npos) break;
        pos = sep + 1;
    }
    if (items.empty()) return currentItem;
    if (currentItem < 0 || currentItem >= static_cast<int>(items.size())) currentItem = 0;
    if (ImGui::BeginCombo(label.c_str(), items[static_cast<size_t>(currentItem)].c_str())) {
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            bool sel = (i == currentItem);
            if (ImGui::Selectable(items[static_cast<size_t>(i)].c_str(), sel)) {
                currentItem = i;
            }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return currentItem;
}

bool UI_MenuItem(const std::string& label, const std::string& shortcut, bool selected) {
    return ImGui::MenuItem(label.c_str(), shortcut.empty() ? nullptr : shortcut.c_str(), selected);
}

bool UI_BeginMenu(const std::string& label) {
    return ImGui::BeginMenu(label.c_str());
}

void UI_EndMenu() {
    ImGui::EndMenu();
}

void UI_DrawRectFilled(const Vec2& pos, const Vec2& size, const Vec4& col, float rounding) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddRectFilled(ImVec2(pos.x, pos.y), ImVec2(pos.x + size.x, pos.y + size.y), c, rounding);
}

void UI_DrawRect(const Vec2& pos, const Vec2& size, const Vec4& col, float rounding, float thickness) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddRect(ImVec2(pos.x, pos.y), ImVec2(pos.x + size.x, pos.y + size.y), c, rounding, 0, thickness);
}

void UI_DrawText(const Vec2& pos, const std::string& text, const Vec4& col) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddText(ImVec2(pos.x, pos.y), c, text.c_str());
}

ImFont* PickHudFont(float fontSize, bool bold) {
    auto& ov = op::Overlay::Instance();
    if (fontSize >= 20.0f) {
        if (ImFont* f = ov.GetBigBoldFont()) return f;
    }
    if (bold) {
        if (ImFont* f = ov.GetBoldFont()) return f;
    }
    if (ImFont* f = ov.GetDefaultFont()) return f;
    return ImGui::GetFont();
}

void UI_DrawTextEx(const Vec2& pos, const std::string& text, const Vec4& col, float fontSize) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImFont* font = PickHudFont(fontSize, fontSize >= 20.0f);
    float sz = (fontSize > 0.5f) ? fontSize : (font ? font->FontSize : 15.0f);
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddText(font, sz, ImVec2(pos.x, pos.y), c, text.c_str());
}

void UI_DrawTextBold(const Vec2& pos, const std::string& text, const Vec4& col, float fontSize) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImFont* font = PickHudFont(fontSize, true);
    float sz = (fontSize > 0.5f) ? fontSize : (font ? font->FontSize : 15.5f);
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddText(font, sz, ImVec2(pos.x, pos.y), c, text.c_str());
}

void UI_DrawTextShadow(const Vec2& pos, const std::string& text, const Vec4& col, float fontSize, bool bold) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImFont* font = PickHudFont(fontSize, bold);
    float sz = (fontSize > 0.5f) ? fontSize : (font ? font->FontSize : 15.5f);
    float shadowA = col.w * 0.72f;
    if (shadowA < 0.0f) shadowA = 0.0f;
    if (shadowA > 1.0f) shadowA = 1.0f;
    ImU32 sh = ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, shadowA));
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    float off = (sz >= 20.0f) ? 1.5f : 1.0f;
    dl->AddText(font, sz, ImVec2(pos.x + off, pos.y + off), sh, text.c_str());
    dl->AddText(font, sz, ImVec2(pos.x, pos.y), c, text.c_str());
}

void UI_DrawCard(const Vec2& pos, const Vec2& size, float opacity, float rounding, const Vec4& accentCol) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    float op = (opacity < 0.0f) ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
    ImVec2 pMin(pos.x, pos.y);
    ImVec2 pMax(pos.x + size.x, pos.y + size.y);

    // Subtle soft drop shadow for depth
    dl->AddRectFilled(
        ImVec2(pMin.x - 1.0f, pMin.y + 2.0f),
        ImVec2(pMax.x + 1.0f, pMax.y + 3.0f),
        ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, 0.32f * op)),
        rounding + 1.0f
    );

    // Deep charcoal translucent TM2020 surface
    dl->AddRectFilled(
        pMin,
        pMax,
        ImGui::ColorConvertFloat4ToU32(ImVec4(0.055f, 0.063f, 0.082f, op)),
        rounding
    );

    // Subtle top sheen gradient
    float sheenH = (size.y < 28.0f) ? size.y : 28.0f;
    dl->AddRectFilledMultiColor(
        ImVec2(pMin.x + 1.0f, pMin.y + 1.0f),
        ImVec2(pMax.x - 1.0f, pMin.y + sheenH),
        ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.045f * op)),
        ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.045f * op)),
        ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.00f)),
        ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.00f))
    );

    // Crisp hairline border
    ImVec4 bdCol = (accentCol.w > 0.01f)
        ? ImVec4(accentCol.x, accentCol.y, accentCol.z, 0.45f * accentCol.w)
        : ImVec4(1.0f, 1.0f, 1.0f, 0.12f * (op > 0.25f ? 1.0f : op * 4.0f));
    dl->AddRect(pMin, pMax, ImGui::ColorConvertFloat4ToU32(bdCol), rounding, 0, 1.0f);

    // Optional left accent indicator strip
    if (accentCol.w > 0.01f && size.y >= 18.0f) {
        float insetY = (rounding > 4.0f) ? 5.0f : 3.0f;
        if (insetY * 2.0f < size.y - 4.0f) {
            dl->AddRectFilled(
                ImVec2(pMin.x, pMin.y + insetY),
                ImVec2(pMin.x + 3.0f, pMax.y - insetY),
                ImGui::ColorConvertFloat4ToU32(ImVec4(accentCol.x, accentCol.y, accentCol.z, accentCol.w)),
                1.5f
            );
        }
    }
}

void UI_DrawCardSimple(const Vec2& pos, const Vec2& size, float opacity, float rounding) {
    UI_DrawCard(pos, size, opacity, rounding, Vec4{0.0f, 0.0f, 0.0f, 0.0f});
}

void UI_DrawRectFilledMultiColor(
    const Vec2& pos,
    const Vec2& size,
    const Vec4& colTL,
    const Vec4& colTR,
    const Vec4& colBR,
    const Vec4& colBL
) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    dl->AddRectFilledMultiColor(
        ImVec2(pos.x, pos.y),
        ImVec2(pos.x + size.x, pos.y + size.y),
        ImGui::ColorConvertFloat4ToU32(ImVec4(colTL.x, colTL.y, colTL.z, colTL.w)),
        ImGui::ColorConvertFloat4ToU32(ImVec4(colTR.x, colTR.y, colTR.z, colTR.w)),
        ImGui::ColorConvertFloat4ToU32(ImVec4(colBR.x, colBR.y, colBR.z, colBR.w)),
        ImGui::ColorConvertFloat4ToU32(ImVec4(colBL.x, colBL.y, colBL.z, colBL.w))
    );
}

void UI_DrawLine(const Vec2& p1, const Vec2& p2, const Vec4& col, float thickness) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddLine(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), c, thickness);
}

void UI_DrawCircleFilled(const Vec2& center, float radius, const Vec4& col) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddCircleFilled(ImVec2(center.x, center.y), radius, c);
}

void UI_DrawCircle(const Vec2& center, float radius, const Vec4& col, float thickness) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddCircle(ImVec2(center.x, center.y), radius, c, 0, thickness);
}

void UI_DrawTriangleFilled(const Vec2& p1, const Vec2& p2, const Vec2& p3, const Vec4& col) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;
    ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w));
    dl->AddTriangleFilled(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), ImVec2(p3.x, p3.y), c);
}

Vec2 UI_MeasureText(const std::string& text) {
    ImVec2 sz = ImGui::CalcTextSize(text.c_str());
    return Vec2{sz.x, sz.y};
}

Vec2 UI_MeasureTextEx(const std::string& text, float fontSize) {
    ImFont* font = PickHudFont(fontSize, fontSize >= 20.0f);
    if (!font) {
        ImVec2 sz = ImGui::CalcTextSize(text.c_str());
        return Vec2{sz.x, sz.y};
    }
    float szVal = (fontSize > 0.5f) ? fontSize : font->FontSize;
    ImVec2 sz = font->CalcTextSizeA(szVal, FLT_MAX, 0.0f, text.c_str());
    return Vec2{sz.x, sz.y};
}

Vec2 UI_MeasureTextBold(const std::string& text, float fontSize) {
    ImFont* font = PickHudFont(fontSize, true);
    if (!font) {
        ImVec2 sz = ImGui::CalcTextSize(text.c_str());
        return Vec2{sz.x, sz.y};
    }
    float szVal = (fontSize > 0.5f) ? fontSize : font->FontSize;
    ImVec2 sz = font->CalcTextSizeA(szVal, FLT_MAX, 0.0f, text.c_str());
    return Vec2{sz.x, sz.y};
}

void DrawEyeVector(ImDrawList* dl, ImVec2 center, float size, bool active, bool hovered) {
    if (!dl) return;
    float hw = size * 0.50f;
    float hh = size * 0.30f;

    ImVec4 colVec = active
        ? (hovered ? ImVec4(0.45f, 1.00f, 0.68f, 1.0f) : ImVec4(0.24f, 0.94f, 0.56f, 1.0f))
        : (hovered ? ImVec4(0.84f, 0.90f, 0.98f, 1.0f) : ImVec4(0.48f, 0.54f, 0.64f, 0.92f));
    ImU32 col = ImGui::ColorConvertFloat4ToU32(colVec);

    // Draw top and bottom eyelid curves (quadratic Bezier via 2 cubic control points)
    ImVec2 left(center.x - hw, center.y);
    ImVec2 right(center.x + hw, center.y);
    ImVec2 topCtrl1(center.x - hw * 0.45f, center.y - hh * 1.45f);
    ImVec2 topCtrl2(center.x + hw * 0.45f, center.y - hh * 1.45f);
    ImVec2 botCtrl1(center.x + hw * 0.45f, center.y + hh * 1.45f);
    ImVec2 botCtrl2(center.x - hw * 0.45f, center.y + hh * 1.45f);

    float stroke = size >= 15.0f ? 1.5f : 1.25f;
    dl->AddBezierCubic(left, topCtrl1, topCtrl2, right, col, stroke, 10);
    dl->AddBezierCubic(right, botCtrl1, botCtrl2, left, col, stroke, 10);

    if (active) {
        float irisR = size * 0.21f;
        dl->AddCircleFilled(center, irisR, col, 14);
        ImU32 pupilCol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.05f, 0.12f, 0.10f, 1.0f));
        dl->AddCircleFilled(center, irisR * 0.48f, pupilCol, 10);
    } else {
        float irisR = size * 0.16f;
        dl->AddCircle(center, irisR, col, 12, 1.1f);
        // Diagonal slash across closed/off eye
        float sx = hw * 0.72f;
        float sy = hh * 1.35f;
        dl->AddLine(ImVec2(center.x - sx, center.y + sy), ImVec2(center.x + sx, center.y - sy), col, stroke);
    }
}

bool UI_EyeToggleButton(const std::string& id, bool active) {
    ImVec2 btnSize(24.0f, 20.0f);
    ImVec2 pMin = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id.c_str(), btnSize);
    bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 pMax(pMin.x + btnSize.x, pMin.y + btnSize.y);
    ImVec4 bgCol = active
        ? (hovered ? ImVec4(0.14f, 0.42f, 0.28f, 0.90f) : ImVec4(0.10f, 0.30f, 0.20f, 0.80f))
        : (hovered ? ImVec4(0.24f, 0.28f, 0.36f, 0.85f) : ImVec4(0.14f, 0.17f, 0.23f, 0.65f));
    dl->AddRectFilled(pMin, pMax, ImGui::ColorConvertFloat4ToU32(bgCol), 4.0f);

    ImVec2 center(pMin.x + btnSize.x * 0.5f, pMin.y + btnSize.y * 0.5f);
    DrawEyeVector(dl, center, 15.0f, active, hovered);

    if (hovered) {
        ImGui::SetTooltip(active ? "Ghost ON (click to hide)" : "Ghost OFF (click to race against)");
    }
    return clicked;
}

bool CanInteractWithHudControl() {
    if (op::Overlay::Instance().IsHudEditMode()) return false;
    if (UI_IsOverlayShown() && ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) return false;
    return true;
}

void DrawHudTooltip(const ImVec2& mouse, const char* text) {
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    if (!fg || !text || !text[0]) return;
    ImVec2 sz = ImGui::CalcTextSize(text);
    ImVec2 pMin(mouse.x + 14.0f, mouse.y - sz.y - 10.0f);
    if (pMin.y < 6.0f) pMin.y = mouse.y + 18.0f;
    ImVec2 pMax(pMin.x + sz.x + 14.0f, pMin.y + sz.y + 8.0f);
    fg->AddRectFilled(pMin, pMax, IM_COL32(14, 16, 21, 242), 5.0f);
    fg->AddRect(pMin, pMax, IM_COL32(255, 255, 255, 38), 5.0f, 0, 1.0f);
    fg->AddText(ImVec2(pMin.x + 7.0f, pMin.y + 4.0f), IM_COL32(238, 243, 250, 255), text);
}

bool UI_HudEyeButton(const std::string& id, const Vec2& center, float size, bool active) {
    (void)id;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return false;

    bool canInteract = CanInteractWithHudControl();

    float halfW = (size * 0.95f > 12.5f) ? (size * 0.95f) : 12.5f;
    float halfH = (size * 0.75f > 9.5f) ? (size * 0.75f) : 9.5f;
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool hovered = canInteract &&
        mouse.x >= (center.x - halfW) && mouse.x <= (center.x + halfW) &&
        mouse.y >= (center.y - halfH) && mouse.y <= (center.y + halfH);

    if (hovered) {
        op::Overlay::Instance().SetHudInteractiveHovered(true);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImVec4 hlCol = active
            ? ImVec4(0.14f, 0.42f, 0.28f, 0.85f)
            : ImVec4(0.25f, 0.34f, 0.46f, 0.78f);
        dl->AddRectFilled(
            ImVec2(center.x - halfW, center.y - halfH),
            ImVec2(center.x + halfW, center.y + halfH),
            ImGui::ColorConvertFloat4ToU32(hlCol),
            3.5f
        );
        DrawHudTooltip(mouse, active ? "Ghost ON (click to turn off)" : "Ghost OFF (click to enable)");
    }

    DrawEyeVector(dl, ImVec2(center.x, center.y), size, active, hovered);

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        return true;
    }
    return false;
}

bool UI_HudButton(const std::string& id, const Vec2& pos, const Vec2& size, const std::string& label) {
    (void)id;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return false;

    bool canInteract = CanInteractWithHudControl();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool hovered = canInteract &&
        mouse.x >= pos.x && mouse.x <= (pos.x + size.x) &&
        mouse.y >= pos.y && mouse.y <= (pos.y + size.y);

    if (hovered) {
        op::Overlay::Instance().SetHudInteractiveHovered(true);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    ImVec4 bg = hovered ? ImVec4(0.24f, 0.48f, 0.88f, 0.92f) : ImVec4(0.14f, 0.17f, 0.23f, 0.86f);
    ImVec4 bd = hovered ? ImVec4(0.42f, 0.68f, 1.00f, 0.90f) : ImVec4(1.00f, 1.00f, 1.00f, 0.14f);
    dl->AddRectFilled(ImVec2(pos.x, pos.y), ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(bg), 4.5f);
    dl->AddRect(ImVec2(pos.x, pos.y), ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(bd), 4.5f, 0, 1.0f);

    ImVec2 txtSz = ImGui::CalcTextSize(label.c_str());
    float tx = static_cast<float>(static_cast<int>(pos.x + (size.x - txtSz.x) * 0.5f));
    float ty = static_cast<float>(static_cast<int>(pos.y + (size.y - txtSz.y) * 0.5f));
    dl->AddText(ImVec2(tx, ty), IM_COL32(245, 248, 255, 255), label.c_str());

    return hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

bool UI_HudButtonColored(
    const std::string& id,
    const Vec2& pos,
    const Vec2& size,
    const std::string& label,
    const Vec4& bgCol,
    const Vec4& borderCol,
    bool enabled
) {
    (void)id;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return false;

    bool canInteract = enabled && CanInteractWithHudControl();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool hovered = canInteract &&
        mouse.x >= pos.x && mouse.x <= (pos.x + size.x) &&
        mouse.y >= pos.y && mouse.y <= (pos.y + size.y);

    if (hovered) {
        op::Overlay::Instance().SetHudInteractiveHovered(true);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    ImVec4 bg(bgCol.x, bgCol.y, bgCol.z, bgCol.w);
    ImVec4 bd(borderCol.x, borderCol.y, borderCol.z, borderCol.w);
    if (!enabled) {
        bg = ImVec4(0.14f, 0.16f, 0.20f, 0.55f);
        bd = ImVec4(0.28f, 0.32f, 0.38f, 0.45f);
    } else if (hovered) {
        bg.x = (bg.x + 0.14f < 1.0f) ? (bg.x + 0.14f) : 1.0f;
        bg.y = (bg.y + 0.14f < 1.0f) ? (bg.y + 0.14f) : 1.0f;
        bg.z = (bg.z + 0.14f < 1.0f) ? (bg.z + 0.14f) : 1.0f;
        bg.w = (bg.w + 0.12f < 1.0f) ? (bg.w + 0.12f) : 1.0f;
    }

    dl->AddRectFilled(ImVec2(pos.x, pos.y), ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(bg), 4.5f);
    dl->AddRect(ImVec2(pos.x, pos.y), ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(bd), 4.5f, 0, 1.0f);

    ImVec2 txtSz = ImGui::CalcTextSize(label.c_str());
    float tx = static_cast<float>(static_cast<int>(pos.x + (size.x - txtSz.x) * 0.5f));
    float ty = static_cast<float>(static_cast<int>(pos.y + (size.y - txtSz.y) * 0.5f));
    ImU32 txtCol = enabled ? IM_COL32(245, 248, 255, 255) : IM_COL32(130, 140, 155, 190);
    dl->AddText(ImVec2(tx, ty), txtCol, label.c_str());

    return hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

void UI_HudCaptureMouseRect(const Vec2& pos, const Vec2& size) {
    if (!CanInteractWithHudControl()) return;
    ImVec2 mouse = ImGui::GetIO().MousePos;
    if (mouse.x >= pos.x && mouse.x <= (pos.x + size.x) &&
        mouse.y >= pos.y && mouse.y <= (pos.y + size.y)) {
        op::Overlay::Instance().SetHudInteractiveHovered(true);
    }
}

bool UI_HudScrubber(
    const std::string& id,
    const Vec2& pos,
    const Vec2& size,
    float& value,
    float minVal,
    float maxVal
) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl || size.x <= 4.0f || size.y <= 2.0f) return false;

    static std::string g_activeScrubberId;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        g_activeScrubberId.clear();
    }

    float range = (maxVal > minVal) ? (maxVal - minVal) : 1.0f;
    float norm = (value - minVal) / range;
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;

    bool canInteract = CanInteractWithHudControl();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool hovered = canInteract &&
        mouse.x >= (pos.x - 6.0f) && mouse.x <= (pos.x + size.x + 6.0f) &&
        mouse.y >= (pos.y - 7.0f) && mouse.y <= (pos.y + size.y + 7.0f);

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        g_activeScrubberId = id;
    }

    bool dragging = canInteract && (g_activeScrubberId == id) && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    bool changed = false;

    if (hovered || dragging) {
        op::Overlay::Instance().SetHudInteractiveHovered(true);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    if (dragging) {
        float t = (mouse.x - pos.x) / size.x;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        float newVal = minVal + t * range;
        if (newVal != value) {
            value = newVal;
            norm = t;
            changed = true;
        }
    }

    float rounding = size.y * 0.5f;
    ImVec2 trackMin(pos.x, pos.y);
    ImVec2 trackMax(pos.x + size.x, pos.y + size.y);
    dl->AddRectFilled(trackMin, trackMax, IM_COL32(22, 26, 35, 225), rounding);
    dl->AddRect(trackMin, trackMax, IM_COL32(255, 255, 255, 32), rounding, 0, 1.0f);

    float fillW = size.x * norm;
    if (fillW > 1.0f) {
        ImVec2 fillMax(pos.x + fillW, pos.y + size.y);
        dl->AddRectFilled(trackMin, fillMax, IM_COL32(236, 30, 116, 235), rounding);
    }

    if (hovered && !dragging) {
        float ht = (mouse.x - pos.x) / size.x;
        if (ht < 0.0f) ht = 0.0f;
        if (ht > 1.0f) ht = 1.0f;
        float hx = pos.x + ht * size.x;
        dl->AddLine(ImVec2(hx, pos.y - 2.0f), ImVec2(hx, pos.y + size.y + 2.0f), IM_COL32(220, 235, 255, 175), 1.5f);

        int hoverMs = static_cast<int>(minVal + ht * range + 0.5f);
        if (hoverMs < 0) hoverMs = 0;
        int mins = hoverMs / 60000;
        int secs = (hoverMs % 60000) / 1000;
        int cs = (hoverMs % 1000) / 10;
        char tip[32];
        snprintf(tip, sizeof(tip), "%d:%02d.%02d", mins, secs, cs);
        DrawHudTooltip(ImVec2(hx - 24.0f, pos.y - 6.0f), tip);
    }

    float knobX = pos.x + fillW;
    float knobY = pos.y + size.y * 0.5f;
    float knobR = (hovered || dragging) ? (size.y * 0.72f + 2.0f) : (size.y * 0.62f + 1.0f);
    dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, IM_COL32(246, 248, 255, 255), 16);
    dl->AddCircle(ImVec2(knobX, knobY), knobR, IM_COL32(236, 30, 116, 255), 16, 1.5f);

    return changed;
}

} // namespace

namespace op::script {

void RegisterUIBindings(asIScriptEngine* engine) {
    engine->SetDefaultNamespace("UI");

    engine->RegisterEnum("WindowFlags");
    engine->RegisterEnumValue("WindowFlags", "None", ImGuiWindowFlags_None);
    engine->RegisterEnumValue("WindowFlags", "NoTitleBar", ImGuiWindowFlags_NoTitleBar);
    engine->RegisterEnumValue("WindowFlags", "NoResize", ImGuiWindowFlags_NoResize);
    engine->RegisterEnumValue("WindowFlags", "NoMove", ImGuiWindowFlags_NoMove);
    engine->RegisterEnumValue("WindowFlags", "NoScrollbar", ImGuiWindowFlags_NoScrollbar);
    engine->RegisterEnumValue("WindowFlags", "NoCollapse", ImGuiWindowFlags_NoCollapse);
    engine->RegisterEnumValue("WindowFlags", "AlwaysAutoResize", ImGuiWindowFlags_AlwaysAutoResize);
    engine->RegisterEnumValue("WindowFlags", "NoBackground", ImGuiWindowFlags_NoBackground);
    engine->RegisterEnumValue("WindowFlags", "NoInputs", ImGuiWindowFlags_NoInputs);

    engine->RegisterGlobalFunction("bool IsOverlayShown()", asFUNCTION(UI_IsOverlayShown), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsHudEditMode()", asFUNCTION(UI_IsHudEditMode), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetHudEditMode(bool)", asFUNCTION(UI_SetHudEditMode), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec2 HudWidget(const string &in, const vec2 &in, const vec2 &in)", asFUNCTION(UI_HudWidget), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetHudPos(const string &in, const vec2 &in)", asFUNCTION(UI_SetHudPos), asCALL_CDECL);
    engine->RegisterGlobalFunction("void ResetHudPos(const string &in)", asFUNCTION(UI_ResetHudPos), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool Begin(const string &in, int = 0)", asFUNCTION(UI_Begin), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool Begin(const string &in, bool &inout, int = 0)", asFUNCTION(UI_BeginOpen), asCALL_CDECL);
    engine->RegisterGlobalFunction("void End()", asFUNCTION(UI_End), asCALL_CDECL);

    engine->RegisterGlobalFunction("void SetNextWindowSize(const vec2 &in)", asFUNCTION(UI_SetNextWindowSize), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetNextWindowPos(const vec2 &in)", asFUNCTION(UI_SetNextWindowPos), asCALL_CDECL);

    engine->RegisterGlobalFunction("void Text(const string &in)", asFUNCTION(UI_Text), asCALL_CDECL);
    engine->RegisterGlobalFunction("void TextColored(const vec4 &in, const string &in)", asFUNCTION(UI_TextColored), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool Button(const string &in)", asFUNCTION(UI_Button), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool Checkbox(const string &in, bool)", asFUNCTION(UI_Checkbox), asCALL_CDECL);
    engine->RegisterGlobalFunction("float SliderFloat(const string &in, float, float, float)", asFUNCTION(UI_SliderFloat), asCALL_CDECL);
    engine->RegisterGlobalFunction("int SliderInt(const string &in, int, int, int)", asFUNCTION(UI_SliderInt), asCALL_CDECL);

    engine->RegisterGlobalFunction("void Separator()", asFUNCTION(UI_Separator), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SameLine()", asFUNCTION(UI_SameLine), asCALL_CDECL);
    engine->RegisterGlobalFunction("void Spacing()", asFUNCTION(UI_Spacing), asCALL_CDECL);
    engine->RegisterGlobalFunction("void Dummy(const vec2 &in)", asFUNCTION(UI_Dummy), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetNextItemWidth(float)", asFUNCTION(UI_SetNextItemWidth), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool CollapsingHeader(const string &in)", asFUNCTION(UI_CollapsingHeader), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool Selectable(const string &in, bool = false)", asFUNCTION(UI_Selectable), asCALL_CDECL);
    engine->RegisterGlobalFunction("void BeginChild(const string &in, const vec2 &in, bool = false)", asFUNCTION(UI_BeginChild), asCALL_CDECL);
    engine->RegisterGlobalFunction("void EndChild()", asFUNCTION(UI_EndChild), asCALL_CDECL);
    engine->RegisterGlobalFunction("string InputText(const string &in, const string &in)", asFUNCTION(UI_InputText), asCALL_CDECL);
    engine->RegisterGlobalFunction("int Combo(const string &in, int, const string &in)", asFUNCTION(UI_Combo), asCALL_CDECL);

    engine->RegisterGlobalFunction("bool MenuItem(const string &in, const string &in = \"\", bool = false)", asFUNCTION(UI_MenuItem), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool BeginMenu(const string &in)", asFUNCTION(UI_BeginMenu), asCALL_CDECL);
    engine->RegisterGlobalFunction("void EndMenu()", asFUNCTION(UI_EndMenu), asCALL_CDECL);

    engine->RegisterGlobalFunction("void DrawRectFilled(const vec2 &in, const vec2 &in, const vec4 &in, float = 0.0f)", asFUNCTION(UI_DrawRectFilled), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawRectFilledMultiColor(const vec2 &in, const vec2 &in, const vec4 &in, const vec4 &in, const vec4 &in, const vec4 &in)", asFUNCTION(UI_DrawRectFilledMultiColor), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawCard(const vec2 &in, const vec2 &in, float = 0.80f, float = 8.0f)", asFUNCTION(UI_DrawCardSimple), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawCard(const vec2 &in, const vec2 &in, float, float, const vec4 &in)", asFUNCTION(UI_DrawCard), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawRect(const vec2 &in, const vec2 &in, const vec4 &in, float = 0.0f, float = 1.0f)", asFUNCTION(UI_DrawRect), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawLine(const vec2 &in, const vec2 &in, const vec4 &in, float = 1.0f)", asFUNCTION(UI_DrawLine), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawCircleFilled(const vec2 &in, float, const vec4 &in)", asFUNCTION(UI_DrawCircleFilled), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawCircle(const vec2 &in, float, const vec4 &in, float = 1.0f)", asFUNCTION(UI_DrawCircle), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawTriangleFilled(const vec2 &in, const vec2 &in, const vec2 &in, const vec4 &in)", asFUNCTION(UI_DrawTriangleFilled), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawText(const vec2 &in, const string &in, const vec4 &in)", asFUNCTION(UI_DrawText), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawTextEx(const vec2 &in, const string &in, const vec4 &in, float)", asFUNCTION(UI_DrawTextEx), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawTextBold(const vec2 &in, const string &in, const vec4 &in, float = 0.0f)", asFUNCTION(UI_DrawTextBold), asCALL_CDECL);
    engine->RegisterGlobalFunction("void DrawTextShadow(const vec2 &in, const string &in, const vec4 &in, float = 0.0f, bool = false)", asFUNCTION(UI_DrawTextShadow), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec2 MeasureText(const string &in)", asFUNCTION(UI_MeasureText), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec2 MeasureTextEx(const string &in, float)", asFUNCTION(UI_MeasureTextEx), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec2 MeasureTextBold(const string &in, float = 0.0f)", asFUNCTION(UI_MeasureTextBold), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool EyeToggleButton(const string &in, bool)", asFUNCTION(UI_EyeToggleButton), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool HudEyeButton(const string &in, const vec2 &in, float, bool)", asFUNCTION(UI_HudEyeButton), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool HudButton(const string &in, const vec2 &in, const vec2 &in, const string &in)", asFUNCTION(UI_HudButton), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool HudButtonColored(const string &in, const vec2 &in, const vec2 &in, const string &in, const vec4 &in, const vec4 &in, bool = true)", asFUNCTION(UI_HudButtonColored), asCALL_CDECL);
    engine->RegisterGlobalFunction("void HudCaptureMouseRect(const vec2 &in, const vec2 &in)", asFUNCTION(UI_HudCaptureMouseRect), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool HudScrubber(const string &in, const vec2 &in, const vec2 &in, float &inout, float, float)", asFUNCTION(UI_HudScrubber), asCALL_CDECL);

    engine->SetDefaultNamespace("");
}

} // namespace op::script
