// Hand-drawn framework widgets (v0.7.0 UI polish): pill switch, filled-track
// slider, gold group heading, FontAwesome glyph constants. All sizes derive
// from the live font scale (UiScaleNow semantics), so they stay 4K-safe like
// every other fixed-width widget in the menu.
//
// The widgets intentionally read colors from the standard ImGuiCol slots
// (FrameBg/Button*/Text/Border) instead of hardcoding the ink & gold palette:
// JSON theme files keep restyling them for free.
#pragma once

#include <imgui.h>

namespace pbzfm { namespace widgets {

// FontAwesome 6 Free solid glyphs (fa-solid-900.ttf is merged into the font
// atlas at overlay init; ImGui 1.92 loads the icon codepoints on demand).
// UTF-8 encodings of the private-use-area codepoints.
namespace icon {
constexpr const char* Close    = "\xef\x80\x8d";  // f00d xmark
constexpr const char* Check    = "\xef\x80\x8c";  // f00c check
constexpr const char* Keyboard = "\xef\x84\x9c";  // f11c keyboard
constexpr const char* Camera   = "\xef\x80\xb0";  // f030 camera
constexpr const char* Search   = "\xef\x80\x82";  // f002 magnifying-glass
constexpr const char* CaretR   = "\xef\x83\x9a";  // f0da caret-right
constexpr const char* CaretD   = "\xef\x83\x97";  // f0d7 caret-down
}

// Pill toggle switch (schema bools + framework settings). Row height equals
// GetFrameHeight(), so the recorded schema item rect and the host automation
// keep hitting the same row; clicking the label toggles like a stock checkbox.
// Returns true when the value changed.
bool Switch(const char* label, bool* v, float dt);

// Filled-track sliders (schema ints/floats + framework settings + mod API).
// Same footprint as the stock widgets (full-width frame, label inside left,
// value inside right); Ctrl+click turns the track into the stock in-place text
// field (TempInput*: the opening click focuses it, Enter/Tab commits, Esc or a
// click outside cancels) and typed values are always clamped to [mn, mx].
// Returns true when the value changed. While an edit is in progress the track
// item is MarkItemEdited()d, so IsItemDeactivatedAfterEdit() commits exactly
// like a stock slider (drag = live preview, release = commit; the text field
// commits when it closes).
//
// Width: full available width unless the caller sets one (ImGui::SetNextItemWidth
// is honored) - pages that want [slider][reset] rows size the track themselves.
//
// `flags` mirrors ImGuiSliderFlags bits (v4 mod API passes them through);
// ImGuiSliderFlags_Logarithmic maps mouse position linearly onto a log value
// scale (mn/mx must be positive), ImGuiSliderFlags_NoInput disables the
// Ctrl+click text field; other bits are accepted and ignored.
bool SliderFloat(const char* label, float* v, float mn, float mx,
                 const char* fmt = "%.3f", float dt = 0.0f);
bool SliderInt(const char* label, int* v, int mn, int mx, float dt = 0.0f);
bool SliderFloatEx(const char* label, float* v, float mn, float mx,
                   const char* fmt, int flags, float dt = 0.0f);

// Dropdown in the same visual family as the sliders: full-width frame, label
// inside left, current value inside right, gold caret icon; the popup lists
// the options with the selected one marked by the sidebar's cinnabar accent
// bar. `on_open` runs when the popup opens (theme/font pickers rescan their
// directories there). Returns the new index (== current when unchanged).
int Combo(const char* label, int current, const char* const items[], int count,
          void (*on_open)() = nullptr);

// Progress bar matching the slider track: frame + gold fill + centered
// overlay text (stock semantics: width <= 0 fills the available width).
void ProgressBar(float fraction, float width, const char* overlay);

// Group heading: cinnabar seal square + gold-bright label + hairline running
// to the right edge. Replaces SeparatorText for SCH_GROUP rows.
void GroupHeader(const char* label);

} } // namespace pbzfm::widgets
