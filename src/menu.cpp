// The menu panel: sidebar section tree -> page content. A section node can
// carry its own page (schema-backed or a custom render callback) and child
// sections (the nested-path API); the tree replaces the old flat sidebar +
// tab-bar pair. Nodes with a single page render as one flat row, so simple
// mods look exactly like before; only real trees grow carets.
#include "menu.h"
#include "overlay.h"
#include "config.h"
#include "i18n.h"
#include "layout.h"
#include "common.h"
#include "paths.h"
#include "registry.h"
#include "schema.h"
#include "theme.h"
#include "input.h"
#include "widgets.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>
#include <memory>

namespace pbzfm {

namespace {

// The framework's own config/i18n, borrowed from pbzfm.cpp through DrawMenu so
// the settings page can render like any client page.
Config* s_cfg = nullptr;
I18n* s_i18n = nullptr;
MenuUi* s_ui = nullptr;
bool s_frameworkRegistered = false;

// The single effective zoom used by every fixed-size widget. theme's
// ApplyUiScale() sets FontScaleMain from the same value, so deriving it back
// from the font keeps menu code independent of whether the scale came from
// the ini slider, a future auto-DPI rule, or a panel-resize zoom.
float UiScaleNow() {
    const ImGuiStyle& st = ImGui::GetStyle();
    return st.FontSizeBase > 0.0f ? ImGui::GetFontSize() / st.FontSizeBase : st.FontScaleMain;
}

// Rightmost pixel a tree row can reach, including indentation, caret and page
// child rows. Measured with the *current* font, so the sidebar can react to a
// language switch, a long mod name, or a UI scale change without hardcoding a
// column width that eventually clips.
float MeasureTreeNodeRight(const Section& node, int depth, I18n& i18n, float uiScale) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float indent = 14.0f * uiScale;
    const bool expandable = !node.children.empty() || node.pages.size() > 1;
    float right = st.WindowPadding.x + depth * indent;
    if (expandable) right += (12.0f + 2.0f) * uiScale;
    right += ImGui::CalcTextSize(i18n.T(node.name.c_str())).x;

    if (node.pages.size() > 1) {
        for (const auto& p : node.pages) {
            const float pageLeft = st.WindowPadding.x + (depth + 1) * indent;
            right = std::max(right, pageLeft + ImGui::CalcTextSize(i18n.T(p.label.c_str())).x);
        }
    }
    for (const auto& child : node.children) {
        right = std::max(right, MeasureTreeNodeRight(*child, depth + 1, i18n, uiScale));
    }
    return right;
}

float ComputeSidebarWidth(const std::vector<std::unique_ptr<Section>>& sections, const Section* skip,
                          I18n& i18n, float uiScale, float availableW) {
    float contentRight = 0.0f;
    for (const auto& node : sections) {
        if (node.get() == skip) continue;
        contentRight = std::max(contentRight, MeasureTreeNodeRight(*node, 0, i18n, uiScale));
    }
    const ImGuiStyle& st = ImGui::GetStyle();
    // contentRight is measured from the child's content origin; add the far
    // padding, a scrollbar and a small safety gap. At 1.0 this is a little
    // wider than the historical 190px when the labels need it, and exactly
    // 190px when they do not.
    const float needed = contentRight + st.WindowPadding.x + st.ScrollbarSize + 4.0f * uiScale;
    const float minW = layout::kSidebarW * uiScale;
    const float maxW = std::max(minW, availableW * 0.60f);
    return std::clamp(needed, minW, maxW);
}

// The panel is a zoomable surface: its initial size and resize limits follow
// the UI scale, and a scale change (the settings slider) scales the current
// panel by the same ratio. Without this the panel stays 660x480 while the
// glyphs grow - the exact combination that clips the sidebar at 4K.
struct PanelState {
    bool initialized = false;
    float scale = 1.0f;
    ImVec2 size = ImVec2(layout::kPanelW, layout::kPanelH);   // logical, unclamped
    ImVec2 pos = ImVec2(layout::kPanelX, layout::kPanelY);    // logical, unclamped
    ImVec2 lastActualSize = ImVec2(0, 0);
    ImVec2 lastActualPos = ImVec2(0, 0);
    ImVec2 lastDisplaySize = ImVec2(0, 0);
    bool lastActualValid = false;
    bool lastDisplayValid = false;
};

// 0.7.0: the panel geometry and the tree selection persist across sessions
// (mirrored into Config every frame, saved with the rest of the ini). File
// scope so the per-frame sync can reach them from DrawMenu; there was only
// ever one instance, so behavior is unchanged.
PanelState g_panel;
std::string g_selPath;                 // escaped registry path of the selected node ("" = none)
int  g_selPage = 0;                    // page index within the selected node
bool g_selSettings = false;            // the corner settings page owns the content
std::set<std::string> g_expanded;      // expanded tree nodes (escaped paths)
bool g_sessionRestored = false;        // [session] restore runs once, on the first frame ever

// First node carrying content, depth-first: used to land somewhere sensible
// when a selection vanishes or on the first frame.
const Section* FirstContentNode(const Section& n, int* pageIdx) {
    if (!n.pages.empty()) {
        *pageIdx = 0;
        return &n;
    }
    for (const auto& c : n.children) {
        if (const Section* hit = FirstContentNode(*c, pageIdx)) return hit;
    }
    return nullptr;
}

struct TreeCtx {
    I18n* i18n;
    std::string* selPath;
    int* selPage;
    bool* selSettings;
    std::set<std::string>* expanded;
    float uiScale = 1.0f;               // fixed indent/caret/selection bar sizes
    int rootIdx = -1;                   // automation rect index for depth-0 rows
    int* visibleRoots = nullptr;
};

// Fallback for a deliberately narrow panel: even the auto-sized sidebar is
// capped, so show the full label on hover instead of leaving the user with a
// permanently truncated row.
void TooltipIfClipped(const char* text, float textLeft) {
    if (!ImGui::IsItemHovered()) return;
    const ImVec2 wp = ImGui::GetWindowPos();
    const float scrollbar = ImGui::GetScrollMaxY() > 0.0f ? ImGui::GetStyle().ScrollbarSize : 0.0f;
    const float right = wp.x + ImGui::GetWindowContentRegionMax().x - scrollbar;
    const float textRight = textLeft + ImGui::CalcTextSize(text).x;
    if (textRight > right) ImGui::SetTooltip("%s", text);
}

// ---- key-capture modal (v0.7.0) --------------------------------------------
// The hook layer is unchanged: arming still flips g_captureMode, the first
// non-modifier key completes the capture, RenderFrame stashes the result in
// MenuUi. What changed is where the result is accepted: a centered modal shows
// the captured key, flags conflicts, and only applies it on 保存.
// BeginCaptureModal itself is declared in menu.h (shared with schema.cpp).

void CancelCapture(MenuUi& ui);
std::string DetectCaptureConflict(Config& cfg, I18n& i18n, const MenuUi& ui);
void ApplyCapture(Config& cfg, I18n& i18n, MenuUi& ui);
void RenderCaptureModal(Config& cfg, I18n& i18n, MenuUi& ui);

void CancelCapture(MenuUi& ui) {
    g_captureMode.store(0, std::memory_order_relaxed);
    g_captureKind.store(CAP_NONE, std::memory_order_relaxed);
    g_capCfg = nullptr;
    g_capItem = nullptr;
    ui.captureWaiting = false;
    ui.captureResult = false;
    ui.captureCfg = nullptr;
    ui.captureItem = nullptr;
}

unsigned ChordModBits(const HotkeyChord& c) {
    return (c.ctrl ? 0x1u : 0u) | (c.shift ? 0x2u : 0u) | (c.alt ? 0x4u : 0u) |
           (c.win ? 0x8u : 0u);
}

// Human-readable list of the bindings the captured key duplicates ("" = none).
std::string DetectCaptureConflict(Config& cfg, I18n& i18n, const MenuUi& ui) {
    std::string out;
    auto add = [&](const std::string& n) {
        if (!out.empty()) out += ",  ";
        out += n;
    };
    const unsigned vk = ui.captureVk & 0xFFu;
    const unsigned mods = ui.captureMods & 0xFu;
    const bool chordKind = ui.captureKind == CAP_SCHEMA_KEYCOMBO ||
                           ui.captureKind == CAP_PASSTHROUGH;
    if (cfg.toggleVk == vk && (!chordKind || mods == 0)) {
        add(std::string(i18n.T("toggle_key")) + " (" + Config::VkName(cfg.toggleVk) + ")");
    }
    for (size_t i = 0; i < cfg.passthroughKeys.size(); ++i) {
        const HotkeyChord& c = cfg.passthroughKeys[i];
        bool hit;
        if (ui.captureKind == CAP_PASSTHROUGH) {
            hit = (int)i != ui.captureSlot && c.vk == vk && ChordModBits(c) == mods;
        } else if (chordKind) {
            hit = c.vk == vk && mods != 0 && ChordModBits(c) == mods;
        } else {
            hit = c.vk == vk;
        }
        if (hit) add(Config::ChordToString(c));
    }
    if ((ui.captureKind == CAP_SCHEMA_KEY || ui.captureKind == CAP_SCHEMA_KEYCOMBO) &&
        ui.captureCfg) {
        ConfigDef* c = (ConfigDef*)ui.captureCfg;
        for (auto& other : c->items) {
            if (&other == ui.captureItem) continue;
            if (other.type != SCH_KEY && other.type != SCH_KEYCOMBO) continue;
            const unsigned ovk = (unsigned)other.ival & 0xFFu;
            const unsigned omods = ((unsigned)other.ival >> 8) & 0xFu;
            const bool hit = ui.captureKind == CAP_SCHEMA_KEY ? (ovk == vk)
                                                              : (ovk == vk && omods == mods);
            if (hit) add(i18n.T(other.label.c_str()));
        }
    }
    return out;
}

// Moves the confirmed capture into its target. Runs inside DrawMenu, which
// already holds the registry lock (the old RenderFrame dispatch took it).
void ApplyCapture(Config& cfg, I18n& i18n, MenuUi& ui) {
    const unsigned vk = ui.captureVk;
    const unsigned mods = ui.captureMods & 0xFu;
    std::string name;
    switch (ui.captureKind) {
        case CAP_SCHEMA_KEY: {
            ConfigDef* c = (ConfigDef*)ui.captureCfg;
            SchemaItem* it = (SchemaItem*)ui.captureItem;
            if (c && it) {
                it->ival = (long long)vk;
                c->dirty = true;
                SchemaSaveConfigNow(c);
                c->FireChange(it->key.c_str());
                Log("[ui] schema key captured: %s = %s", it->key.c_str(), Config::VkName(vk));
                name = Config::VkName(vk);
            }
            break;
        }
        case CAP_SCHEMA_KEYCOMBO: {
            ConfigDef* c = (ConfigDef*)ui.captureCfg;
            SchemaItem* it = (SchemaItem*)ui.captureItem;
            if (c && it) {
                it->ival = (long long)((vk & 0xFFu) | (mods << 8));
                c->dirty = true;
                SchemaSaveConfigNow(c);
                c->FireChange(it->key.c_str());
                Log("[ui] schema key combo captured: %s = %s", it->key.c_str(),
                    Config::KeyModsToString(vk, mods).c_str());
                name = Config::KeyModsToString(vk, mods);
            }
            break;
        }
        case CAP_PASSTHROUGH: {
            HotkeyChord ch{};
            ch.vk = vk;
            ch.ctrl = (mods & 0x1u) != 0;
            ch.shift = (mods & 0x2u) != 0;
            ch.alt = (mods & 0x4u) != 0;
            ch.win = (mods & 0x8u) != 0;
            auto& keys = cfg.passthroughKeys;
            if (ui.captureSlot >= 0 && ui.captureSlot < (int)keys.size()) {
                keys[(size_t)ui.captureSlot] = ch;
            } else if ((int)keys.size() < 8) {
                keys.push_back(ch);
            }
            InputSetPassthrough(keys, cfg.passthroughReplay);
            name = Config::ChordToString(ch);
            Log("[ui] passthrough chord captured: %s (slot=%d)", name.c_str(), ui.captureSlot);
            break;
        }
        default: {   // CAP_TOGGLE
            cfg.toggleVk = vk;
            g_toggleVk.store(vk, std::memory_order_relaxed);
            name = Config::VkName(vk);
            Log("[ui] toggle key captured: %s", name.c_str());
            break;
        }
    }
    ui.requestSave = true;   // framework ini (toggle/passthrough); schema stores saved above
    ui.PushToast(std::string(i18n.T("toast_captured")) + name);
    CancelCapture(ui);
}

void RenderCaptureModal(Config& cfg, I18n& i18n, MenuUi& ui) {
    const bool armed = ui.captureWaiting || ui.captureResult;
    if (!armed) return;
    static bool s_popupWasOpen = false;
    const bool open = ImGui::IsPopupOpen("##pbzfm_capture");
    if (ui.captureResult && !open) ImGui::OpenPopup("##pbzfm_capture");

    if (!ImGui::BeginPopupModal("##pbzfm_capture", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        // The popup was dismissed another way (nav-cancel Esc, clicking
        // outside): drop the armed capture so the hook stops swallowing keys.
        if (s_popupWasOpen) CancelCapture(ui);
        s_popupWasOpen = false;
        return;
    }
    s_popupWasOpen = true;
    const float scale = UiScaleNow();

    // A captured plain Esc means "cancel" (the hook reports Esc like any key).
    if (ui.captureResult && ui.captureVk == VK_ESCAPE && (ui.captureMods & 0xFu) == 0) {
        ImGui::CloseCurrentPopup();
        s_popupWasOpen = false;
        CancelCapture(ui);
        ImGui::EndPopup();
        return;
    }

    if (ui.captureWaiting) {
        const float pulse = 0.55f + 0.45f * sinf((float)ImGui::GetTime() * 4.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::WithAlpha(theme::kGoldBright, pulse));
        ImGui::TextUnformatted(widgets::icon::Keyboard);
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, 10.0f * scale);
        ImGui::TextUnformatted(i18n.T("capture_waiting"));
        if (ImGui::Button(i18n.T("capture_cancel"))) {
            ImGui::CloseCurrentPopup();
            s_popupWasOpen = false;
            CancelCapture(ui);
        }
    } else {
        const bool chordKind = ui.captureKind == CAP_SCHEMA_KEYCOMBO ||
                               ui.captureKind == CAP_PASSTHROUGH;
        const std::string chordName = Config::KeyModsToString(ui.captureVk, ui.captureMods & 0xFu);
        const char* name = chordKind ? chordName.c_str() : Config::VkName(ui.captureVk);
        ImGui::TextUnformatted(i18n.T("capture_result"));
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kGoldBright);
        ImGui::TextUnformatted(name);
        ImGui::PopStyleColor();
        const std::string conflict = DetectCaptureConflict(cfg, i18n, ui);
        if (!conflict.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kCinnabar);
            ImGui::Text("%s%s", i18n.T("capture_conflict"), conflict.c_str());
            ImGui::PopStyleColor();
        }
        if (ImGui::Button(i18n.T("capture_save"))) {
            ImGui::CloseCurrentPopup();
            s_popupWasOpen = false;
            ApplyCapture(cfg, i18n, ui);
        }
        ImGui::SameLine();
        if (ImGui::Button(i18n.T("capture_cancel"))) {
            ImGui::CloseCurrentPopup();
            s_popupWasOpen = false;
            CancelCapture(ui);
        }
    }
    ImGui::EndPopup();
}

// ---- font settings (v0.7.0) -------------------------------------------------
// Fonts ship in <ModRoot>\fonts (read-only) and users drop theirs into
// <Documents>\PBZ\PBZFM\fonts. The list is cached and rescanned when the
// picker opens (same pattern as the theme picker).

void ScanFontDir(const std::wstring& dir, std::vector<std::string>& out) {
    for (const wchar_t* pat : { L"\\*.ttf", L"\\*.otf" }) {
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((dir + pat).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            std::wstring stem = fd.cFileName;
            size_t dot = stem.rfind(L'.');
            if (dot != std::wstring::npos) stem.resize(dot);
            int need = WideCharToMultiByte(CP_UTF8, 0, stem.c_str(), (int)stem.size(), nullptr, 0, nullptr, nullptr);
            std::string u(need, 0);
            WideCharToMultiByte(CP_UTF8, 0, stem.c_str(), (int)stem.size(), u.data(), need, nullptr, nullptr);
            if (std::find(out.begin(), out.end(), u) == out.end()) out.push_back(std::move(u));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

// Font list lives at file scope so the dropdown's on_open callback (a plain
// function pointer) can rescan it. Rescanned once up front and then only when
// the picker opens.
std::vector<std::string> s_fontList;
bool s_fontListScanned = false;

void RescanFontList() {
    s_fontList.clear();
    ScanFontDir(ModRoot() + L"\\fonts", s_fontList);
    ScanFontDir(UserStateDir() + L"\\fonts", s_fontList);
    std::sort(s_fontList.begin(), s_fontList.end());
    s_fontListScanned = true;
}

void FontControls(Config& cfg, I18n& i18n, MenuUi& ui) {
    static float s_appliedSize = 0.0f;   // font size the live atlas was built with
    if (s_appliedSize == 0.0f) s_appliedSize = cfg.fontSize;
    if (!s_fontListScanned) RescanFontList();

    ImGui::TextUnformatted(i18n.T("font"));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n.T("font_dir_hint"));
    // items: [系统默认, ...font stems]; index 0 = clear fontFile.
    const std::string sysLabel = i18n.T("font_system");
    std::vector<const char*> items;
    items.reserve(s_fontList.size() + 1);
    items.push_back(sysLabel.c_str());
    for (const std::string& n : s_fontList) items.push_back(n.c_str());
    int cur = 0;
    if (!cfg.fontFile.empty()) {
        for (size_t i = 0; i < s_fontList.size(); ++i) {
            if (s_fontList[i] == cfg.fontFile) { cur = (int)i + 1; break; }
        }
    }
    const int sel = widgets::Combo(i18n.T("font"), cur, items.data(), (int)items.size(),
                                   RescanFontList);
    if (sel != cur) {
        if (sel <= 0) cfg.fontFile.clear();
        else if (sel - 1 < (int)s_fontList.size()) cfg.fontFile = s_fontList[sel - 1];
        ui.requestFontReload = true;
        ui.requestSave = true;
    }

    float fs = cfg.fontSize;
    if (widgets::SliderFloat(i18n.T("font_size"), &fs, 14.0f, 26.0f, "%.0f")) {
        cfg.fontSize = std::clamp(fs, 14.0f, 26.0f);
        ui.requestSave = true;
    }
    // The atlas rebuild is deferred until the slider is released (dragging
    // would otherwise rebuild fonts every frame); any other path (arrow keys
    // settle, ctrl+click editor applies) reloads on the first idle frame.
    if (cfg.fontSize != s_appliedSize && !ImGui::IsItemActive()) {
        s_appliedSize = cfg.fontSize;
        ui.requestFontReload = true;
    }
}

// 0.7.0 sidebar restyle: card backing behind one tree row. Call BEFORE the
// row's widgets so the fill lands behind the text; the card spans the full row
// (indent -> right edge). Every node reads as its own chip, separated by the
// row spacing; hover/selected reuse the widget palette from the content side.
//
// Optical vertical centering: CJK ideographs hang mostly above the baseline
// (msyh is ascent-heavy), so a geometrically centered font box still reads a
// couple of pixels high inside the card - the label and the caret are nudged
// down by ~9% of the font size together (calibrated against host screenshots).
constexpr float kTreeLabelOpticalBias = 0.09f;
void DrawTreeRowCard(bool sel, bool parentDepth0, float uiScale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 cmin = ImGui::GetCursorScreenPos();
    const ImVec2 cmax(cmin.x + ImGui::GetContentRegionAvail().x, cmin.y + ImGui::GetFrameHeight());
    // Rect-based hover: computed before the item exists, so the fill can be
    // drawn underneath it in one pass.
    const bool hover = !sel && ImGui::IsMouseHoveringRect(cmin, cmax);
    const float rd = 4.0f * uiScale;
    ImU32 fill, line;
    if (sel) {
        fill = ImGui::GetColorU32(theme::WithAlpha(theme::kButtonAct, 0.30f));  // warm gold wash
        line = ImGui::GetColorU32(theme::WithAlpha(theme::kGold, 0.50f));
    } else if (hover) {
        fill = ImGui::GetColorU32(theme::kFrameHover);
        line = ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.40f));
    } else if (parentDepth0) {
        // depth-0 group card: slightly stronger than child rows, hierarchy at a glance
        fill = ImGui::GetColorU32(theme::kFrame);
        line = ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.30f));
    } else {
        fill = ImGui::GetColorU32(theme::WithAlpha(theme::kFrame, 0.55f));
        line = ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.22f));
    }
    dl->AddRectFilled(cmin, cmax, fill, rd);
    dl->AddRect(cmin, cmax, line, rd);
}

// One row = one Selectable, caret glyph embedded in the label. A click on an
// expandable row ALWAYS toggles the branch (that is the collapse affordance -
// there is no separate caret widget) and selects the row; a node without its
// own content lands the selection on its first page when it expands.
void RenderTreeNode(Section& node, int depth, TreeCtx& tc) {
    const std::string path = RegistryPathOf(&node);
    const bool open = tc.expanded->count(path) != 0;
    const bool expandable = !node.children.empty() || node.pages.size() > 1;
    const bool sel = !*tc.selSettings && *tc.selPath == path;

    ImGui::PushID(path.c_str());
    const float rowX = ImGui::GetStyle().WindowPadding.x + depth * 14.0f * tc.uiScale;
    const float caretW = 12.0f * tc.uiScale;
    const float caretGap = 2.0f * tc.uiScale;
    const char* labelText = tc.i18n->T(node.name.c_str());
    const float textW = ImGui::CalcTextSize(labelText).x;
    ImGui::SetCursorPosX(rowX);
    const ImVec2 cardMin = ImGui::GetCursorScreenPos();
    const float cardW = ImGui::GetContentRegionAvail().x;
    DrawTreeRowCard(sel, depth == 0, tc.uiScale);
    // The label (and the caret ahead of it) centers horizontally inside the
    // card - the rows read as game-menu buttons. The caret is a drawn
    // triangle, not a text glyph: U+25B6 (closed caret) is missing from the
    // CJK fonts the framework loads and rendered as "?" in the collapsed
    // state.
    const float blockW = expandable ? caretW + caretGap + textW : textW;
    const float textLeft =
        cardMin.x + std::max(0.0f, (cardW - blockW) * 0.5f) + (expandable ? caretW + caretGap : 0.0f);
    // The card owns the row's visuals; the row widget is a plain
    // InvisibleButton covering the whole card (full click area - a click on an
    // expandable row ALWAYS toggles the branch and selects the row) and the
    // label is drawn pixel-centered inside it - stock Selectables render their
    // label top-aligned in the line box, which reads as sitting high in the
    // taller card next to the geometric-centered caret.
    const float rowH = ImGui::GetFrameHeight();
    ImGui::SetCursorPosX(rowX);
    if (ImGui::InvisibleButton("##row", ImVec2(cardW, rowH))) {
        *tc.selSettings = false;
        if (expandable) {
            if (open) tc.expanded->erase(path);
            else tc.expanded->insert(path);
        }
        if (!node.pages.empty()) {
            *tc.selPath = path;
            *tc.selPage = 0;
        } else if (!node.children.empty() && !open) {
            // a pure group just expanded: land the selection on its first page;
            // collapsing leaves the current selection (and content) alone
            int idx = 0;
            if (const Section* f = FirstContentNode(node, &idx)) {
                *tc.selPath = RegistryPathOf(f);
                *tc.selPage = idx;
            }
        }
    }
    if (expandable) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float cx = textLeft - caretGap - caretW * 0.5f;
        const float cy = cardMin.y + rowH * 0.5f + kTreeLabelOpticalBias * ImGui::GetTextLineHeight();
        const float r = ImGui::GetTextLineHeight() * 0.28f;
        const ImU32 col = (ImGui::IsItemHovered() || sel)
            ? ImGui::GetColorU32(theme::kGoldBright)
            : ImGui::GetColorU32(theme::kSilverDim);
        if (open) {
            dl->AddTriangleFilled(ImVec2(cx - r, cy - r * 0.8f), ImVec2(cx + r, cy - r * 0.8f),
                                  ImVec2(cx, cy + r * 0.8f), col);
        } else {
            dl->AddTriangleFilled(ImVec2(cx - r * 0.8f, cy - r), ImVec2(cx - r * 0.8f, cy + r),
                                  ImVec2(cx + r * 0.8f, cy), col);
        }
    }
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float lineH = ImGui::GetTextLineHeight();
        const float cy = cardMin.y + rowH * 0.5f + kTreeLabelOpticalBias * lineH;
        const ImU32 labelCol = sel ? ImGui::GetColorU32(theme::kGoldBright)
                                   : ImGui::GetColorU32(ImGuiCol_Text);
        dl->PushClipRect(cardMin, ImVec2(cardMin.x + cardW, cardMin.y + rowH), true);
        dl->AddText(ImVec2(textLeft, cy - lineH * 0.5f), labelCol, labelText);
        dl->PopClipRect();
    }
    TooltipIfClipped(labelText, textLeft);
    if (depth == 0) {
        ++*tc.visibleRoots;
        if (tc.rootIdx >= 0) {
            ImVec2 ra = ImGui::GetItemRectMin();
            ImVec2 rb = ImGui::GetItemRectMax();
            float rect[4] = { ra.x, ra.y, rb.x, rb.y };
            RegistryRecordSectionRect(tc.rootIdx, rect);
        }
    }

    // The node's own pages render as child rows once it holds more than one
    // (single-page nodes are the row itself - no extra hop).
    if (open && node.pages.size() > 1) {
        for (int pgi = 0; pgi < (int)node.pages.size(); ++pgi) {
            ImGui::PushID(pgi);
            ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x + (depth + 1) * 14.0f * tc.uiScale);
            const ImVec2 pCardMin = ImGui::GetCursorScreenPos();
            const float pCardW = ImGui::GetContentRegionAvail().x;
            const bool pageSel = sel && *tc.selPage == pgi;
            DrawTreeRowCard(pageSel, false, tc.uiScale);
            const char* pLabelText = tc.i18n->T(node.pages[pgi].label.c_str());
            const float pTextLeft =
                pCardMin.x + std::max(0.0f, (pCardW - ImGui::CalcTextSize(pLabelText).x) * 0.5f);
            const float pRowH = ImGui::GetFrameHeight();
            if (ImGui::InvisibleButton("##page", ImVec2(pCardW, pRowH))) {
                *tc.selSettings = false;
                *tc.selPath = path;
                *tc.selPage = pgi;
            }
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const float lineH = ImGui::GetTextLineHeight();
                const float cy = pCardMin.y + pRowH * 0.5f + kTreeLabelOpticalBias * lineH;
                const ImU32 labelCol = pageSel ? ImGui::GetColorU32(theme::kGoldBright)
                                               : ImGui::GetColorU32(ImGuiCol_Text);
                dl->PushClipRect(pCardMin, ImVec2(pCardMin.x + pCardW, pCardMin.y + pRowH), true);
                dl->AddText(ImVec2(pTextLeft, cy - lineH * 0.5f), labelCol, pLabelText);
                dl->PopClipRect();
            }
            TooltipIfClipped(pLabelText, pTextLeft);
            ImGui::PopID();
        }
    }
    if (open) {
        for (const auto& c : node.children) {
            RenderTreeNode(*c, depth + 1, tc);
        }
    }
    ImGui::PopID();
}

void FrameworkSettingsPage(void*) {
    Config& cfg = *s_cfg;
    I18n& i18n = *s_i18n;
    MenuUi& ui = *s_ui;
    const float scale = UiScaleNow();

    ImGui::TextDisabled("%s", i18n.T("hint"));
    ImGui::Separator();

    int langCount = 0;
    const char* const* langs = I18n::KnownLanguages(&langCount);
    // 第 0 项是"跟随系统"(auto)，其余是支持的具体标签。auto 的选中态按
    // cfg.language 判断（i18n.Current() 里永远已是具体标签，用它匹配会显示错）。
    std::vector<const char*> langItems;
    langItems.reserve((size_t)langCount + 1);
    langItems.push_back(i18n.T("lang_auto"));
    for (int i = 0; i < langCount; ++i) langItems.push_back(langs[i]);
    int langIdx = 2;   // 兜底高亮 en-US（未知标签在 I18n 里已归一到 en-US）
    if (IsAutoLanguage(cfg.language.c_str())) {
        langIdx = 0;
    } else {
        for (int i = 0; i < langCount; ++i) {
            if (std::string(langs[i]) == i18n.Current()) { langIdx = i + 1; break; }
        }
    }
    const int langSel = widgets::Combo(i18n.T("language"), langIdx, langItems.data(),
                                       (int)langItems.size());
    if (langSel != langIdx) {
        const char* want = langSel == 0 ? "auto" : langs[langSel - 1];
        // 0.7.7 (L-C): I18n 把未知标签归一到 en-US，SetLanguage 没有失败路径，
        // 因此不再有"切换失败"分支；cfg.language 保留原始值（auto 也原样存）。
        i18n.SetLanguage(want);
        cfg.language = want;
        ui.requestSave = true;
    }
    widgets::SliderFloat(i18n.T("ui_scale"), &cfg.uiScale, kUiScaleMin, kUiScaleMax, "%.2fx");
    ui.scaleEditing = ImGui::IsItemActive();
    widgets::SliderFloat(i18n.T("ui_opacity"), &cfg.uiOpacity, 0.4f, 1.0f);

    {
        // Theme picker: "ink" is the built-in 玄墨鎏金, anything else is a
        // themes\<name>.json over the built-in style (layout paddings stay
        // fixed for the host automation). The dropdown rescans themes\ each
        // time it opens (M4: never at 60 Hz).
        const std::vector<std::string>& names = theme::ListThemeNames();
        std::vector<const char*> items;
        items.reserve(names.size());
        int cur = 0;
        for (size_t i = 0; i < names.size(); ++i) {
            items.push_back(names[i] == "ink" ? i18n.T("theme_builtin") : names[i].c_str());
            if (names[i] == cfg.theme) cur = (int)i;
        }
        const int sel = widgets::Combo(i18n.T("theme"), cur, items.data(), (int)items.size(),
                                       [] { theme::RefreshThemeNames(); });
        if (sel != cur && sel >= 0 && sel < (int)names.size()) {
            cfg.theme = names[sel];
            theme::ApplyThemeByName(names[sel]);
            theme::ApplyUiScale(scale);   // theme reload captured the base; restore live scale now
            ui.requestSave = true;
        }
    }

    ImGui::Separator();

    // Custom fonts: <ModRoot>\fonts ships with the pack, users drop more into
    // Documents\PBZ\PBZFM\fonts. The atlas rebuild happens on the render
    // thread before the next frame (requestFontReload), never mid-frame.
    FontControls(cfg, i18n, ui);

    // 0.8.3: opt-in capture exclusion. Default off because NVIDIA's driver
    // refuses Instant Replay while any window reports WDA_EXCLUDEFROMCAPTURE.
    if (widgets::Switch(i18n.T("capture_exclude"), &cfg.captureExclude,
                        ImGui::GetIO().DeltaTime)) {
        OverlaySetCaptureExclusion(cfg.captureExclude);
        ui.requestSave = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n.T("capture_exclude_hint"));

    ImGui::Separator();

    ImGui::TextUnformatted(i18n.T("toggle_key"));
    ImGui::SameLine(0.0f, 12.0f * scale);
    char keyLabel[96];
    snprintf(keyLabel, sizeof(keyLabel), "[%s]", Config::VkName(cfg.toggleVk));
    const float toggleBtnW = std::min(
        150.0f * scale,
        std::max(1.0f, ImGui::GetContentRegionAvail().x));
    bool capturingToggle = g_captureMode.load(std::memory_order_relaxed) == 1 &&
                           g_captureKind.load(std::memory_order_relaxed) == CAP_TOGGLE;
    if (capturingToggle) {
        theme::PushCapturingStyle();
        ImGui::Button(i18n.T("capturing"), ImVec2(toggleBtnW, 0.0f));
        theme::PopCapturingStyle();
    } else if (ImGui::Button(keyLabel, ImVec2(toggleBtnW, 0.0f))) {
        BeginCaptureModal(ui, CAP_TOGGLE, -1, nullptr, nullptr);
    }

    ImGui::Separator();

    // N卡/PixPin 这类全局截图工具的热键在菜单打开期间被输入隔离拦截（它们也无法
    // 用鼠标选区），所以框架自带一张"含界面"的屏幕截图。
    if (ImGui::Button(i18n.T("screenshot"), ImVec2(std::min(150.0f * scale, std::max(1.0f, ImGui::GetContentRegionAvail().x)), 0.0f))) {
        ui.requestScreenshot = true;
        ui.PushToast(i18n.T("shot_saved"));
    }

    // Screenshot-tool passthrough chords, editable in place: click a chord to
    // re-capture it (the shared key-capture flow records the held modifiers),
    // x removes it, "add" appends one. Edits persist to PBZFM.ini and are
    // handed to the running hook immediately - no restart needed.
    ImGui::TextUnformatted(i18n.T("passthrough"));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n.T("passthrough_hint"));
    {
        const float rowW = std::min(150.0f * scale, std::max(1.0f, ImGui::GetContentRegionAvail().x));
        int removeIdx = -1;
        for (int i = 0; i < (int)cfg.passthroughKeys.size(); ++i) {
            ImGui::PushID(i);
            const bool capturingThis =
                g_captureMode.load(std::memory_order_relaxed) == 1 &&
                g_captureKind.load(std::memory_order_relaxed) == CAP_PASSTHROUGH &&
                g_captureIndex.load(std::memory_order_relaxed) == i;
            char label[96];
            snprintf(label, sizeof(label), "[%s]", Config::ChordToString(cfg.passthroughKeys[i]).c_str());
            if (capturingThis) {
                theme::PushCapturingStyle();
                ImGui::Button(i18n.T("capturing"), ImVec2(rowW, 0.0f));
                theme::PopCapturingStyle();
            } else if (ImGui::Button(label, ImVec2(rowW, 0.0f))) {
                BeginCaptureModal(ui, CAP_PASSTHROUGH, i, nullptr, nullptr);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n.T("passthrough_edit_tip"));
            ImGui::SameLine();
            if (ImGui::Button("x", ImVec2(24.0f * scale, 0.0f))) removeIdx = i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n.T("passthrough_del_tip"));
            ImGui::PopID();
        }
        if (removeIdx >= 0) {
            cfg.passthroughKeys.erase(cfg.passthroughKeys.begin() + removeIdx);
            ui.requestSave = true;
            InputSetPassthrough(cfg.passthroughKeys, cfg.passthroughReplay);
            Log("[ui] passthrough chord removed (remaining %d)", (int)cfg.passthroughKeys.size());
        }
        if ((int)cfg.passthroughKeys.size() < 8) {
            if (ImGui::Button(i18n.T("passthrough_add"), ImVec2(rowW, 0.0f))) {
                BeginCaptureModal(ui, CAP_PASSTHROUGH, -1, nullptr, nullptr);
            }
        }
    }

    ImGui::Separator();

    if (ImGui::Button(i18n.T("save"), ImVec2(std::min(150.0f * scale, std::max(1.0f, ImGui::GetContentRegionAvail().x)), 0.0f))) {
        // 0.7.5+: the toast is pushed by the overlay AFTER the write, so an
        // unwritable config folder shows "save failed" instead of "saved".
        ui.requestSave = true;
    }
}

} // namespace

// External-linkage entry shared with schema.cpp (schema KEY/KEYCOMBO buttons
// arm the same modal the settings page uses). g_capCfg/g_capItem stay in sync
// so the schema form can style the row being captured.
void BeginCaptureModal(MenuUi& ui, int kind, int slot, void* capCfg, void* capItem) {
    ui.captureWaiting = true;
    ui.captureResult = false;
    ui.captureKind = kind;
    ui.captureSlot = slot;
    ui.captureCfg = capCfg;
    ui.captureItem = capItem;
    ui.captureVk = 0;
    ui.captureMods = 0;
    g_capCfg = capCfg;
    g_capItem = capItem;
    g_captureIndex.store(slot, std::memory_order_relaxed);
    g_captureKind.store(kind, std::memory_order_relaxed);
    g_captureMode.store(1, std::memory_order_relaxed);
    ImGui::OpenPopup("##pbzfm_capture");
}

void DrawMenu(Config& cfg, I18n& i18n, MenuUi& ui, float dt) {
    const float requestedScale = std::clamp(cfg.uiScale, kUiScaleMin, kUiScaleMax);
    const bool scaleEditingLastFrame = ui.scaleEditing;   // consumed below
    ui.scaleEditing = false;
    PanelState& panel = g_panel;              // session-persistent geometry (0.7.0)
    std::string& selPath = g_selPath;
    int& selPage = g_selPage;
    bool& selSettings = g_selSettings;
    std::set<std::string>& expanded = g_expanded;
    // Defer the whole scale change while the slider is held: applying the new
    // font but keeping the old panel width would squeeze the content (and the
    // slider itself) out of view. After release, font, panel, sidebar and all
    // fixed widths switch together.
    const bool deferScale = scaleEditingLastFrame && panel.initialized &&
                            std::fabs(requestedScale - panel.scale) > 0.0005f;
    const float uiScale = deferScale ? panel.scale : requestedScale;
    theme::ApplyUiScale(uiScale);
    ImGuiStyle& st = ImGui::GetStyle();
    // Panel fade-in (MenuUi::openT is advanced by the overlay's render loop;
    // smoothstep so the first frames do not pop in at half alpha).
    const float fade = ui.openT >= 1.0f ? 1.0f : ui.openT * ui.openT * (3.0f - 2.0f * ui.openT);
    // Toast lifetimes tick with the frame; expired bubbles drop off the queue.
    for (auto it = ui.toasts.begin(); it != ui.toasts.end();) {
        it->ttl -= dt;
        if (it->ttl <= 0.0f) it = ui.toasts.erase(it);
        else ++it;
    }
    // 0.7.6: the previous session's close-time save failed while the menu was
    // already hidden. Report it once, on the first frame of this open.
    if (ui.pendingSaveFailed) {
        ui.pendingSaveFailed = false;
        ui.PushToast(i18n.T("save_failed"));
    }
    ui.capturing = g_captureMode.load(std::memory_order_relaxed) == 1;
    s_cfg = &cfg;
    s_i18n = &i18n;
    s_ui = &ui;

    // 0.7.0: restore the [session] selection once, on the first frame the menu
    // is ever drawn. This runs here instead of at DLL init because client mods
    // register their sections at their own load time, which can lag ours. A
    // vanished node (its mod did not load this session) is dropped and the
    // content area shows the hint again; the stored ini value is only erased
    // by the sync guard below once the user picks something else.
    if (!g_sessionRestored) {
        g_sessionRestored = true;
        if (cfg.lastSettings) {
            selSettings = true;
        } else if (!cfg.lastSection.empty() && RegistryFindPath(cfg.lastSection.c_str())) {
            selPath = cfg.lastSection;
            selPage = cfg.lastPage > 0 ? cfg.lastPage : 0;
            // open the tree along the restored path so the row is visible;
            // the rest of the expanded set stays session-only
            for (const std::string& prefix : RegistryPathPrefixes(cfg.lastSection.c_str()))
                expanded.insert(prefix);
        }
    }

    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    // While the slider is held the panel keeps its old scale; after release
    // the next frame settles the new size.
    const float panelLayoutScale = uiScale;
    const float minPanelW = layout::kPanelMinW * panelLayoutScale;
    const float minPanelH = layout::kPanelMinH * panelLayoutScale;
    const auto clampPanel = [&](ImVec2& size, ImVec2& pos) {
        const float maxW = std::max(minPanelW, disp.x);
        const float maxH = std::max(minPanelH, disp.y);
        size.x = std::clamp(size.x, minPanelW, maxW);
        size.y = std::clamp(size.y, minPanelH, maxH);
        pos.x = std::clamp(pos.x, 0.0f, std::max(0.0f, disp.x - size.x));
        pos.y = std::clamp(pos.y, 0.0f, std::max(0.0f, disp.y - size.y));
    };

    const bool firstFrame = !panel.initialized;
    bool scaleChanged = false;
    if (firstFrame) {
        panel.scale = uiScale;
        // 0.7.0: the persisted panel rect is stored as FRACTIONS of the game
        // window's client area, so it survives resolution changes and
        // different aspect ratios. A rect is only written once the user
        // actually moved/resized the panel; legacy 0.7.0-rc files hold
        // absolute pixels (values > 2.0) - adopted once, then re-persisted as
        // fractions by the sync below. clampPanel() fits either form into the
        // current game window.
        if (cfg.panelW > 0.0f && cfg.panelH > 0.0f && cfg.panelX >= 0.0f && cfg.panelY >= 0.0f) {
            if (cfg.panelW > 2.0f || cfg.panelH > 2.0f) {
                panel.size = ImVec2(cfg.panelW, cfg.panelH);
                panel.pos = ImVec2(cfg.panelX, cfg.panelY);
            } else {
                panel.size = ImVec2(cfg.panelW * disp.x, cfg.panelH * disp.y);
                panel.pos = ImVec2(cfg.panelX * disp.x, cfg.panelY * disp.y);
            }
        } else {
            panel.size = ImVec2(layout::kPanelW * uiScale, layout::kPanelH * uiScale);
            panel.pos = ImVec2(layout::kPanelX, layout::kPanelY);
        }
        panel.initialized = true;
    } else if (std::fabs(uiScale - panel.scale) > 0.0005f) {
        // The ui_scale slider changes the size of the whole menu, not just the
        // font: keep the user's relative panel size when crossing scales.
        const float ratio = uiScale / panel.scale;
        panel.scale = uiScale;
        panel.size.x *= ratio;
        panel.size.y *= ratio;
        scaleChanged = true;
    }

    // Keep the logical (unclamped) panel size/position so a later scale change
    // does not inherit a size that was only clipped by this display's edges.
    ImVec2 displaySize = panel.size;
    ImVec2 displayPos = panel.pos;
    const float maxPanelW = std::max(minPanelW, disp.x);
    const float maxPanelH = std::max(minPanelH, disp.y);
    clampPanel(displaySize, displayPos);

    if (firstFrame) {
        ImGui::SetNextWindowPos(displayPos, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(displaySize, ImGuiCond_FirstUseEver);
    } else if (scaleChanged) {
        ImGui::SetNextWindowPos(displayPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(displaySize, ImGuiCond_Always);
    }

    // Resize limits: the floor keeps sidebar + content readable at any ui scale;
    // the ceiling is the game window itself, so the menu can at most fill the
    // overlay it lives in. Begin() clamps SizeFull through these constraints, so
    // the FirstUseEver size is covered too on game windows smaller than the
    // scaled panel.
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(minPanelW, minPanelH),
        ImVec2(maxPanelW, maxPanelH));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::WithAlpha(theme::kPanel, cfg.uiOpacity * fade));
    ImGui::PushStyleColor(ImGuiCol_TitleBg, theme::WithAlpha(theme::kInk, cfg.uiOpacity * fade));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, theme::WithAlpha(ImVec4(0.078f, 0.071f, 0.059f, 1.0f), cfg.uiOpacity * fade));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kSilver);   // title text: nameplate silver-white

    ImGui::Begin(i18n.T("title"), nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor(4);
    // 0.7.4 探针：Begin() 之后取真实矩形（尺寸约束/裁剪都已生效），交给 overlay 记日志。
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        ui.panelRect[0] = wp.x;
        ui.panelRect[1] = wp.y;
        ui.panelRect[2] = ws.x;
        ui.panelRect[3] = ws.y;
        ui.panelAlpha = cfg.uiOpacity * fade;
    }
    // Keep the logical geometry in sync with a user drag, but do not bake a
    // display-edge clamp into it (the review case: 1.8x panel height is
    // clamped to the 720p client, then lowering the scale must not shrink it
    // twice). Comparing against the previous actual rect distinguishes a real
    // user resize from a window/display resize, where the window size can stay
    // stale for one frame.
    const ImVec2 actualSize = ImGui::GetWindowSize();
    const ImVec2 actualPos = ImGui::GetWindowPos();
    const bool actualSizeChanged = panel.lastActualValid &&
        (std::fabs(actualSize.x - panel.lastActualSize.x) > 0.5f ||
         std::fabs(actualSize.y - panel.lastActualSize.y) > 0.5f);
    const bool actualPosChanged = panel.lastActualValid &&
        (std::fabs(actualPos.x - panel.lastActualPos.x) > 0.5f ||
         std::fabs(actualPos.y - panel.lastActualPos.y) > 0.5f);
    const bool displayChanged = panel.lastDisplayValid &&
        (std::fabs(disp.x - panel.lastDisplaySize.x) > 0.5f ||
         std::fabs(disp.y - panel.lastDisplaySize.y) > 0.5f);
    if (!firstFrame && !scaleChanged && !displayChanged && actualSizeChanged) {
        if (actualSize.x < maxPanelW - 0.5f) panel.size.x = actualSize.x;
        if (actualSize.y < maxPanelH - 0.5f) panel.size.y = actualSize.y;
    }
    if (!firstFrame && !scaleChanged && !displayChanged && actualPosChanged) {
        panel.pos = actualPos;
    }
    panel.lastActualSize = actualSize;
    panel.lastActualPos = actualPos;
    panel.lastActualValid = true;
    panel.lastDisplaySize = disp;
    panel.lastDisplayValid = true;

    // Title-bar close button: square, hairline frame, cinnabar on hover - the
    // game's corner-exit idiom. Widget flow: cursor is moved into the title
    // bar and restored afterwards so content layout stays untouched.
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        const float titleH = ImGui::GetFrameHeight();
        const float btnS = titleH - 8.0f * uiScale;
        const ImVec2 cursorBack = ImGui::GetCursorPos();
        ImGui::SetCursorScreenPos(ImVec2(wp.x + ws.x - 4.0f * uiScale - btnS, wp.y + 4.0f * uiScale));
        // The window clip right after Begin excludes the title bar; replace it
        // (intersect=false) with exactly the title-bar strip for this widget.
        ImGui::PushClipRect(ImVec2(wp.x + 1.0f, wp.y + 1.0f), ImVec2(wp.x + ws.x - 1.0f, wp.y + titleH), false);
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::WithAlpha(theme::kCinnabarDp, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kCinnabar);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));   // center the glyph in the square
        if (ImGui::Button(widgets::icon::Close, ImVec2(btnS, btnS))) {
            g_closeRequest.store(true, std::memory_order_release);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n.T("close_menu"));
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::PopClipRect();
        ImGui::SetCursorPos(cursorBack);
    }

    // PBZ-flavored chrome: gold hairline under the title bar, silver corner
    // brackets, cinnabar seal square top-right. Through the foreground list -
    // the window list's clip right after Begin excludes the title bar, and
    // user prims appended to window/child lists get dropped (1.92 quirk);
    // the framework owns the only ImGui window, so fg order == window order.
    {
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        const float titleH = ImGui::GetFrameHeight();
        const ImU32 gold = ImGui::GetColorU32(theme::WithAlpha(theme::kGold, 0.70f * fade));
        const ImU32 silver = ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.70f * fade));
        const ImU32 ink = ImGui::GetColorU32(theme::WithAlpha(theme::kInk, 0.85f * fade));
        dl->AddLine(ImVec2(wp.x + 1.0f, wp.y + titleH), ImVec2(wp.x + ws.x - 1.0f, wp.y + titleH), gold,
                    2.0f * uiScale);

        const float inset = 3.0f * uiScale, arm = 16.0f * uiScale;
        const float lx = wp.x + inset, ty = wp.y + inset;
        const float rx = wp.x + ws.x - inset - 1.0f, by = wp.y + ws.y - inset - 1.0f;
        dl->AddLine(ImVec2(lx, ty + arm), ImVec2(lx, ty), silver);
        dl->AddLine(ImVec2(lx, ty), ImVec2(lx + arm, ty), silver);
        dl->AddLine(ImVec2(lx, by - arm), ImVec2(lx, by), silver);
        dl->AddLine(ImVec2(lx, by), ImVec2(lx + arm, by), silver);
        dl->AddLine(ImVec2(rx - arm, by), ImVec2(rx, by), silver);
        dl->AddLine(ImVec2(rx, by - arm), ImVec2(rx, by), silver);

        // seal square pairs with the close button in the title-bar's right side
        const float sealS = 12.0f * uiScale;
        const float btnS = titleH - 8.0f * uiScale;
        const ImVec2 sc(wp.x + ws.x - 4.0f * uiScale - btnS - 6.0f * uiScale - sealS,
                        wp.y + (titleH - sealS) * 0.5f);
        dl->AddRectFilled(sc, ImVec2(sc.x + sealS, sc.y + sealS),
                          ImGui::GetColorU32(theme::WithAlpha(theme::kCinnabar, fade)));
        dl->AddRect(sc, ImVec2(sc.x + sealS, sc.y + sealS), ink);
    }

    // Tree selection: the selected node path, which of its pages, whether the
    // corner settings button owns the content, and the expanded set. 0.7.0:
    // restored from [session] on the first frame and persisted on every save;
    // within a session it survives menu open/close as before.
    // Review H5: before drawing any page, drop callbacks whose mod DLL
    // hot-unloaded. Pages keep their row but a cleared fn renders as empty
    // content instead of jumping into unmapped code.
    RegistryPurgeOrphanedCallbacks();

    // Hold the registry for the whole frame: registration from other threads
    // waits at most one frame; our own recursive calls stay legal.
    // Review H3: api.cpp's ConfigAdd*/Get*/Set* take this same mutex, so a mod
    // thread can never mutate ConfigDef::items while the frame walks them.
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    auto& sections = RegistrySections();

    // The framework keeps its settings page in the registry like any client,
    // but it is chrome, not a mod: the tree skips it and the bottom-left
    // corner button switches to it. Labels are stored as raw i18n keys: the
    // render sites run them through T(), so a language switch applies without
    // re-registering.
    Section* fw = RegistryGetOrCreateSection("framework_section");
    if (fw && fw->pages.empty()) {
        Page p;
        p.label = "page_settings";
        p.fn = &FrameworkSettingsPage;
        RegistryAddPage(fw, p);
        s_frameworkRegistered = true;
    }

    // Selection restore fills selPath/selSettings from the persisted [session]
    // values; a fresh install (nothing stored) keeps the no-selection hint and
    // the tree fully collapsed until the user picks a category.

    // Footer band: both columns stop above it so the footer buttons stay
    // inside the fixed-size window (a full-height content child used to push
    // them past the bottom edge, out of view).
    const float footBand = st.ItemSpacing.y + ImGui::GetFrameHeight();
    const float sidebarW = ComputeSidebarWidth(sections, fw, i18n, uiScale,
                                               ImGui::GetContentRegionAvail().x);

    ImGui::BeginChild("##sections", ImVec2(sidebarW, -footBand));
    RegistryResetSectionRects();
    TreeCtx tc;
    tc.i18n = &i18n;
    tc.selPath = &selPath;
    tc.selPage = &selPage;
    tc.selSettings = &selSettings;
    tc.expanded = &expanded;
    tc.uiScale = uiScale;
    int visibleRoots = 0;
    tc.visibleRoots = &visibleRoots;
    for (int i = 0; i < (int)sections.size(); ++i) {
        if (sections[i].get() == fw) continue;   // reached through the corner button
        tc.rootIdx = i;
        RenderTreeNode(*sections[i], 0, tc);
    }
    if (visibleRoots == 0) {
        ImGui::TextDisabled("-");
    }
    ImGui::EndChild();
    if (!s_frameworkRegistered) {
        Log("[ui] frame 1: sidebar done (%d root sections)", (int)sections.size());
    }
    ImGui::SameLine();

    ImGui::BeginChild("##content", ImVec2(0.0f, -footBand));
    ConfigDef* currentSchema = nullptr;
    Section* contentNode = nullptr;
    int contentPage = 0;
    if (selSettings) {
        contentNode = fw;
    } else if (!selPath.empty()) {
        contentNode = RegistryFindPath(selPath.c_str());
        contentPage = selPage;
    }
    if (!contentNode) {
        // L4: nothing is rendered from a schema here, so a rect left over from
        // the previous page must not be reported as this page's item.
        SchemaClearLastItemRect();
        // Nothing picked yet (or the picked node was removed): invite instead
        // of silently showing some mod's page.
        ImGui::TextDisabled("%s", i18n.T("select_hint"));
    } else if (contentNode->pages.empty()) {
        ImGui::TextDisabled("%s", i18n.T("no_pages"));
    } else {
        if (contentPage < 0 || contentPage >= (int)contentNode->pages.size()) contentPage = 0;
        Page& pg = contentNode->pages[contentPage];
        if (pg.schemaCfg) currentSchema = (ConfigDef*)pg.schemaCfg;
        if (contentNode->pages.size() > 1) {
            // Rare v1 shape (several pages on one node): keep a local tab
            // bar. The tree covers everything else.
            if (ImGui::BeginTabBar("##pages")) {
                for (int p = 0; p < (int)contentNode->pages.size(); ++p) {
                    Page& tp = contentNode->pages[p];
                    if (ImGui::BeginTabItem(i18n.T(tp.label.c_str()))) {
                        selPage = p;
                        if (tp.schemaCfg) currentSchema = (ConfigDef*)tp.schemaCfg;
                        if (tp.fn) {
                            tp.fn(tp.ud);
                        } else if (tp.schemaCfg) {
                            RenderSchemaForm(*(ConfigDef*)tp.schemaCfg, i18n, ui, dt);
                        }
                        ImGui::EndTabItem();
                    }
                }
                ImGui::EndTabBar();
            }
        } else if (pg.fn) {
            pg.fn(pg.ud);
        } else if (pg.schemaCfg) {
            RenderSchemaForm(*(ConfigDef*)pg.schemaCfg, i18n, ui, dt);
        }
    }
    // Key-capture modal: armed by the settings page / schema key buttons (all
    // rendered inside this child, so the popup ID scope matches).
    RenderCaptureModal(cfg, i18n, ui);
    // L4: custom-widget pages never record a rect; keep the previous page's
    // rect from being reported while such a page is shown.
    if (!currentSchema) SchemaClearLastItemRect();
    ImGui::EndChild();

    // Ctrl+S: save whatever the content shows (framework settings or the
    // schema page being viewed) - the same work the footer save button does.
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S)) {
        if (selSettings) {
            // toast comes from the overlay once the write actually succeeded
            ui.requestSave = true;
        } else if (currentSchema) {
            ui.PushToast(i18n.T(SchemaSaveConfigNow(currentSchema) ? "saved" : "save_failed"));
        }
    }
    // Esc: with a popup open (capture modal, combo list) the nav layer closes
    // that popup and the panel stays; only a plain Esc closes the menu. This
    // moved here from RenderFrame so the popup state is visible in-frame.
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        g_closeRequest.store(true, std::memory_order_release);
    }

    // Footer row, pinned to the panel's bottom-left corner: the framework
    // settings switch (gold while open) and save for the schema page being
    // viewed. Closing lives in the title bar (x / Esc / hotkey).
    ImGui::SetCursorPosX(st.WindowPadding.x);
    // v0.7.0: a hairline separates the footer band from the content columns.
    {
        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const ImVec2 fwp = ImGui::GetWindowPos();
        const ImVec2 fws = ImGui::GetWindowSize();
        const float rowTop = ImGui::GetCursorScreenPos().y - st.ItemSpacing.y * 0.5f;
        fdl->AddLine(ImVec2(fwp.x + 1.0f, rowTop), ImVec2(fwp.x + fws.x - 1.0f, rowTop),
                     ImGui::GetColorU32(theme::WithAlpha(theme::kSilverDim, 0.35f * fade)), 1.0f);
    }
    const bool settingsOpen = selSettings;
    const float footerBtnW = 150.0f * uiScale;
    if (settingsOpen) ImGui::PushStyleColor(ImGuiCol_Text, theme::kGoldBright);
    if (ImGui::Button(i18n.T("page_settings"), ImVec2(footerBtnW, 0.0f))) {
        selSettings = true;
        selPage = 0;
    }
    if (settingsOpen) ImGui::PopStyleColor();
    if (currentSchema) {
        ImGui::SameLine();
        if (ImGui::Button(i18n.T("save"), ImVec2(footerBtnW, 0.0f))) {
            ui.PushToast(i18n.T(SchemaSaveConfigNow(currentSchema) ? "saved" : "save_failed"));
        }
    }
    // Right-aligned key hints; skipped when the row is too narrow for them.
    const char* hints = i18n.T("footer_hints");
    const float hintsX = ImGui::GetWindowWidth() - st.WindowPadding.x - ImGui::CalcTextSize(hints).x;
    if (hintsX > ImGui::GetCursorPosX() + 8.0f * uiScale) {
        ImGui::SameLine(hintsX);
        ImGui::TextDisabled("%s", hints);
    }

    // 0.7.0: mirror the live geometry/selection into cfg so every config save
    // (menu close, save button, key capture) writes the current state. The
    // panel rect is persisted as fractions of the game window's client area
    // (the logical, unclamped values, matching the resize-sync block above -
    // values may exceed 1.0 when the panel is bigger than the window; the
    // restore clamps it back in). Selection syncs only when the session has
    // one: a failed restore (its mod did not load) must not erase the stored
    // value.
    cfg.panelX = panel.pos.x / std::max(1.0f, disp.x);
    cfg.panelY = panel.pos.y / std::max(1.0f, disp.y);
    cfg.panelW = panel.size.x / std::max(1.0f, disp.x);
    cfg.panelH = panel.size.y / std::max(1.0f, disp.y);
    if (selSettings || !selPath.empty()) {
        cfg.lastSection = selPath;
        cfg.lastPage = selPage;
        cfg.lastSettings = selSettings;
    }

    // Toast bubbles, stacked top-right under the title bar. Ink chip, gold
    // hairline, check glyph + message; they ease in and fade out.
    if (!ui.toasts.empty()) {
        ImDrawList* tdl = ImGui::GetForegroundDrawList();
        const ImVec2 twp = ImGui::GetWindowPos();
        const ImVec2 tws = ImGui::GetWindowSize();
        const float tpad = 9.0f * uiScale;
        const float lineH = ImGui::GetTextLineHeight();
        const float iconW = ImGui::CalcTextSize(widgets::icon::Check).x;
        float ty = twp.y + ImGui::GetFrameHeight() + 12.0f * uiScale;
        for (const Toast& t : ui.toasts) {
            const float aOut = std::clamp(t.ttl / 0.4f, 0.0f, 1.0f);
            const float aIn = std::clamp((3.0f - t.ttl) / 0.2f, 0.0f, 1.0f);
            const float a = std::min(std::min(aIn, aOut), fade);
            const float textW = ImGui::CalcTextSize(t.text.c_str()).x;
            const float boxW = std::min(tws.x - 16.0f * uiScale,
                                        tpad + iconW + 7.0f * uiScale + textW + tpad);
            const float boxH = lineH + 2.0f * tpad;
            const float bx = twp.x + tws.x - boxW - 8.0f * uiScale;
            tdl->AddRectFilled(ImVec2(bx, ty), ImVec2(bx + boxW, ty + boxH),
                               ImGui::GetColorU32(theme::WithAlpha(theme::kInk, 0.92f * a)),
                               6.0f * uiScale);
            tdl->AddRect(ImVec2(bx, ty), ImVec2(bx + boxW, ty + boxH),
                         ImGui::GetColorU32(theme::WithAlpha(theme::kGold, 0.60f * a)),
                         6.0f * uiScale);
            const float cy = ty + (boxH - lineH) * 0.5f;
            tdl->AddText(ImVec2(bx + tpad, cy),
                         ImGui::GetColorU32(theme::WithAlpha(theme::kGoldBright, a)),
                         widgets::icon::Check);
            tdl->AddText(ImVec2(bx + tpad + iconW + 7.0f * uiScale, cy),
                         ImGui::GetColorU32(theme::WithAlpha(theme::kRice, a)), t.text.c_str());
            ty += boxH + 6.0f * uiScale;
        }
    }

    ImGui::End();
}

} // namespace pbzfm
