// Implementation of the PBZFM C API (sdk/pbzfm.h). Everything exported here
// resolves through GetProcAddress by client mods; keep names and signatures
// stable - the required v1 core never changes, new functions are additive
// (versioning policy documented in sdk/pbzfm.h).
#include "pbzfm.h"

#include "common.h"
#include "config.h"
#include "i18n.h"
#include "registry.h"
#include "schema.h"
#include "textures.h"
#include "widgets.h"

#include <imgui.h>
#include <algorithm>
#include <atomic>
#include <cstring>

using namespace pbzfm;

namespace {
// B1: the store was loaded when the config was created, before any control
// existed. Apply the disk value for this key at declaration time, then store
// the item - otherwise every ConfigAdd* default overwrote the player's value.
void AddSchemaItem(ConfigDef* c, SchemaItem&& it) {
    c->ApplyStored(it);
    c->items.push_back(std::move(it));
}
} // namespace

extern "C" {

// M7: the export name is historic ("AbiVersion") and must never change (ABI
// rule); it has always reported PBZFM_API_VERSION, i.e. the framework's API
// version, not the minimum ABI the header requires. PBZFM_GetApiVersion below
// is the honestly-named alias; keep both so old and new clients work.
__declspec(dllexport) int PBZFM_GetAbiVersion(void) {
    return PBZFM_API_VERSION;
}

__declspec(dllexport) int PBZFM_GetApiVersion(void) {
    return PBZFM_API_VERSION;
}

// v5: the RESOLVED UI language ("zh-CN"/"en-US"/"ja-JP"/"ko-KR"). "auto" is a
// config value only - it never reaches Current(), and the table starts at en-US,
// so the result is never NULL and never empty. Clients poll this per frame.
__declspec(dllexport) const char* PBZFM_GetLanguage(void) {
    return g_i18n.Current();
}

__declspec(dllexport) int PBZFM_IsMenuOpen(void) {
    return g_menuOpen.load(std::memory_order_relaxed) ? 1 : 0;
}

// ---- sections & pages ----

__declspec(dllexport) void PBZFM_SetSection(const char* name_utf8) {
    if (!name_utf8) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    RegistryGetOrCreateSection(name_utf8);
}

__declspec(dllexport) void PBZFM_AddSectionItem(const char* label_utf8, PBZFM_RenderFn fn, void* userdata) {
    if (!label_utf8 || !fn) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    Section* s = RegistryCurrentSection();
    if (!s) s = RegistryGetOrCreateSection("?");
    Page p;
    p.label = label_utf8;
    p.fn = fn;
    p.ud = userdata;
    RegistryAddPage(s, p);
}

// ---- section lifecycle (v2) ----

__declspec(dllexport) int PBZFM_RenameSection(const char* old_utf8, const char* new_utf8) {
    return RegistryRenameSection(old_utf8, new_utf8) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_DeleteSection(const char* name_utf8) {
    return RegistryDeleteSection(name_utf8) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_RemoveSectionItem(const char* section_utf8, const char* label_utf8) {
    return RegistryRemovePage(section_utf8, label_utf8) ? 1 : 0;
}

// ---- nested paths (v3) ----

__declspec(dllexport) void PBZFM_SetSectionPath(const char* path_utf8) {
    if (!path_utf8) return;
    RegistryGetOrCreatePath(path_utf8);   // creates missing intermediates + sets current
}

__declspec(dllexport) void PBZFM_AddSectionItemPath(const char* path_utf8, PBZFM_RenderFn fn, void* userdata) {
    if (!path_utf8 || !fn) return;
    // Review H8: lookup, label read and page attach happen inside one registry
    // transaction - a concurrent DeleteSection can no longer free the node
    // between the old two-call sequence.
    RegistryWithPath(path_utf8, [&](Section* s) {
        Page p;
        p.label = s->name;   // the last path segment names the content row
        p.fn = fn;
        p.ud = userdata;
        RegistryAddPage(s, p);
    });
}

__declspec(dllexport) PBZFM_Config PBZFM_ConfigCreatePath(const char* store_utf8, const char* path_utf8) {
    if (!path_utf8) return nullptr;
    ConfigDef* created = nullptr;
    // Review H8: same transaction; the node stays alive for the whole
    // SchemaCreateConfigAt call (page attach + store load included).
    RegistryWithPath(path_utf8, [&](Section* s) {
        created = SchemaCreateConfigAt(s, store_utf8, s->name.c_str());
    });
    return (PBZFM_Config)created;
}

// ---- schema ----

__declspec(dllexport) PBZFM_Config PBZFM_ConfigCreate(const char* store_utf8, const char* page_label_utf8) {
    // Review H8: the whole create (current-section resolve + page attach + store
    // load) runs under the registry lock, so the page cannot become visible
    // half-initialized to the render thread.
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    return (PBZFM_Config)SchemaCreateConfig(store_utf8, page_label_utf8);
}

__declspec(dllexport) void PBZFM_ConfigAddGroup(PBZFM_Config cfg, const char* label_utf8) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !label_utf8) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_GROUP;
    it.label = label_utf8;
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigAddBool(PBZFM_Config cfg, const char* key, const char* label_utf8, int def) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key || !label_utf8) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_BOOL;
    it.key = key;
    it.label = label_utf8;
    it.ival = def ? 1 : 0;
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigAddInt(PBZFM_Config cfg, const char* key, const char* label_utf8,
                                              int def, int mn, int mx) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key || !label_utf8 || mx < mn) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_INT;
    it.key = key;
    it.label = label_utf8;
    it.ival = std::clamp(def, mn, mx);
    it.mn = (float)mn;
    it.mx = (float)mx;
    it.step = 1.f;
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigAddFloat(PBZFM_Config cfg, const char* key, const char* label_utf8,
                                                float def, float mn, float mx, float step, const char* fmt_utf8) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key || !label_utf8 || mx < mn) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_FLOAT;
    it.key = key;
    it.label = label_utf8;
    it.fval = std::clamp(def, mn, mx);
    it.mn = mn;
    it.mx = mx;
    it.step = step > 0.f ? step : 1.f;
    it.fmt = fmt_utf8 ? fmt_utf8 : "%.3f";
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigAddEnum(PBZFM_Config cfg, const char* key, const char* label_utf8,
                                               int def, const char* const* options_utf8, int count) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key || !label_utf8 || !options_utf8 || count <= 0) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_ENUM;
    it.key = key;
    it.label = label_utf8;
    it.mn = 0.f;
    it.mx = (float)(count - 1);
    for (int i = 0; i < count; ++i) {
        if (options_utf8[i]) it.options.emplace_back(options_utf8[i]);
    }
    if (it.options.empty()) return;
    it.ival = std::clamp((long long)def, 0LL, (long long)it.options.size() - 1);
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigAddKey(PBZFM_Config cfg, const char* key, const char* label_utf8, unsigned defVk) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key || !label_utf8) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_KEY;
    it.key = key;
    it.label = label_utf8;
    it.ival = defVk & 0xFFu;
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigAddKeyCombo(PBZFM_Config cfg, const char* key, const char* label_utf8,
                                                   unsigned defVk, unsigned defMods) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key || !label_utf8) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3: same lock the render frame holds
    SchemaItem it;
    it.type = SCH_KEYCOMBO;
    it.key = key;
    it.label = label_utf8;
    it.ival = (long long)((defVk & 0xFFu) | ((defMods & 0xFu) << 8));
    AddSchemaItem(c, std::move(it));
}

__declspec(dllexport) void PBZFM_ConfigOnChange(PBZFM_Config cfg, PBZFM_ChangeFn fn, void* userdata) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c) return;
    // H3: changeFn is read by the render thread's form and by the setters below,
    // so its write takes the same registry lock the frame holds. H5: register the
    // config so the orphan sweep can clear a callback whose mod DLL unloaded.
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    c->changeFn = fn;
    c->changeUd = userdata;
    if (fn) RegistryTrackConfigCallback(c);
}

__declspec(dllexport) void PBZFM_ConfigSave(PBZFM_Config cfg) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c) return;
    // H3: SchemaSaveConfigNow takes the registry lock before walking items,
    // so a mod thread can never mutate the list mid-write.
    SchemaSaveConfigNow(c);
}

#define PBZFM_GETTER(type, name, field)                                              \
    __declspec(dllexport) type PBZFM_##name(PBZFM_Config cfg, const char* key) {     \
        ConfigDef* c = SchemaValidate(cfg);                                          \
        if (!c) return (type)0;                                                      \
        std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   /* H3 */      \
        SchemaItem* it = c->Find(key);                                               \
        return it ? (type)it->field : (type)0;                                       \
    }
PBZFM_GETTER(int, GetBool, ival)
PBZFM_GETTER(float, GetFloat, fval)
PBZFM_GETTER(int, GetInt, ival)
PBZFM_GETTER(int, GetEnum, ival)
#undef PBZFM_GETTER

__declspec(dllexport) unsigned PBZFM_GetKey(PBZFM_Config cfg, const char* key) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key) return 0;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3
    SchemaItem* it = c->Find(key);
    return it ? (unsigned)it->ival & 0xFFu : 0u;   // combos store mods in the high bits
}

__declspec(dllexport) unsigned PBZFM_GetKeyMods(PBZFM_Config cfg, const char* key) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key) return 0;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3
    SchemaItem* it = c->Find(key);
    return it ? ((unsigned)it->ival >> 8) & 0xFu : 0u;
}

#define PBZFM_SETTER(name, type, field, isFloat)                                     \
    __declspec(dllexport) void PBZFM_##name(PBZFM_Config cfg, const char* key, type v) { \
        ConfigDef* c = SchemaValidate(cfg);                                          \
        if (!c || !key) return;                                                      \
        std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   /* H3 */      \
        SchemaItem* it = c->Find(key);                                               \
        if (!it) return;                                                             \
        if (isFloat) it->fval = v; else it->ival = (long long)v;                     \
        c->dirty = true;                                                             \
        c->FireChange(key);                                                          \
    }
__declspec(dllexport) void PBZFM_SetBool(PBZFM_Config cfg, const char* key, int v) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key) { Log("[api] SetBool: invalid config"); return; }
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3
    SchemaItem* it = c->Find(key);
    if (!it) { Log("[api] SetBool: key not found: %s", key); return; }
    it->ival = (long long)v;
    c->dirty = true;
    Log("[api] SetBool %s = %d (firing change)", key, v);
    c->FireChange(key);
}
PBZFM_SETTER(SetFloat, float, fval, true)
PBZFM_SETTER(SetInt, int, ival, false)
PBZFM_SETTER(SetEnum, int, ival, false)
PBZFM_SETTER(SetKey, unsigned, ival, false)
#undef PBZFM_SETTER

__declspec(dllexport) void PBZFM_SetKeyCombo(PBZFM_Config cfg, const char* key, unsigned vk, unsigned mods) {
    ConfigDef* c = SchemaValidate(cfg);
    if (!c || !key) return;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());   // H3
    SchemaItem* it = c->Find(key);
    if (!it || it->type != SCH_KEYCOMBO) return;
    it->ival = (long long)((vk & 0xFFu) | ((mods & 0xFu) << 8));
    c->dirty = true;
    c->FireChange(key);
}

__declspec(dllexport) int PBZFM_KeyName(unsigned vk, unsigned mods, char* buf, int bufLen) {
    if (!buf || bufLen <= 0) return 0;
    std::string name = Config::KeyModsToString(vk, mods);
    int len = (int)name.size();
    if (len >= bufLen) {
        // L6: keep the truncating behaviour already promised to compiled mods
        // (signature and return value unchanged) but say so, throttled, so the
        // caller can notice a too-small buffer instead of silently showing a
        // chopped name.
        static std::atomic<DWORD> lastWarn{ 0 };
        DWORD now = GetTickCount();
        DWORD seen = lastWarn.load(std::memory_order_relaxed);
        if (now - seen >= 5000 && lastWarn.compare_exchange_strong(seen, now))
            Log("[api] WARNING: PBZFM_KeyName buffer too small (%d < %d) - name truncated",
                bufLen, len + 1);
        len = bufLen - 1;
    }
    memcpy(buf, name.data(), (size_t)len);
    buf[len] = 0;
    return len;
}

// ---- hotkeys ----

__declspec(dllexport) void PBZFM_AddHotkey(unsigned vk, PBZFM_HotkeyFn fn, void* userdata) {
    RegistryAddHotkey(vk, 0, fn, userdata);   // id unused by the v1 entry point
}

__declspec(dllexport) int PBZFM_AddHotkeyEx(unsigned vk, unsigned mods, PBZFM_HotkeyFn fn, void* userdata) {
    return RegistryAddHotkey(vk, mods, fn, userdata);
}

__declspec(dllexport) void PBZFM_RemoveHotkey(int id) {
    RegistryRemoveHotkey(id);
}

// ---- menu events (v2) ----

__declspec(dllexport) int PBZFM_OnMenuEvent(PBZFM_MenuEventFn fn, void* userdata) {
    return RegistryAddMenuEvent(fn, userdata);
}

__declspec(dllexport) void PBZFM_RemoveMenuEvent(int id) {
    RegistryRemoveMenuEvent(id);
}

// ---- widget API ----

__declspec(dllexport) void PBZFM_Text(const char* utf8) {
    ImGui::TextUnformatted(utf8 ? utf8 : "");
}

__declspec(dllexport) void PBZFM_TextDisabled(const char* utf8) {
    ImGui::TextDisabled("%s", utf8 ? utf8 : "");
}

__declspec(dllexport) void PBZFM_Separator(void) {
    ImGui::Separator();
}

__declspec(dllexport) void PBZFM_SameLine(void) {
    ImGui::SameLine();
}

__declspec(dllexport) int PBZFM_Button(const char* utf8) {
    return ImGui::Button(utf8 ? utf8 : "") ? 1 : 0;
}

__declspec(dllexport) int PBZFM_Checkbox(const char* utf8, int* v) {
    if (!utf8 || !v) return 0;
    // v0.7.0: same pill switch the framework's own pages use. dt comes from the
    // live frame so the knob eases exactly like the framework's own pages.
    bool b = *v != 0;
    bool changed = widgets::Switch(utf8, &b, ImGui::GetIO().DeltaTime);
    *v = b ? 1 : 0;
    return changed ? 1 : 0;
}

__declspec(dllexport) int PBZFM_SliderFloat(const char* utf8, float* v, float mn, float mx, const char* fmt_utf8) {
    if (!utf8 || !v) return 0;
    return widgets::SliderFloat(utf8, v, mn, mx, fmt_utf8 ? fmt_utf8 : "%.3f", 0.0f) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_SliderInt(const char* utf8, int* v, int mn, int mx) {
    if (!utf8 || !v) return 0;
    return widgets::SliderInt(utf8, v, mn, mx, 0.0f) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_SliderFloatEx(const char* utf8, float* v, float mn, float mx,
                                               const char* fmt_utf8, int flags) {
    if (!utf8 || !v) return 0;
    // v4 mod API: the styled slider with ImGuiSliderFlags bits (mod pages need
    // ImGuiSliderFlags_Logarithmic for wide-range fields like focus distance).
    return widgets::SliderFloatEx(utf8, v, mn, mx, fmt_utf8 ? fmt_utf8 : "%.3f",
                                  flags, ImGui::GetIO().DeltaTime) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_Combo(const char* utf8, int* idx, const char* const* items_utf8, int count) {
    if (!utf8 || !idx || !items_utf8 || count <= 0) return 0;
    // v0.7.0: framework-styled dropdown (label inside, gold caret, cinnabar
    // accent on the selected row); semantics unchanged (in/out index).
    const int sel = widgets::Combo(utf8, *idx, items_utf8, count);
    if (sel == *idx) return 0;
    *idx = sel;
    return 1;
}

__declspec(dllexport) int PBZFM_InputText(const char* utf8, char* buf, unsigned bufSize) {
    if (!utf8 || !buf || bufSize == 0) return 0;
    return ImGui::InputText(utf8, buf, bufSize) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_CollapsingHeader(const char* utf8) {
    if (!utf8) return 0;
    return ImGui::CollapsingHeader(utf8) ? 1 : 0;
}

__declspec(dllexport) int PBZFM_Selectable(const char* utf8, int selected) {
    if (!utf8) return 0;
    return ImGui::Selectable(utf8, selected != 0) ? 1 : 0;
}

__declspec(dllexport) void PBZFM_ProgressBar(float fraction, float width, const char* overlay_utf8) {
    widgets::ProgressBar(fraction, width, overlay_utf8);
}

__declspec(dllexport) int PBZFM_ColorEdit3(const char* utf8, float rgb[3]) {
    if (!utf8 || !rgb) return 0;
    return ImGui::ColorEdit3(utf8, rgb) ? 1 : 0;
}

__declspec(dllexport) void PBZFM_LastItemRect(float out_xyxy[4]) {
    if (!out_xyxy) return;
    ImVec2 a = ImGui::GetItemRectMin();
    ImVec2 b = ImGui::GetItemRectMax();
    out_xyxy[0] = a.x;
    out_xyxy[1] = a.y;
    out_xyxy[2] = b.x;
    out_xyxy[3] = b.y;
}

// ---- textures (v2) ----

__declspec(dllexport) void* PBZFM_LoadTexture(const char* path_utf8) {
    return TexturesLoad(path_utf8);
}

__declspec(dllexport) void PBZFM_DisposeTexture(void* texture) {
    TexturesDispose(texture);
}

__declspec(dllexport) void PBZFM_Image(void* texture, float w, float h) {
    TexturesDraw(texture, w, h);   // draws nothing until the upload lands
}

__declspec(dllexport) void* PBZFM_GetImGuiContext(void) {
    return ImGui::GetCurrentContext();
}

// ---- framework info ----

__declspec(dllexport) const char* PBZFM_Version(void) {
    return pbzfm::kVersion;
}

// ---- automation helpers (menu geometry, overlay-client pixels) ----

__declspec(dllexport) int PBZFM_GetSectionCount(void) {
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    return (int)RegistrySections().size();
}

__declspec(dllexport) int PBZFM_GetSectionNameUtf8(int index, char* buf, int bufLen) {
    if (!buf || bufLen <= 0) return 0;
    std::lock_guard<std::recursive_mutex> lock(RegistryMutex());
    if (index < 0 || index >= (int)RegistrySections().size()) return 0;
    const std::string& n = RegistrySections()[index]->name;
    int len = (int)n.size();
    if (len >= bufLen) len = bufLen - 1;
    memcpy(buf, n.data(), (size_t)len);
    buf[len] = 0;
    return len;
}

__declspec(dllexport) int PBZFM_GetSectionRect(int index, float out_xyxy[4]) {
    if (!out_xyxy) return 0;
    return RegistryGetSectionRect(index, out_xyxy);
}

__declspec(dllexport) int PBZFM_GetLastSchemaItemRect(float out_xyxy[4]) {
    return SchemaGetLastItemRect(out_xyxy);
}

} // extern "C"
