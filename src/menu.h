#pragma once

#include <string>
#include <vector>

namespace pbzfm {

struct Config;
class I18n;

// Transient UI feedback owned by the menu (render thread only).
struct Toast {
    std::string text;
    float ttl = 0.0f;          // seconds until the toast disappears
};

struct MenuUi {
    // toast queue: small "已保存 / 已捕获" bubbles stacked top-right in the panel
    std::vector<Toast> toasts;
    void PushToast(std::string text) { toasts.push_back({std::move(text), 3.0f}); }
    bool  capturing = false;   // mirrored from g_captureMode for display
    bool  requestSave = false; // set by the save button / language switch
    bool  requestScreenshot = false; // set by the screenshot button
    bool  scaleEditing = false; // ui_scale slider held: defer panel resize to avoid jumping under the cursor
    bool  fontEditing = false;  // font-size slider held: rebuild fonts once on release
    // Open/close fade for the whole panel (0..1, driven by the overlay's
    // render loop; 1.0 = fully opaque). DrawMenu multiplies the panel colors.
    float openT = 1.0f;
    // 0.7.4 探针：Begin() 这一帧真正采用的面板矩形（ImGui 单位）与不透明度。
    // DrawMenu 每帧写入，overlay 在 Present 前连同 ImDrawData 统计一起记日志，
    // 用来区分"根本没画"（vtx=0）、"画在屏幕外/全透明（alpha=0）"与"画了但系统
    // 没把它合成上去"（vtx>0、矩形正常、回读像素却全 0）。
    float panelRect[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float panelAlpha = 1.0f;

    // ---- key-capture modal state (replaces the old inline capture flow) ----
    // waiting: the modal is armed and the hook is collecting a key
    // result:  a key arrived and is waiting for the user's confirm/cancel
    bool captureWaiting = false;
    bool captureResult = false;
    int  captureKind = 0;          // CaptureKind (schema.h)
    unsigned captureVk = 0;
    unsigned captureMods = 0;
    int  captureSlot = -1;         // CAP_PASSTHROUGH slot (-1 = append)
    void* captureCfg = nullptr;    // ConfigDef* for schema captures
    void* captureItem = nullptr;   // SchemaItem* target
    // Set by the font settings; the overlay rebuilds the font atlas on the
    // render thread before the next frame (never mid-frame).
    bool requestFontReload = false;
    // 0.7.6: the close-time save failed. The menu is already gone at that point,
    // so the flag is reported once on the first frame of the next open.
    bool pendingSaveFailed = false;
};

void DrawMenu(Config& cfg, I18n& i18n, MenuUi& ui, float dt);

// Arms the shared key-capture modal (defined in menu.cpp; also used by the
// schema form's KEY/KEYCOMBO buttons). Must be called while a page renders
// inside the content child, so the popup ID scope matches.
void BeginCaptureModal(MenuUi& ui, int kind, int slot, void* capCfg, void* capItem);

} // namespace pbzfm
