#pragma once
#include <string>
#include <vector>
#include <windows.h>

namespace pbzfm {

// UI scale bounds shared by the config parser and the menu slider. The
// effective scale applies to the font AND every layout metric (see
// theme::ApplyUiScale), so it behaves like a DPI zoom rather than a font-size
// knob that clips fixed-width columns.
inline constexpr float kUiScaleMin = 0.7f;
inline constexpr float kUiScaleMax = 1.8f;

// A hotkey chord as written in PBZFM.ini ("Alt+P", "Ctrl+Shift+F5"). Modifiers
// must match exactly (a held extra Shift does not trigger an Alt+P chord).
struct HotkeyChord {
    UINT vk = 0;
    bool ctrl = false, shift = false, alt = false, win = false;
};

struct Config {
    // framework
    // "auto" = 跟随 Windows 显示语言（zh/en/ja/ko，其它回退 en-US）；也可写
    // zh-CN / en-US / ja-JP / ko-KR 手动指定。这里始终保留玩家写的原始值，
    // auto 只在 i18n 加载时映射，绝不能回写成具体标签。
    std::string language = "auto";   // UTF-8, matches i18n/ImGui
    UINT toggleVk = VK_F8;
    // 方案 C：输入后端。"auto" = 有引擎端口就用引擎，否则 OS 钩子（默认）；
    // "engine" = 强制引擎（不可用则告警回退）；"os" = 强制旧的全局钩子路径。
    // 引擎模式不装 LL 钩子、不改 Raw Input，系统的录屏/截图热键因此不受影响。
    std::string inputMode = "auto";
    // Chords handed to global screenshot tools (PixPin / NVIDIA App) instead
    // of being swallowed while the menu owns the input. Empty = feature off.
    std::vector<HotkeyChord> passthroughKeys = {
        { 'P',   true,  false, false, false },  // Ctrl+P (PixPin - match your own config)
        { VK_F1, false, false, true,  false },  // Alt+F1 (NVIDIA App screenshot)
    };
    // Swallowed modifier-downs are invisible to the rest of the system (async
    // key state and hotkey tracking alike), so passing only the final key can
    // never deliver the chord. Replay the full chord synthetically instead -
    // the injected events flow back through our own borrow window untouched.
    bool passthroughReplay = true;
    // 0.8.3: exclude the overlay window from capture APIs (WDA_EXCLUDEFROMCAPTURE).
    // Default OFF: the NVIDIA driver enumerates windows and treats any window
    // whose display affinity is not WDA_NONE as protected content, which makes
    // Instant Replay / ShadowPlay pause itself. Turn it on only if you need the
    // menu hidden from OBS/screenshots and do not use Instant Replay.
    bool captureExclude = false;
    // ui
    float uiScale   = 1.0f;   // effective UI scale: font + layout metrics (style base is unscaled)
    float uiOpacity = 0.94f;  // menu window background alpha
    // Theme selector: "ink" = built-in 玄墨鎏金, else themes\<name>.json stem.
    std::string theme = "ink";
    // v0.7.0 fonts: base font file stem ("" = system msyh/malgun chain; resolved
    // in <ModRoot>\fonts and <UserStateDir>\fonts) and its base size in px.
    // fontSize only changes FontSizeBase - the UiScaleNow() ratio and the whole
    // 4K panel-scaling logic are unaffected.
    std::string fontFile = "";
    float fontSize = 18.0f;

    // 0.7.0 [ui]: last on-screen panel rect, stored as FRACTIONS of the game
    // window's client area so a rect survives resolution changes and other
    // aspect ratios (values may exceed 1.0 when the panel is bigger than the
    // window; the restore clamps back in). A rect is only written once the
    // user actually moved/resized the panel; w/h <= 0 or x/y < 0 means "never
    // adjusted" (layout defaults). Legacy 0.7.0-rc files hold absolute pixels
    // (values > 2.0) - adopted once by the menu, then re-persisted as fractions.
    float panelX = -1.0f, panelY = -1.0f;
    float panelW = 0.0f,  panelH = 0.0f;

    // 0.7.0 [session]: what the menu showed when it last closed. lastSection
    // is an escaped registry path ("" = none); the menu drops it on restore
    // when the node no longer exists (its mod did not load this session).
    std::string lastSection;
    int  lastPage = 0;
    bool lastSettings = false;
    // demo settings (stand in for real mod settings until the schema API exists)
    float fov     = 90.0f;
    bool  freeze  = false;
    int   quality = 1;        // 0..3
    long  clicks  = 0;

    // Loads an ini on top of whatever this instance already holds. Returns false
    // only when the file is missing/empty; a partial file overrides just the keys
    // it names, then every value goes through the finite/clamp cleanup.
    bool Load(const std::wstring& path);

    // 0.7.6: write ONLY the keys whose serialized value differs from `baseline`
    // (the template). The user instance is a delta, so a template update reaches
    // every key the player never overrode. Creates the parent directory on the
    // first real save and never falls back to another path on failure.
    bool SaveDelta(const std::wstring& path, const Config& baseline) const;

    static const char* VkName(UINT vk);                    // "F8", "A", "NUMPAD4", "0x9A"...
    static UINT VkFromName(const std::wstring& name);      // 0 when unknown
    static std::vector<HotkeyChord> ChordsFromText(const std::wstring& csv);  // tolerant; drops invalid items
    static std::string ChordToString(const HotkeyChord& c);                   // canonical "Alt+P" form
    // v2: "Ctrl+Alt+P" from a packed vk + PBZFM_MOD_* bitmask (schema key combos)
    static std::string KeyModsToString(unsigned vk, unsigned mods);
};

// 0.7.6: layered config. `templatePath` is the shipped, read-only default file
// (PBZFM.default.ini); `userPath` is the only file this module writes and holds
// just the keys the player changed; `legacyPath` is the 0.7.5 mod-folder
// PBZFM.ini, read once when no user instance exists yet.
//
// Merge: baseline = template (or compiled defaults when it is missing/corrupt),
// effective = baseline overlaid with the user instance. A key the user never
// touched therefore follows a template update; an overridden key always wins.
struct ConfigLayers {
    bool templateRead = false;      // template parsed: baseline carries its values
    bool templateCorrupt = false;   // template exists but no usable key was found
    bool userRead = false;          // user instance (or migrated legacy) applied
    bool userCorrupt = false;       // it exists but yielded no readable key
    bool migratedLegacy = false;    // 0.7.5 mod-folder ini was adopted as user values
    bool migrationSaved = false;    // the migrated delta reached `userPath`
    std::wstring templatePath, userPath, legacySource;
};
// Never creates anything unless `writeMigration` is set and a legacy source was
// adopted; a missing template or user file leaves the filesystem untouched.
ConfigLayers LoadLayeredConfig(const std::wstring& templatePath,
                               const std::wstring& userPath,
                               const std::wstring& legacyPath,
                               Config& effective, Config& baseline,
                               bool writeMigration);

} // namespace pbzfm
