#include "config.h"
#include "common.h"   // M1: WriteFileAtomic / Log live with the module entry TU
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cwchar>
#include <algorithm>

namespace pbzfm {

static std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    size_t b = s.find_last_not_of(L" \t\r\n");
    return s.substr(a, b - a + 1);
}

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static std::wstring Utf8ToWide(const std::string& u) {
    if (u.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), w.data(), n);
    return w;
}

static std::string ReadFileText(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF)
        out.erase(0, 3);
    return out;
}

// M1: the shared atomic primitive lives in pbzfm.cpp so config and schema
// stores can never diverge into a torn/partial write implementation.

// ---- 0.7.6: template + user-instance delta --------------------------------
// One serializer feeds both the delta comparison and the file writer. Every key
// is always emitted - including an unset panel rect, as its sentinel - so the
// template and the instance have identical key order and the merge can compare
// by index instead of re-parsing text.
struct Kv {
    const char* section;
    const char* key;
    std::string value;
};

static std::vector<Kv> SerializeConfig(const Config& c) {
    char buf[64];
    std::vector<Kv> kv;
    kv.push_back({"framework", "language", c.language});
    kv.push_back({"framework", "input_mode", c.inputMode.empty() ? std::string("auto") : c.inputMode});
    kv.push_back({"framework", "toggle_key", Config::VkName(c.toggleVk)});
    std::string chords;
    for (size_t i = 0; i < c.passthroughKeys.size(); ++i) {
        if (i) chords += ", ";
        chords += Config::ChordToString(c.passthroughKeys[i]);
    }
    kv.push_back({"framework", "passthrough_keys", chords});
    kv.push_back({"framework", "passthrough_replay", c.passthroughReplay ? "true" : "false"});
    kv.push_back({"framework", "capture_exclude", c.captureExclude ? "true" : "false"});
    snprintf(buf, sizeof(buf), "%.2f", c.uiScale);
    kv.push_back({"ui", "ui_scale", buf});
    snprintf(buf, sizeof(buf), "%.2f", c.uiOpacity);
    kv.push_back({"ui", "ui_opacity", buf});
    kv.push_back({"ui", "theme", c.theme});
    kv.push_back({"ui", "font_file", c.fontFile});
    snprintf(buf, sizeof(buf), "%.0f", c.fontSize);
    kv.push_back({"ui", "font_size", buf});
    snprintf(buf, sizeof(buf), "%.4f", c.panelX);
    kv.push_back({"ui", "panel_x", buf});
    snprintf(buf, sizeof(buf), "%.4f", c.panelY);
    kv.push_back({"ui", "panel_y", buf});
    snprintf(buf, sizeof(buf), "%.4f", c.panelW);
    kv.push_back({"ui", "panel_w", buf});
    snprintf(buf, sizeof(buf), "%.4f", c.panelH);
    kv.push_back({"ui", "panel_h", buf});
    kv.push_back({"session", "last_section", c.lastSection});
    snprintf(buf, sizeof(buf), "%d", c.lastPage);
    kv.push_back({"session", "last_page", buf});
    kv.push_back({"session", "last_settings", c.lastSettings ? "true" : "false"});
    snprintf(buf, sizeof(buf), "%.1f", c.fov);
    kv.push_back({"demo", "fov", buf});
    kv.push_back({"demo", "freeze", c.freeze ? "true" : "false"});
    snprintf(buf, sizeof(buf), "%d", c.quality);
    kv.push_back({"demo", "quality", buf});
    snprintf(buf, sizeof(buf), "%ld", c.clicks);
    kv.push_back({"demo", "demo_clicks", buf});
    return kv;
}

// Creates every missing component of the target's parent (Documents\PBZ\PBZFM
// on the first real save). Returns false when the parent is not a directory, so
// the caller reports a failed write instead of silently trying another path.
static bool EnsureParentDir(const std::wstring& file) {
    const size_t sep = file.find_last_of(L"\\/");
    if (sep == std::wstring::npos) return true;
    const std::wstring dir = file.substr(0, sep);
    for (size_t i = 1; i <= dir.size(); ++i) {
        if (i != dir.size() && dir[i] != L'\\' && dir[i] != L'/') continue;
        const std::wstring part = dir.substr(0, i);
        if (part.size() == 2 && part[1] == L':') continue;   // drive root
        if (GetFileAttributesW(part.c_str()) == INVALID_FILE_ATTRIBUTES)
            CreateDirectoryW(part.c_str(), nullptr);
    }
    const DWORD attr = GetFileAttributesW(dir.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Overlays the keys the text names onto `c`; returns how many recognized keys
// were applied (0 = the file held nothing usable). Non-finite numbers are reset
// by SanitizeConfig() afterwards, never kept.
static int ApplyIniText(const std::string& text, Config& c) {
    if (text.empty()) return 0;
    std::wstring wide = Utf8ToWide(text);
    std::wstring section;
    int applied = 0;
    size_t pos = 0;
    while (pos <= wide.size()) {
        size_t eol = wide.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = wide.size();
        std::wstring line = Trim(wide.substr(pos, eol - pos));
        pos = eol + 1;
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        if (line.front() == L'[' && line.back() == L']') { section = Trim(line.substr(1, line.size() - 2)); continue; }
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = Trim(line.substr(0, eq));
        std::wstring val = Trim(line.substr(eq + 1));
        if (key.empty()) continue;
        std::string k = WideToUtf8(key);
        if (section == L"framework") {
            if (k == "language") { c.language = WideToUtf8(val); ++applied; }
            else if (k == "toggle_key") { UINT vk = Config::VkFromName(val); if (vk) { c.toggleVk = vk; ++applied; } }
            else if (k == "input_mode") { c.inputMode = WideToUtf8(val); ++applied; }
            else if (k == "passthrough_keys") { c.passthroughKeys = Config::ChordsFromText(val); ++applied; }
            else if (k == "passthrough_replay") {
                c.passthroughReplay = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
                ++applied;
            }
            else if (k == "capture_exclude") {
                c.captureExclude = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
                ++applied;
            }
        } else if (section == L"ui") {
            if (k == "ui_scale") { c.uiScale = (float)_wtof(val.c_str()); ++applied; }
            else if (k == "ui_opacity") { c.uiOpacity = (float)_wtof(val.c_str()); ++applied; }
            else if (k == "theme") { c.theme = WideToUtf8(val); ++applied; }
            else if (k == "font_file") { c.fontFile = WideToUtf8(val); ++applied; }
            else if (k == "font_size") { c.fontSize = (float)_wtof(val.c_str()); ++applied; }
            // panel_* are fractions of the game window's client area (0.7.0);
            // legacy 0.7.0-rc files hold absolute pixels - the menu adopts
            // those once (value > 2.0) and re-persists fractions.
            else if (k == "panel_x") { c.panelX = (float)_wtof(val.c_str()); ++applied; }
            else if (k == "panel_y") { c.panelY = (float)_wtof(val.c_str()); ++applied; }
            else if (k == "panel_w") { c.panelW = (float)_wtof(val.c_str()); ++applied; }
            else if (k == "panel_h") { c.panelH = (float)_wtof(val.c_str()); ++applied; }
        } else if (section == L"session") {
            if (k == "last_section") { c.lastSection = WideToUtf8(val); ++applied; }
            else if (k == "last_page") { c.lastPage = _wtoi(val.c_str()); ++applied; }
            else if (k == "last_settings") {
                c.lastSettings = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
                ++applied;
            }
        } else if (section == L"demo") {
            if (k == "fov") { c.fov = (float)_wtof(val.c_str()); ++applied; }
            else if (k == "freeze") {
                c.freeze = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
                ++applied;
            }
            else if (k == "quality") { c.quality = _wtoi(val.c_str()); ++applied; }
            else if (k == "demo_clicks") { c.clicks = wcstol(val.c_str(), nullptr, 10); ++applied; }
        }
    }
    return applied;
}

// 0.7.6 review fix: NaN/Inf used to survive std::clamp (clamp passes them
// through), which is exactly how a hand-edited ini produced a visible menu full
// of NaN coordinates. Any non-finite value falls back to its compiled default
// before the ranges are applied.
static void SanitizeConfig(Config& c) {
    const Config d;
    if (!std::isfinite(c.uiScale)) c.uiScale = d.uiScale;
    if (!std::isfinite(c.uiOpacity)) c.uiOpacity = d.uiOpacity;
    if (!std::isfinite(c.fontSize)) c.fontSize = d.fontSize;
    if (!std::isfinite(c.fov)) c.fov = d.fov;
    if (!std::isfinite(c.panelX)) c.panelX = d.panelX;
    if (!std::isfinite(c.panelY)) c.panelY = d.panelY;
    if (!std::isfinite(c.panelW)) c.panelW = d.panelW;
    if (!std::isfinite(c.panelH)) c.panelH = d.panelH;
    c.uiScale = std::clamp(c.uiScale, kUiScaleMin, kUiScaleMax);
    c.uiOpacity = std::clamp(c.uiOpacity, 0.4f, 1.0f);
    c.fontSize = std::clamp(c.fontSize, 14.0f, 26.0f);
    c.quality = std::clamp(c.quality, 0, 3);
    // 0.7.0: a half-written panel rect (any part missing/sentinel) is treated
    // as "never adjusted" wholesale, and a stray negative page index is dropped.
    if (c.panelW <= 0.0f || c.panelH <= 0.0f || c.panelX < 0.0f || c.panelY < 0.0f) {
        c.panelX = c.panelY = -1.0f;
        c.panelW = c.panelH = 0.0f;
    }
    if (c.lastPage < 0) c.lastPage = 0;
}

bool Config::Load(const std::wstring& path) {
    const std::string text = ReadFileText(path);
    if (text.empty()) return false;
    ApplyIniText(text, *this);
    SanitizeConfig(*this);
    return true;
}

bool Config::SaveDelta(const std::wstring& path, const Config& baseline) const {
    if (path.empty()) return false;
    const std::vector<Kv> mine = SerializeConfig(*this);
    const std::vector<Kv> base = SerializeConfig(baseline);
    if (mine.size() != base.size()) return false;   // serializer changed on one side only
    std::string out;
    out += "; PBZ Framework Menu - user config (format 2)\n";
    out += "; Only the settings that differ from the shipped template PBZFM.default.ini\n";
    out += "; are stored here. Delete one line to fall back to that default; delete this\n";
    out += "; whole file to restore the factory settings.\n";
    out += "\n[meta]\nformat = 2\n";
#ifdef PBZFM_VERSION_STR
    out += "written_by = " PBZFM_VERSION_STR "\n";
#endif
    const char* section = nullptr;
    for (size_t i = 0; i < mine.size(); ++i) {
        if (mine[i].value == base[i].value) continue;
        if (!section || strcmp(section, mine[i].section) != 0) {
            section = mine[i].section;
            out += "\n[";
            out += section;
            out += "]\n";
        }
        out += mine[i].key;
        out += " = ";
        out += mine[i].value;
        out += "\n";
    }
    if (!EnsureParentDir(path)) return false;
    return WriteFileAtomic(path, out);
}

// Template first (defaults), then the user instance (only overridden keys). The
// user instance wins key by key; a legacy 0.7.5 file is adopted only when no
// user instance exists yet, and is then rewritten as a delta in Documents. The
// legacy source is read-only - it is never modified or deleted.
ConfigLayers LoadLayeredConfig(const std::wstring& templatePath, const std::wstring& userPath,
                               const std::wstring& legacyPath, Config& effective, Config& baseline,
                               bool writeMigration) {
    ConfigLayers out;
    out.templatePath = templatePath;
    out.userPath = userPath;
    baseline = Config{};
    if (!templatePath.empty()) {
        const std::string text = ReadFileText(templatePath);
        if (!text.empty()) {
            Config t;
            if (ApplyIniText(text, t) > 0) {
                SanitizeConfig(t);
                baseline = t;
                out.templateRead = true;
            } else {
                out.templateCorrupt = true;
            }
        }
    }
    effective = baseline;
    std::wstring source;
    if (!userPath.empty() && GetFileAttributesW(userPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        source = userPath;
    } else if (!legacyPath.empty() && legacyPath != userPath &&
               GetFileAttributesW(legacyPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        source = legacyPath;
        out.migratedLegacy = true;
        out.legacySource = legacyPath;
    }
    if (!source.empty()) {
        const std::string text = ReadFileText(source);
        if (!text.empty()) {
            // A parseable file with zero overriding keys is a valid EMPTY delta,
            // not a corrupt one: SaveDelta writes header+[meta] only when every
            // value equals the template (a value changed and changed back, or a
            // never-modified 0.7.5 ini migrating onto identical defaults). Flag
            // it as corrupt and the boot log carries a spurious ERROR forever.
            ApplyIniText(text, effective);
            out.userRead = true;
        } else {
            out.userCorrupt = true;   // zero bytes: nothing readable at all
        }
        SanitizeConfig(effective);
    }
    if (writeMigration && out.migratedLegacy)
        out.migrationSaved = effective.SaveDelta(userPath, baseline);
    return out;
}

// "Alt+P, Alt+F1" -> two chords. Tokens are matched case-insensitively; an
// unknown key name or a second non-modifier token drops the whole chord.
std::vector<HotkeyChord> Config::ChordsFromText(const std::wstring& csv) {
    std::vector<HotkeyChord> out;
    size_t pos = 0;
    while (pos <= csv.size()) {
        size_t comma = csv.find(L',', pos);
        if (comma == std::wstring::npos) comma = csv.size();
        std::wstring item = Trim(csv.substr(pos, comma - pos));
        pos = comma + 1;
        if (item.empty()) continue;
        HotkeyChord c{};
        bool haveVk = false, valid = true;
        size_t start = 0;
        while (start <= item.size()) {
            size_t plus = item.find(L'+', start);
            std::wstring tok = Trim(item.substr(start, plus == std::wstring::npos ? std::wstring::npos : plus - start));
            if (_wcsicmp(tok.c_str(), L"ctrl") == 0 || _wcsicmp(tok.c_str(), L"control") == 0) c.ctrl = true;
            else if (_wcsicmp(tok.c_str(), L"shift") == 0) c.shift = true;
            else if (_wcsicmp(tok.c_str(), L"alt") == 0) c.alt = true;
            else if (_wcsicmp(tok.c_str(), L"win") == 0) {
                // M6: the Win key has to reach the shell (the hook passes it
                // through), so a Win chord can never be matched reliably here;
                // reject the whole chord and say so instead of loading a binding
                // that looks configured but cannot fire.
                Log("[config] Win+ is not supported, chord dropped: %ls", item.c_str());
                valid = false;
                break;
            } else if (!haveVk) {
                c.vk = VkFromName(tok);
                haveVk = true;
                if (!c.vk) { valid = false; break; }
            } else { valid = false; break; }
            if (plus == std::wstring::npos) break;
            start = plus + 1;
        }
        if (valid && haveVk && c.vk) out.push_back(c);
    }
    return out;
}

std::string Config::ChordToString(const HotkeyChord& c) {
    std::string s;
    if (c.ctrl) s += "Ctrl+";
    if (c.shift) s += "Shift+";
    if (c.alt) s += "Alt+";
    if (c.win) s += "Win+";
    s += VkName(c.vk);
    return s;
}

std::string Config::KeyModsToString(unsigned vk, unsigned mods) {
    HotkeyChord c{};
    c.vk = vk;
    c.ctrl = (mods & 0x1u) != 0;
    c.shift = (mods & 0x2u) != 0;
    c.alt = (mods & 0x4u) != 0;
    c.win = (mods & 0x8u) != 0;
    return ChordToString(c);
}

const char* Config::VkName(UINT vk) {
    // M3: the returned buffer is thread-local - two threads (render + mod)
    // formatting a key name concurrently no longer overwrite each other.
    static thread_local char name[16];
    if (vk >= '0' && vk <= '9' || vk >= 'A' && vk <= 'Z') { name[0] = (char)vk; name[1] = 0; return name; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { snprintf(name, sizeof(name), "NUMPAD%d", (int)(vk - VK_NUMPAD0)); return name; }
    if (vk >= VK_F1 && vk <= VK_F24) { snprintf(name, sizeof(name), "F%d", (int)(vk - VK_F1 + 1)); return name; }
    switch (vk) {
        case VK_BACK: return "BACKSPACE"; case VK_TAB: return "TAB"; case VK_RETURN: return "ENTER";
        case VK_CAPITAL: return "CAPSLOCK"; case VK_ESCAPE: return "ESC"; case VK_SPACE: return "SPACE";
        case VK_PRIOR: return "PAGEUP"; case VK_NEXT: return "PAGEDOWN"; case VK_END: return "END";
        case VK_HOME: return "HOME"; case VK_LEFT: return "LEFT"; case VK_UP: return "UP";
        case VK_RIGHT: return "RIGHT"; case VK_DOWN: return "DOWN"; case VK_INSERT: return "INSERT";
        case VK_DELETE: return "DELETE"; case VK_MULTIPLY: return "MULTIPLY"; case VK_ADD: return "ADD";
        case VK_SUBTRACT: return "SUBTRACT"; case VK_DECIMAL: return "DECIMAL"; case VK_DIVIDE: return "DIVIDE";
        case VK_OEM_1: return "SEMICOLON"; case VK_OEM_PLUS: return "EQUAL"; case VK_OEM_COMMA: return "COMMA";
        case VK_OEM_MINUS: return "MINUS"; case VK_OEM_PERIOD: return "PERIOD"; case VK_OEM_2: return "SLASH";
        case VK_OEM_3: return "GRAVE"; case VK_OEM_4: return "LBRACKET"; case VK_OEM_5: return "BACKSLASH";
        case VK_OEM_6: return "RBRACKET"; case VK_OEM_7: return "APOSTROPHE";
        default: snprintf(name, sizeof(name), "0x%02X", vk); return name;
    }
}

UINT Config::VkFromName(const std::wstring& n) {
    std::wstring s = n;
    std::transform(s.begin(), s.end(), s.begin(), ::towupper);
    if (s.empty()) return 0;
    if (s.size() == 1) {
        wchar_t c = s[0];
        if (c >= L'0' && c <= L'9') return (UINT)(c - L'0' + '0');
        if (c >= L'A' && c <= L'Z') return (UINT)(c - L'A' + 'A');
    }
    if (s.rfind(L"F", 0) == 0 && s.size() >= 2) {
        int f = _wtoi(s.c_str() + 1);
        if (f >= 1 && f <= 24) return (UINT)(VK_F1 + f - 1);
    }
    if (s.rfind(L"NUMPAD", 0) == 0 && s.size() == 7) {
        wchar_t c = s[6];
        if (c >= L'0' && c <= L'9') return (UINT)(VK_NUMPAD0 + (c - L'0'));
    }
    static const struct { const wchar_t* name; UINT vk; } table[] = {
        {L"BACKSPACE", VK_BACK}, {L"TAB", VK_TAB}, {L"ENTER", VK_RETURN}, {L"CAPSLOCK", VK_CAPITAL},
        {L"ESC", VK_ESCAPE}, {L"SPACE", VK_SPACE}, {L"PAGEUP", VK_PRIOR}, {L"PAGEDOWN", VK_NEXT},
        {L"END", VK_END}, {L"HOME", VK_HOME}, {L"LEFT", VK_LEFT}, {L"UP", VK_UP}, {L"RIGHT", VK_RIGHT},
        {L"DOWN", VK_DOWN}, {L"INSERT", VK_INSERT}, {L"DELETE", VK_DELETE}, {L"MULTIPLY", VK_MULTIPLY},
        {L"ADD", VK_ADD}, {L"SUBTRACT", VK_SUBTRACT}, {L"DECIMAL", VK_DECIMAL}, {L"DIVIDE", VK_DIVIDE},
        {L"SEMICOLON", VK_OEM_1}, {L"EQUAL", VK_OEM_PLUS}, {L"COMMA", VK_OEM_COMMA}, {L"MINUS", VK_OEM_MINUS},
        {L"PERIOD", VK_OEM_PERIOD}, {L"SLASH", VK_OEM_2}, {L"GRAVE", VK_OEM_3}, {L"LBRACKET", VK_OEM_4},
        {L"BACKSLASH", VK_OEM_5}, {L"RBRACKET", VK_OEM_6}, {L"APOSTROPHE", VK_OEM_7},
    };
    for (auto& e : table) if (s == e.name) return e.vk;
    if (s.rfind(L"0X", 0) == 0) return (UINT)wcstoul(s.c_str() + 2, nullptr, 16);
    return 0;
}

} // namespace pbzfm
