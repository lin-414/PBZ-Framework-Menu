#include "widgets.h"
#include "theme.h"

// imgui internals: MarkItemEdited() (IsItemDeactivatedAfterEdit semantics for a
// hand-drawn drag) and NextItemData (SetNextItemWidth support without changing
// the default full-width behavior of framework pages).
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>

namespace pbzfm { namespace widgets {

namespace {

// Same derivation as menu.cpp's UiScaleNow(): the effective zoom the style was
// rebuilt with, independent of the user's base font size.
float FontScale() {
    const ImGuiStyle& st = ImGui::GetStyle();
    return st.FontSizeBase > 0.0f ? ImGui::GetFontSize() / st.FontSizeBase : 1.0f;
}

// Exponential per-widget animation state for the switch knob. Bounded by the
// number of live switches; entries for vanished items just stop updating.
float& SwitchAnim(ImGuiID id) {
    static std::map<ImGuiID, float> s_anim;
    return s_anim[id];
}

ImU32 Col(ImGuiCol idx, float alphaMul = 1.0f) {
    ImVec4 c = ImGui::GetStyleColorVec4(idx);
    c.w *= alphaMul;
    return ImGui::GetColorU32(c);
}

// Stock ImGui renders a label only up to ImStrFindRenderedTextEnd(): the
// "##id" suffix is an invisible id ("Label##id" shows "Label", "##id" shows
// nothing). Mods pass hidden labels to pair a pill switch with a labeled
// slider, and the widgets below draw text themselves, so they apply the same
// display rule to stay API-compatible with the stock widgets.
const char* LabelEnd(const char* label) {
    return ImGui::FindRenderedTextEnd(label ? label : "");
}

// Text inside a custom-drawn frame. DrawList AddText keeps the ImGui item
// list clean: the InvisibleButton below stays the slider's "last item", which
// is what the schema rect recording reports.
void TextInRect(ImDrawList* dl, const char* text, const ImVec2& pos,
                const ImVec2& clipMin, const ImVec2& clipMax, ImU32 col,
                const char* text_end = nullptr) {
    dl->PushClipRect(clipMin, clipMax, true);
    dl->AddText(pos, col, text, text_end);
    dl->PopClipRect();
}

// Shared slider body: InvisibleButton + track/fill/grab/text, plus the stock
// slider's Ctrl+click in-place text field. `isFloat` selects the value type;
// `fmt` formats the float value text; `flags` carries ImGuiSliderFlags bits
// (Logarithmic remaps the value scale, NoInput disables the text field; the
// other bits are accepted and ignored - typed values are always clamped to
// [mn, mx]). Width honors a caller's ImGui::SetNextItemWidth; the window
// default (DC.ItemWidth, not "explicit") keeps the stock full-width row.
bool SliderScalarImpl(const char* label, bool isFloat, float* fv, int* iv,
                      float mn, float mx, const char* fmt, int flags) {
    const bool hasCallerWidth =
        (ImGui::GetCurrentContext()->NextItemData.HasFlags & ImGuiNextItemDataFlags_HasWidth) != 0;
    const float availW = hasCallerWidth ? ImGui::CalcItemWidth()
                                        : ImGui::GetContentRegionAvail().x;
    ImGui::PushID(label ? label : "##slider");
    const float h = ImGui::GetFrameHeight();
    const float scale = FontScale();
    const float grabW = std::max(12.0f * scale, h * 0.38f);
    const float grabHalf = grabW * 0.5f;
    const float trackW = std::max(grabW + 4.0f * scale, availW);
    const float rounding = 4.0f * scale;
    const float span = mx - mn;

    const float vBefore = isFloat ? *fv : (float)*iv;
    bool changed = false;

    // Logarithmic scale: mouse/keyboard travel is linear in position, the value
    // follows mn * (mx/mn)^t (stock slider semantics; needs positive bounds).
    const bool logScale =
        (flags & ImGuiSliderFlags_Logarithmic) != 0 && isFloat && mn > 0.0f && mx > mn;
    const float logSpan = logScale ? std::log(mx / mn) : 0.0f;
    auto posT = [&](float v) {
        return logScale ? std::clamp(std::log(v / mn) / logSpan, 0.0f, 1.0f)
                        : (span > 0.0f ? std::clamp((v - mn) / span, 0.0f, 1.0f) : 0.0f);
    };
    auto posV = [&](float t) {
        return logScale ? mn * std::exp(std::clamp(t, 0.0f, 1.0f) * logSpan)
                        : mn + std::clamp(t, 0.0f, 1.0f) * span;
    };

    const ImGuiID id = ImGui::GetID("##track");
    const ImVec2 trackPos = ImGui::GetCursorScreenPos();
    const ImVec2 trackSize = ImGui::CalcItemSize(ImVec2(trackW, h), 0.0f, 0.0f);
    const ImRect trackBB(trackPos, ImVec2(trackPos.x + trackSize.x, trackPos.y + trackSize.y));
    const bool tempInputAllowed = (flags & ImGuiSliderFlags_NoInput) == 0;
    ImGuiContext& g = *ImGui::GetCurrentContext();

    // Ctrl+click turns the track into a text field, exactly like a stock slider,
    // but two details differ because this track is a hand-drawn item:
    //  - the Ctrl+click hit test is geometric and runs *before* the track is
    //    submitted, so a Ctrl+click can skip the track's ButtonBehavior: the text
    //    field shares this item's id, and ButtonBehavior would clear that ActiveId
    //    on the mouse-release frame (measured: ActiveId 0 while TempInputId == id),
    //    closing the field one frame after it opened (and a second ItemHoverable()
    //    here would trip ImGui's duplicate-id detector - see the note at ItemAdd);
    //  - while the field is up the row gets its single ItemSize() from the field's
    //    InputTextEx (MergedItem) - adding the track's own would advance the layout
    //    twice and push every row below down while the field is open.
    // ItemAdd() is still required every frame: it is what marks the item id alive,
    // otherwise NewFrame() clears the ActiveId the field is using (imgui.cpp:5405).
    // The label handed to TempInputScalar must also rebuild this id: InputTextEx
    // derives its id from that string, so it is "##track" (PushID scope still
    // active), not `label`.
    ImGui::ItemAdd(trackBB, id, nullptr,
                   tempInputAllowed ? ImGuiItemFlags_Inputable : ImGuiItemFlags_None);

    // Hover must be resolved EXACTLY ONCE per frame. ButtonBehavior() below calls
    // ItemHoverable() itself, and a second ItemHoverable() for the same id makes
    // ImGui's duplicate-id detector fire ("2 visible items with conflicting ID":
    // imgui.cpp:4754 counts ItemHoverable() calls matching last frame's hovered id,
    // imgui.cpp:5386 raises the warning once that count exceeds 1). So the Ctrl+click
    // test below is a plain geometric hit test, and ButtonBehavior() alone owns
    // hover/active.
    bool tempInputActive = tempInputAllowed && ImGui::TempInputIsActive(id);
    if (!tempInputActive && tempInputAllowed) {
        const bool over = g.HoveredWindow == ImGui::GetCurrentWindow() &&
                          ImGui::IsMouseHoveringRect(trackBB.Min, trackBB.Max);
        const bool clicked = over && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const bool navInput = g.NavActivateId == id &&
                              (g.NavActivateFlags & ImGuiActivateFlags_PreferInput) != 0;
        tempInputActive = (clicked && g.IO.KeyCtrl) || navInput;
        // Taking this click into the text field: claim the mouse button like stock
        // does, and skip ButtonBehavior() so it cannot clear the ActiveId we share
        // with the field (see the comment block above ItemAdd()).
        if (clicked && g.IO.KeyCtrl) ImGui::SetKeyOwner(ImGuiKey_MouseLeft, id);
    }

    bool hovered = false, active = false;
    if (!tempInputActive) {
        ImGui::ItemSize(trackSize);
        ImGui::ButtonBehavior(trackBB, id, &hovered, &active);
    }
    const ImVec2 a = trackBB.Min;
    const ImVec2 b = trackBB.Max;
    const float knobX = a.x + grabHalf + posT(isFloat ? *fv : (float)*iv) * (trackW - grabW);
    if (tempInputActive) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
        // Unlike stock (unclamped unless ImGuiSliderFlags_AlwaysClamp), typed
        // values are always clamped to [mn, mx]: a framework slider must never
        // hand the game an out-of-range value, and schema.cpp re-clamps on load,
        // so a saved out-of-range value would silently snap back after a restart.
        bool edited = false;
        if (isFloat) {
            edited = ImGui::TempInputScalar(ImRect(a, b), id, "##track", ImGuiDataType_Float,
                                            fv, fmt ? fmt : "%.3f", &mn, &mx);
        } else {
            const int mnI = (int)mn, mxI = (int)mx;
            edited = ImGui::TempInputScalar(ImRect(a, b), id, "##track", ImGuiDataType_S32,
                                            iv, "%d", &mnI, &mxI);
        }
        ImGui::PopID();
        return edited || (isFloat ? *fv : (float)*iv) != vBefore;
    }

    // Mouse drag: position -> value, like the stock slider's grab handling.
    if (active && !ImGui::GetIO().KeyCtrl && span > 0.0f) {
        const float t = std::clamp((ImGui::GetIO().MousePos.x - a.x - grabHalf) /
                                       std::max(1.0f, trackW - grabW), 0.0f, 1.0f);
        const float raw = posV(t);
        const float vNew = isFloat ? raw : (float)(int)std::lround(raw);
        if (isFloat ? (vNew != *fv) : ((int)vNew != *iv)) {
            if (isFloat) *fv = vNew;
            else         *iv = (int)vNew;
            changed = true;
        }
    }
    // Keyboard nav: arrows nudge the value while the slider is active.
    if (active && span > 0.0f &&
        (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true) ||
         ImGui::IsKeyPressed(ImGuiKey_RightArrow, true))) {
        const float dir = ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) ? 1.0f : -1.0f;
        const float cur = isFloat ? *fv : (float)*iv;
        const float v2 = std::clamp(posV(posT(cur) + dir * 0.02f), mn, mx);
        if (isFloat) *fv = v2;
        else         *iv = (int)std::lround(v2);
        changed = true;
    }
    // Same editing marker a stock slider sets, so a host/mod commit on
    // IsItemDeactivatedAfterEdit() fires on release exactly like stock widgets.
    // The Ctrl+click text field returns above before reaching this: the stock
    // TempInput* helpers own the item id there and mark the edit themselves, so
    // IsItemDeactivatedAfterEdit() also fires when the field closes.
    if (changed && active) ImGui::MarkItemEdited(id);

    // ---- draw: track, fill, grab, label, value ----
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, Col(ImGuiCol_FrameBg), rounding);
    dl->AddRect(a, b, Col(ImGuiCol_Border, hovered && !active ? 0.9f : 0.55f), rounding);
    const float knobNow = a.x + grabHalf + posT(isFloat ? *fv : (float)*iv) * (trackW - grabW);
    if (knobNow - a.x > grabHalf * 0.5f) {
        dl->PushClipRect(a, b, true);
        dl->AddRectFilled(ImVec2(a.x + 1.0f * scale, a.y + 1.0f * scale),
                          ImVec2(knobNow, b.y - 1.0f * scale),
                          Col(ImGuiCol_ButtonActive, 0.45f), rounding);
        dl->PopClipRect();
    }
    const float grabH = h - 6.0f * scale;
    const ImVec2 gc(knobNow, (a.y + b.y) * 0.5f);
    dl->AddRectFilled(ImVec2(gc.x - grabHalf, gc.y - grabH * 0.5f),
                      ImVec2(gc.x + grabHalf, gc.y + grabH * 0.5f),
                      Col(active ? ImGuiCol_SliderGrabActive : ImGuiCol_SliderGrab), grabW * 0.5f);
    dl->AddRect(ImVec2(gc.x - grabHalf, gc.y - grabH * 0.5f),
                ImVec2(gc.x + grabHalf, gc.y + grabH * 0.5f),
                Col(ImGuiCol_Border, 0.7f), grabW * 0.5f);

    char valText[64];
    if (isFloat) snprintf(valText, sizeof(valText), fmt, *fv);
    else         snprintf(valText, sizeof(valText), "%d", *iv);
    const ImVec2 valSz = ImGui::CalcTextSize(valText);
    const float pad = ImGui::GetStyle().FramePadding.x;
    const float textY = a.y + ImGui::GetStyle().FramePadding.y;
    const float labelRight = b.x - pad * 2.0f - valSz.x;
    const ImU32 textCol = Col(ImGuiCol_Text);
    const char* labelEnd = LabelEnd(label);
    if (labelEnd > label) {
        TextInRect(dl, label, ImVec2(a.x + pad, textY), ImVec2(a.x + pad, a.y),
                   ImVec2(std::max(a.x + pad, labelRight - 8.0f * scale), b.y), textCol, labelEnd);
    }
    TextInRect(dl, valText, ImVec2(b.x - pad - valSz.x, textY), a, b, textCol);

    ImGui::PopID();
    const float vAfter = isFloat ? *fv : (float)*iv;
    return changed || vAfter != vBefore;
}

} // namespace

bool Switch(const char* label, bool* v, float dt) {
    const float h = ImGui::GetFrameHeight();
    const float scale = FontScale();
    const float w = h * 1.75f;
    const float knobD = h - 7.0f * scale;

    ImGui::BeginGroup();
    ImGui::PushID(label ? label : "##switch");
    bool clicked = ImGui::InvisibleButton("##sw", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();

    // Draw the pill over the InvisibleButton rect; the knob eases toward its
    // target every frame (exponential, so any dt stays smooth).
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    const float target = *v ? 1.0f : 0.0f;
    float& t = SwitchAnim(ImGui::GetID("##sw"));
    // dt <= 0 (mod API has no frame time) snaps instead of animating.
    if (dt > 0.0f) t += (target - t) * std::clamp(dt * 14.0f, 0.0f, 1.0f);
    else           t = target;
    if (std::fabs(target - t) < 0.002f) t = target;

    // ON reads as lit: gold track + gold rim, brighter under hover (the Plot*
    // columns double as the framework's lit accent - no plot widgets exist in
    // this UI, so the pair is free, and theme JSONs can still retint it).
    // OFF keeps the quiet frame look.
    const ImGuiCol trackOn  = hovered ? ImGuiCol_PlotLinesHovered : ImGuiCol_PlotLines;
    const ImGuiCol trackOff = hovered ? ImGuiCol_FrameBgHovered   : ImGuiCol_FrameBg;
    dl->AddRectFilled(a, b, Col(*v ? trackOn : trackOff), h * 0.5f);
    dl->AddRect(a, b, *v ? Col(trackOn, hovered ? 0.9f : 0.55f)
                         : Col(ImGuiCol_Border, hovered ? 0.9f : 0.55f), h * 0.5f);
    const float pad = (h - knobD) * 0.5f;
    const float knobX = a.x + pad + t * (w - pad * 2.0f - knobD);
    dl->AddCircleFilled(ImVec2(knobX + knobD * 0.5f, (a.y + b.y) * 0.5f), knobD * 0.5f,
                        Col(ImGuiCol_Text));

    // Hidden label ("##id") -> no text item at all, like a stock checkbox.
    const char* labelEnd = LabelEnd(label);
    const bool hasText = labelEnd > label;
    if (hasText) {
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextUnformatted(label, labelEnd);
    }
    ImGui::PopID();
    ImGui::EndGroup();
    // Clicking the label toggles too (stock Checkbox behavior); the !clicked
    // guard keeps a click on the pill itself from toggling twice.
    if (hasText && !clicked && ImGui::IsItemHovered() &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        clicked = true;
    }
    if (clicked) *v = !*v;
    return clicked;
}

bool SliderFloat(const char* label, float* v, float mn, float mx,
                 const char* fmt, float dt) {
    (void)dt;
    return SliderScalarImpl(label, true, v, nullptr, mn, mx, fmt ? fmt : "%.3f", 0);
}

bool SliderInt(const char* label, int* v, int mn, int mx, float dt) {
    (void)dt;
    return SliderScalarImpl(label, false, nullptr, v, (float)mn, (float)mx, "%d", 0);
}

bool SliderFloatEx(const char* label, float* v, float mn, float mx,
                   const char* fmt, int flags, float dt) {
    (void)dt;
    return SliderScalarImpl(label, true, v, nullptr, mn, mx, fmt ? fmt : "%.3f", flags);
}

void GroupHeader(const char* label) {
    const float scale = FontScale();
    const float lineH = ImGui::GetTextLineHeight();
    const float sealS = 5.0f * scale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 cursorBack = p;   // the row keeps the original left edge
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowRight = ImGui::GetWindowContentRegionMax().x + ImGui::GetWindowPos().x;

    const float sy = p.y + (lineH - sealS) * 0.5f;
    dl->AddRectFilled(ImVec2(p.x, sy), ImVec2(p.x + sealS, sy + sealS),
                      ImGui::GetColorU32(theme::kCinnabar));

    ImGui::SetCursorScreenPos(ImVec2(p.x + sealS + 6.0f * scale, p.y));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kGoldBright);
    ImGui::TextUnformatted(label ? label : "", LabelEnd(label));
    ImGui::PopStyleColor();

    const float textEnd = ImGui::GetItemRectMax().x;
    const float ly = p.y + lineH * 0.5f;
    if (rowRight > textEnd + 8.0f * scale) {
        dl->AddLine(ImVec2(textEnd + 8.0f * scale, ly), ImVec2(rowRight, ly),
                    ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.45f)), 1.0f);
    }

    // Restore the row's left edge and consume exactly one text line, so the
    // rows after the header are not indented by the seal square.
    ImGui::SetCursorScreenPos(cursorBack);
    ImGui::Dummy(ImVec2(0.0f, lineH));
}

int Combo(const char* label, int current, const char* const items[], int count,
          void (*on_open)()) {
    // Same width rule as the slider: honor an explicit ImGui::SetNextItemWidth
    // (mod rows pairing [combo][button]), default stays full-width.
    const bool hasCallerWidth =
        (ImGui::GetCurrentContext()->NextItemData.HasFlags & ImGuiNextItemDataFlags_HasWidth) != 0;
    const float availW = hasCallerWidth ? ImGui::CalcItemWidth()
                                        : ImGui::GetContentRegionAvail().x;
    ImGui::PushID(label ? label : "##combo");
    const float h = ImGui::GetFrameHeight();
    const float scale = FontScale();
    const float trackW = std::max(h * 1.5f, availW);
    const float rounding = 4.0f * scale;
    const char* valueText = (current >= 0 && current < count && items) ? items[current] : "";

    ImGui::InvisibleButton("##track", ImVec2(trackW, h));
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        if (on_open) on_open();
        ImGui::OpenPopup("##options");
    }

    // ---- frame: label + value + gold caret ----
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    const bool openNow = ImGui::IsPopupOpen("##options");
    dl->AddRectFilled(a, b, Col(openNow ? ImGuiCol_FrameBgActive
                                        : hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg),
                      rounding);
    dl->AddRect(a, b, Col(ImGuiCol_Border, hovered ? 0.9f : 0.55f), rounding);
    const float pad = ImGui::GetStyle().FramePadding.x;
    const float textY = a.y + ImGui::GetStyle().FramePadding.y;
    const ImU32 textCol = Col(ImGuiCol_Text);
    // Caret: a drawn triangle, not the FontAwesome glyph. Mods push their own
    // page font (which does not merge fa-solid-900.ttf), and a glyph taken
    // from THAT font silently renders as '?' inside api_.Combo - the sidebar
    // caret is drawn the same way for the same reason.
    const float caretW = ImGui::GetTextLineHeight() * 0.56f;
    const float valueRight = b.x - pad * 2.0f - caretW;
    const ImVec2 valSz = ImGui::CalcTextSize(valueText);
    const char* labelEnd = LabelEnd(label);
    if (labelEnd > label) {
        TextInRect(dl, label, ImVec2(a.x + pad, textY), ImVec2(a.x + pad, a.y),
                   ImVec2(std::max(a.x + pad, valueRight - 8.0f * scale - valSz.x), b.y), textCol,
                   labelEnd);
    }
    if (valueText[0]) {
        TextInRect(dl, valueText, ImVec2(valueRight - valSz.x, textY), a, b, textCol);
    }
    const float mx = ImGui::GetIO().MousePos.x, my = ImGui::GetIO().MousePos.y;
    const bool caretHover = hovered && mx >= valueRight && mx <= b.x - pad && my >= a.y && my <= b.y;
    {
        const float r = ImGui::GetTextLineHeight() * 0.28f;
        const float cx = b.x - pad - caretW * 0.5f;
        const float cy = (a.y + b.y) * 0.5f;
        dl->AddTriangleFilled(ImVec2(cx - r, cy - r * 0.8f), ImVec2(cx + r, cy - r * 0.8f),
                              ImVec2(cx, cy + r * 0.8f),
                              Col(caretHover || openNow ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    }

    // ---- popup list: option cards in the sidebar-card family ----
    int changed = current;
    const float lineH = ImGui::GetFrameHeight();
    const float cardGap = 3.0f * scale;
    const float cardRounding = 4.0f * scale;
    const float popupPad = 5.0f * scale;
    // The window may grow past the combo track so the longest option fits.
    float maxTextW = 0.0f;
    for (int i = 0; i < count; ++i)
        maxTextW = std::max(maxTextW, ImGui::CalcTextSize(items ? items[i] : "").x);
    const float minW = std::max(trackW, maxTextW + popupPad * 2.0f + 13.0f * scale);
    const float listH =
        lineH * (float)count + cardGap * (float)std::max(0, count - 1) + popupPad * 2.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(popupPad, popupPad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, cardGap));
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(minW, 0.0f), ImVec2(FLT_MAX, std::max(lineH * 2.0f, listH)));
    if (ImGui::BeginPopup("##options")) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int i = 0; i < count; ++i) {
            ImGui::PushID(i);
            const bool sel = i == current;
            const ImVec2 oMin = ImGui::GetCursorScreenPos();
            const float oW = ImGui::GetContentRegionAvail().x;
            // InvisibleButton keeps the stock popup semantics (click / nav
            // activate / keyboard focus) while the card family is painted
            // around it, label centered like the sidebar rows.
            const bool pressed = ImGui::InvisibleButton("##opt", ImVec2(oW, lineH));
            if (pressed) {
                changed = i;
                ImGui::CloseCurrentPopup();
            }
            const bool hover = !sel && ImGui::IsItemHovered();
            const ImVec2 oMax(oMin.x + oW, oMin.y + lineH);
            ImU32 fill, line;
            if (sel) {
                fill = ImGui::GetColorU32(theme::WithAlpha(theme::kButtonAct, 0.30f));
                line = ImGui::GetColorU32(theme::WithAlpha(theme::kGold, 0.50f));
            } else if (hover) {
                fill = ImGui::GetColorU32(theme::kFrameHover);
                line = ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.40f));
            } else {
                fill = ImGui::GetColorU32(theme::WithAlpha(theme::kFrame, 0.55f));
                line = ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.22f));
            }
            dl->AddRectFilled(oMin, oMax, fill, cardRounding);
            dl->AddRect(oMin, oMax, line, cardRounding);
            // The sidebar's cinnabar accent bar marks the selected option.
            if (sel) dl->AddRectFilled(oMin, ImVec2(oMin.x + 3.0f * scale, oMax.y),
                                       ImGui::GetColorU32(theme::kCinnabar));
            const char* it = items ? items[i] : "";
            const ImVec2 tsz = ImGui::CalcTextSize(it);
            const ImU32 tcol = sel ? ImGui::GetColorU32(theme::kGoldBright)
                                   : ImGui::GetColorU32(ImGuiCol_Text);
            dl->PushClipRect(oMin, oMax, true);
            dl->AddText(ImVec2(oMin.x + (oW - tsz.x) * 0.5f, oMin.y + (lineH - tsz.y) * 0.5f),
                        tcol, it);
            dl->PopClipRect();
            if (sel) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);

    ImGui::PopID();
    return changed;
}

void ProgressBar(float fraction, float width, const char* overlay) {
    const float h = ImGui::GetFrameHeight();
    const float scale = FontScale();
    const float w = width > 0.0f ? width : ImGui::CalcItemWidth();
    const float rounding = 4.0f * scale;
    fraction = std::clamp(fraction, 0.0f, 1.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 b(a.x + w, a.y + h);
    dl->AddRectFilled(a, b, Col(ImGuiCol_FrameBg), rounding);
    dl->AddRect(a, b, Col(ImGuiCol_Border, 0.55f), rounding);
    if (fraction > 0.0f) {
        const float fw = (w - 2.0f * scale) * fraction;
        if (fw > 2.0f * scale) {
            dl->AddRectFilled(ImVec2(a.x + 1.0f * scale, a.y + 1.0f * scale),
                              ImVec2(a.x + 1.0f * scale + fw, b.y - 1.0f * scale),
                              Col(ImGuiCol_ButtonActive, 0.75f), rounding);
        }
    }
    if (overlay && *overlay) {
        const ImVec2 osz = ImGui::CalcTextSize(overlay);
        const ImVec2 pos(a.x + (w - osz.x) * 0.5f, a.y + (h - osz.y) * 0.5f);
        TextInRect(dl, overlay, pos, a, b, Col(ImGuiCol_Text));
    }
    ImGui::Dummy(ImVec2(w, h));   // LastItemRect == the bar, like the stock widget
}

} } // namespace pbzfm::widgets
