// framework_test: device-free unit coverage for the framework's pure logic.
// Everything here runs without the overlay, D3D11 or a game window: api.cpp /
// registry.cpp / schema.cpp / config.cpp / input.cpp / files.cpp are compiled
// in, and the DLL entry's paths, logging and subsystems are stubbed by
// framework_test_stubs.cpp. Each test names the review item it guards.
#include <windows.h>

#include <imgui.h>
#include <imgui_internal.h>   // ImGuiContext (CreateContext/DestroyContext)

#include "common.h"
#include "config.h"
#include "engine_port.h"
#include "i18n.h"
#include "input.h"
#include "paths.h"
#include "pbzfm.h"
#include "registry.h"
#include "texture_slots.h"
#include "widgets.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void Run(const char* name, void (*fn)());

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::printf("[fail] %s:%d: %s\n", __FUNCTION__, __LINE__, #cond);     \
            ++g_failures;                                                         \
        }                                                                         \
    } while (0)

std::wstring StorePath(const char* store) {
    const size_t n = std::strlen(store);
    // 0.7.0: stores live under the user state dir (pinned to the test root in
    // main(); see paths.h). This must mirror schema.cpp's StorePath().
    return pbzfm::UserStateDir() +
           (std::wstring(L"\\data\\") + std::wstring(store, store + n) + L".json");
}

// Best-effort cleanup only: tests start by writing a known store body, so a
// leftover from an earlier run can never leak into the assertions. (Some
// sandboxed/redirected file systems report delete success while keeping the
// name around, so we do not assert on the delete itself.)
void RemoveStore(const char* store) {
    DeleteFileW(StorePath(store).c_str());
}

bool WriteUtf8(const std::wstring& path, const std::string& text) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return false;
    const bool ok = text.empty() || fwrite(text.data(), 1, text.size(), f) == text.size();
    fclose(f);
    return ok;
}

std::string ReadUtf8(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
    std::string out;
    char buf[512];
    size_t rd;
    while ((rd = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, rd);
    fclose(f);
    return out;
}

// ---- H4: texture slot table (handle packing / generation / retry) ----
struct StubTex {
    std::string pathKey;
    bool failed = false;   // textures.cpp marks failed loads and releases the slot
};

// H4: a stale handle is ignored instead of dereferenced, and releasing a failed
// entry drops it from the path map so the next Load retries with a fresh
// generation (what a device-backed run would do after an upload failure).
void TestTextureSlots() {
    using pbzfm::MakeTextureHandle;
    using pbzfm::TextureSlotTable;

    TextureSlotTable<StubTex> t;
    CHECK(t.Lookup(nullptr) == nullptr);
    CHECK(t.Lookup((void*)MakeTextureHandle(0, 7)) == nullptr);   // no slot allocated yet

    StubTex* a = nullptr;
    const unsigned ia = t.Acquire(a);
    a->pathKey = "tex/a";
    t.byPath["tex/a"] = ia;
    void* ha = (void*)MakeTextureHandle(ia, t.slots[ia].generation);
    CHECK(ia == 0);
    CHECK(t.Lookup(ha) == a);
    CHECK(t.Lookup((void*)MakeTextureHandle(ia, t.slots[ia].generation + 100)) == nullptr);

    StubTex* b = nullptr;
    const unsigned ib = t.Acquire(b);
    b->pathKey = "tex/b";
    t.byPath["tex/b"] = ib;
    void* hb = (void*)MakeTextureHandle(ib, t.slots[ib].generation);
    CHECK(ib == 1);
    CHECK(t.Lookup(hb) == b);

    // Dispose/failure path: the handle goes stale, the path entry disappears.
    t.Release(ia);
    CHECK(t.Lookup(ha) == nullptr);
    CHECK(t.byPath.find("tex/a") == t.byPath.end());
    CHECK(t.Lookup(hb) == b);   // other slots untouched

    // Retry: the freed slot is reused, the generation bump keeps old handles dead.
    StubTex* a2 = nullptr;
    const unsigned ia2 = t.Acquire(a2);
    a2->pathKey = "tex/a";
    t.byPath["tex/a"] = ia2;
    void* ha2 = (void*)MakeTextureHandle(ia2, t.slots[ia2].generation);
    CHECK(ia2 == ia);
    CHECK(ha2 != ha);
    CHECK(t.Lookup(ha) == nullptr);
    CHECK(t.Lookup(ha2) == a2);
}

// ---- H8 / SplitPath: '/'-separated escaped paths ----
// H8: "A\/B" keeps a literal slash in one segment, "C\\D" a literal backslash;
// RegistryPathOf must round-trip the escaped form and FindPath must find it.
void TestPathEscaping() {
    using namespace pbzfm;

    Section* slash = RegistryGetOrCreatePath("Esc/A\\/B");
    CHECK(slash && slash->name == "A/B");
    CHECK(slash && RegistryPathOf(slash) == "Esc/A\\/B");
    CHECK(RegistryFindPath("Esc/A\\/B") == slash);

    Section* backslash = RegistryGetOrCreatePath("Esc/C\\\\D");
    CHECK(backslash && backslash->name == "C\\D");
    CHECK(backslash && RegistryPathOf(backslash) == "Esc/C\\\\D");
    CHECK(RegistryFindPath("Esc/C\\\\D") == backslash);

    Section* leaf = RegistryGetOrCreatePath("Esc/Deep/Leaf");
    CHECK(leaf && RegistryPathOf(leaf) == "Esc/Deep/Leaf");
    CHECK(RegistryFindPath("Esc/Deep/Leaf") == leaf);
    CHECK(RegistryFindPath("Esc/Missing") == nullptr);
}

// ---- H8: node lifetime across concurrent delete ----
// H8: RegistryWithPath must keep the node alive for the whole work callback
// while another thread deletes/recreates the same path. The single recursive
// lock is the guard; a UAF here would crash or corrupt the name we read.
void TestRegistryConcurrency() {
    using namespace pbzfm;

    std::atomic<int> ready{ 0 };
    std::atomic<bool> go{ false };
    std::atomic<int> workRuns{ 0 };
    constexpr int kIter = 1500;

    std::thread worker([&] {
        ready.fetch_add(1);
        while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
        for (int i = 0; i < kIter; ++i) {
            RegistryWithPath("Stress/Live", [&](Section* s) {
                Page p;
                p.label = "row";
                RegistryAddPage(s, p);          // touches the node under the lock
                (void)s->name.size();           // reads the node that may be deleted
                ++workRuns;
            });
        }
    });
    std::thread deleter([&] {
        ready.fetch_add(1);
        while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
        for (int i = 0; i < kIter; ++i) RegistryDeleteSection("Stress/Live");
    });
    while (ready.load(std::memory_order_acquire) != 2) std::this_thread::yield();
    go.store(true, std::memory_order_release);
    worker.join();
    deleter.join();

    CHECK(workRuns == kIter);
    Section* s = RegistryFindPath("Stress/Live");
    CHECK(!s || RegistryPathOf(s) == "Stress/Live");
}

// ---- H6 / L1 / L5: hotkey queue ----
std::vector<unsigned> g_fired;
void RecordFired(void* ud) { g_fired.push_back(*(const unsigned*)ud); }

// H6: the hook-side queue caps at 32 and drops NEW presses (oldest first);
// L5: unregistering a chord clears its held bit, so re-registering it fires on
// the very next press instead of swallowing it.
void TestHotkeyQueue() {
    using namespace pbzfm;

    RegistryClearModCallbacks();
    RegistryFlushQueuedHotkeys();
    g_fired.clear();

    unsigned vks[40];
    for (int i = 0; i < 26; ++i) vks[i] = (unsigned)('A' + i);
    for (int i = 0; i < 10; ++i) vks[26 + i] = (unsigned)('0' + i);
    for (int i = 0; i < 4; ++i) vks[36 + i] = (unsigned)(VK_F1 + i);
    int ids[40];
    for (int i = 0; i < 40; ++i) ids[i] = RegistryAddHotkey(vks[i], 0, RecordFired, &vks[i]);
    for (int i = 0; i < 40; ++i) CHECK(ids[i] != 0 && RegistryQueueHotkey(vks[i], false, 0));
    RegistryFlushQueuedHotkeys();
    CHECK(g_fired.size() == 32);                    // cap
    for (size_t i = 0; i < g_fired.size(); ++i) CHECK(g_fired[i] == vks[i]);   // drop-newest keeps the first 32
    for (int i = 0; i < 40; ++i) RegistryQueueHotkey(vks[i], true, 0);         // release held chords
    RegistryFlushQueuedHotkeys();
    for (int i = 0; i < 40; ++i) CHECK(RegistryRemoveHotkey(ids[i]));

    // L5 queue flavor: remove -> re-register, first press fires again.
    g_fired.clear();
    const unsigned vk = VK_F10;
    const int id = RegistryAddHotkey(vk, 0, RecordFired, (void*)&vk);
    CHECK(id != 0);
    CHECK(RegistryQueueHotkey(vk, false, 0));
    RegistryFlushQueuedHotkeys();
    CHECK(g_fired.size() == 1);
    CHECK(RegistryRemoveHotkey(id));
    CHECK(!RegistryQueueHotkey(vk, false, 0));       // no owner: dropped and down bit cleared
    const int id2 = RegistryAddHotkey(vk, 0, RecordFired, (void*)&vk);
    CHECK(id2 != 0 && RegistryQueueHotkey(vk, false, 0));
    RegistryFlushQueuedHotkeys();
    CHECK(g_fired.size() == 2);
    RegistryRemoveHotkey(id2);
}

// ---- H5: module-alive probe ----
int g_liveHotkeyCalls = 0;
void LiveRender(void*) {}
void LiveHotkey(void*) { ++g_liveHotkeyCalls; }

// H5: a page/hotkey entry point in a mapped module is kept, a fake address that
// belongs to no module is cleared. No FreeLibrary is involved - the probe only
// asks the loader which module (if any) owns the address.
void TestPurgeOrphaned() {
    using namespace pbzfm;

    PBZFM_RenderFn deadRender = (PBZFM_RenderFn)(UINT_PTR)0x1000;   // in no module
    Section* s = RegistryGetOrCreatePath("Purge/Pages");
    Page keep;
    keep.label = "keep";
    keep.fn = &LiveRender;
    Page dead;
    dead.label = "dead";
    dead.fn = deadRender;
    RegistryAddPage(s, keep);
    RegistryAddPage(s, dead);

    const int deadId = RegistryAddHotkey(VK_F5, 0, (PBZFM_HotkeyFn)deadRender, nullptr);
    g_liveHotkeyCalls = 0;
    const int liveId = RegistryAddHotkey(VK_F6, 0, &LiveHotkey, nullptr);

    RegistryPurgeOrphanedCallbacks();

    CHECK(s->pages.size() == 2);
    CHECK(s->pages[0].fn == &LiveRender);
    CHECK(s->pages[1].fn == nullptr);
    CHECK(!RegistryDispatchHotkey(VK_F5, false, 0));   // dead hotkey erased
    CHECK(RegistryDispatchHotkey(VK_F6, false, 0));    // live hotkey retained
    CHECK(g_liveHotkeyCalls == 1);
    CHECK(RegistryDispatchHotkey(VK_F6, true, 0));

    RegistryRemoveHotkey(deadId);   // already purged: returns false, harmless
    RegistryRemoveHotkey(liveId);
}

// ---- B1: two-phase persistence ----
// B1: at control creation the value already on disk must win over the declared
// default (the store was loaded before any item existed).
void TestSchemaB1() {
    RemoveStore("b1_store");
    CHECK(WriteUtf8(StorePath("b1_store"), "{\"fov\": 90, \"freeze\": true}"));

    PBZFM_SetSection("TestApi/B1");
    PBZFM_Config cfg = PBZFM_ConfigCreate("b1_store", "B1 page");
    CHECK(cfg != nullptr);
    if (!cfg) return;
    PBZFM_ConfigAddFloat(cfg, "fov", "FOV", 70.0f, 30.0f, 120.0f, 1.0f, "%.1f");
    PBZFM_ConfigAddBool(cfg, "freeze", "Freeze", 0);
    CHECK(PBZFM_GetFloat(cfg, "fov") == 90.0f);
    CHECK(PBZFM_GetBool(cfg, "freeze") == 1);

    PBZFM_SetFloat(cfg, "fov", 100.0f);
    PBZFM_SetBool(cfg, "freeze", 0);
    PBZFM_ConfigSave(cfg);

    PBZFM_SetSection("TestApi/B1b");
    PBZFM_Config again = PBZFM_ConfigCreate("b1_store", "B1 reload");
    CHECK(again != nullptr);
    if (!again) return;
    PBZFM_ConfigAddFloat(again, "fov", "FOV", 70.0f, 30.0f, 120.0f, 1.0f, "%.1f");
    PBZFM_ConfigAddBool(again, "freeze", "Freeze", 0);
    CHECK(PBZFM_GetFloat(again, "fov") == 100.0f);
    CHECK(PBZFM_GetBool(again, "freeze") == 0);
    RemoveStore("b1_store");
}

// ---- M2: JSON key escaping ----
// M2: keys containing a quote, a backslash, control bytes or newlines must be
// escaped on write so the store stays parseable and Load returns them intact.
void TestSchemaKeyEscaping() {
    RemoveStore("esc_store");
    CHECK(WriteUtf8(StorePath("esc_store"), "{}"));   // known-empty store, ignores leftovers
    const char* keys[] = { "q\"uote", "back\\slash", "line\nbreak", "tab\tkey", "ctrl\x01key" };
    const int n = (int)(sizeof(keys) / sizeof(keys[0]));

    PBZFM_SetSection("TestApi/Esc");
    PBZFM_Config cfg = PBZFM_ConfigCreate("esc_store", "Escape");
    CHECK(cfg != nullptr);
    if (!cfg) return;
    for (int i = 0; i < n; ++i) {
        PBZFM_ConfigAddInt(cfg, keys[i], "k", i, 0, 10);
        PBZFM_SetInt(cfg, keys[i], i + 1);
    }
    PBZFM_ConfigSave(cfg);

    const std::string text = ReadUtf8(StorePath("esc_store"));
    CHECK(text.find("q\\\"uote") != std::string::npos);
    CHECK(text.find("back\\\\slash") != std::string::npos);
    CHECK(text.find("line\\nbreak") != std::string::npos);
    CHECK(text.find("tab\\tkey") != std::string::npos);
    CHECK(text.find("ctrl\\u0001key") != std::string::npos);
    CHECK(text.find('\n') != std::string::npos);   // the record separator survives

    PBZFM_SetSection("TestApi/Esc2");
    PBZFM_Config again = PBZFM_ConfigCreate("esc_store", "Escape reload");
    CHECK(again != nullptr);
    if (!again) return;
    for (int i = 0; i < n; ++i) PBZFM_ConfigAddInt(again, keys[i], "k", i, 0, 10);
    for (int i = 0; i < n; ++i) CHECK(PBZFM_GetInt(again, keys[i]) == i + 1);
    RemoveStore("esc_store");
}

// ---- key combo codec: vk | (mods << 8) ----
// vk | mods<<8: the packed value stored for key combos must give back the exact
// vk and PBZFM_MOD_* bits, including the full 8-bit vk range.
void TestKeyCodec() {
    PBZFM_SetSection("TestApi/Key");
    PBZFM_Config cfg = PBZFM_ConfigCreate("key_store", "Keys");
    CHECK(cfg != nullptr);
    if (!cfg) return;

    PBZFM_ConfigAddKeyCombo(cfg, "hk", "Hotkey", 'P', PBZFM_MOD_CTRL);
    CHECK(PBZFM_GetKey(cfg, "hk") == 'P');
    CHECK(PBZFM_GetKeyMods(cfg, "hk") == PBZFM_MOD_CTRL);

    const unsigned allMods = PBZFM_MOD_CTRL | PBZFM_MOD_SHIFT | PBZFM_MOD_ALT;
    PBZFM_SetKeyCombo(cfg, "hk", VK_F1, allMods);
    CHECK(PBZFM_GetKey(cfg, "hk") == VK_F1);
    CHECK(PBZFM_GetKeyMods(cfg, "hk") == allMods);

    // 0x9A | (0xF << 8) = 0xF9A: both halves survive.
    PBZFM_SetKeyCombo(cfg, "hk", 0x9A, allMods | PBZFM_MOD_WIN);
    CHECK(PBZFM_GetKey(cfg, "hk") == 0x9A);
    CHECK(PBZFM_GetKeyMods(cfg, "hk") == 0xF);

    CHECK(pbzfm::Config::KeyModsToString(VK_F1, allMods) == "Ctrl+Shift+Alt+F1");
    CHECK(pbzfm::Config::VkFromName(L"NUMPAD4") == VK_NUMPAD4);
    CHECK(std::string(pbzfm::Config::VkName(VK_F8)) == "F8");
    CHECK(pbzfm::Config::VkFromName(L"0x9A") == 0x9A);
}

// ---- L1: input queue eviction policy ----
// L1: a full input queue must shed Move motion before any key edge, and a
// key-up edge must never be dropped (ImGui would otherwise keep the key held).
void TestInputQueueEviction() {
    using namespace pbzfm;

    InputEvent e{};
    while (InputPop(&e)) {}
    InputResetDropStats();

    // Ten key-downs, then a Move in the middle, then the rest: the queue fills.
    // A plain drop-oldest would lose key 0; the L1 policy must lose the Move.
    for (int i = 0; i < 10; ++i) {
        InputEvent k{};
        k.type = InputEvent::Key;
        k.key = (ImGuiKey)i;
        k.down = true;
        InputPushEvent(k);
    }
    InputEvent mv{};
    mv.type = InputEvent::Move;
    mv.wx = 10.0f;
    mv.wy = 20.0f;
    InputPushEvent(mv);
    for (int i = 0; i < 245; ++i) {
        InputEvent k{};
        k.type = InputEvent::Key;
        k.key = (ImGuiKey)(100 + i);
        k.down = true;
        InputPushEvent(k);
    }
    {
        InputEvent k{};
        k.type = InputEvent::Key;
        k.key = (ImGuiKey)999;
        k.down = true;
        InputPushEvent(k);   // full: evicts the Move, keeps every key edge
    }
    int moves = 0, keys = 0, lowKeys = 0;
    while (InputPop(&e)) {
        if (e.type == InputEvent::Move) ++moves;
        else if (e.type == InputEvent::Key) {
            ++keys;
            if ((int)e.key >= 0 && (int)e.key < 10) ++lowKeys;
        }
    }
    CHECK(moves == 0);
    CHECK(keys == 256);
    CHECK(lowKeys == 10);   // drop-oldest would have eaten key 0

    // 256 key-up edges, then one more up: no Move/Wheel/down candidate exists,
    // so the oldest up-edge is dropped and the newest one is kept.
    for (int i = 0; i < 256; ++i) {
        InputEvent k{};
        k.type = InputEvent::Key;
        k.key = i;
        k.down = false;
        InputPushEvent(k);
    }
    {
        InputEvent k{};
        k.type = InputEvent::Key;
        k.key = 999;
        k.down = false;
        InputPushEvent(k);
    }
    bool sawNewest = false, sawOldest = false;
    int ups = 0;
    while (InputPop(&e)) {
        if (e.type != InputEvent::Key || e.down) continue;
        ++ups;
        if (e.key == 999) sawNewest = true;
        if (e.key == 0) sawOldest = true;
    }
    CHECK(ups == 256);
    CHECK(sawNewest);
    CHECK(!sawOldest);
    InputResetDropStats();
}

// 菜单文本通道：钩子把按键吞在输入法之前，菜单要自己产出布局字符（等价于
// imgui_impl_win32 转发 WM_CHAR），否则 InputText 永远收不到键入、输入法也
// 切不到英文。锁死 VK->字符 的基本语义与队列路径。
void TestTextChannel() {
    using namespace pbzfm;

    wchar_t out[2]{};
    // 字母：无修饰 -> 小写，Shift -> 大写（布局为系统默认/中文拼音时同样成立）。
    CHECK(VkToChars('A', 0x1E, 0, out) == 1 && out[0] == L'a');
    CHECK(VkToChars('A', 0x1E, 0x2u, out) == 1 && out[0] == L'A');
    // Shift+1 -> 产出一个非 '1' 的符号（US/拼音布局都是 '!'）。
    CHECK(VkToChars('1', 0x02, 0x2u, out) == 1 && out[0] != L'1');
    // Ctrl 是快捷键语义，不是文本。
    CHECK(VkToChars('A', 0x1E, 0x1u, out) == 0);
    // Esc/Enter 产出控制字符，必须被丢弃（走 Key 事件）。
    CHECK(VkToChars(VK_ESCAPE, 0x01, 0, out) == 0);
    CHECK(VkToChars(VK_RETURN, 0x1C, 0, out) == 0);
    // 空格是合法文本。
    CHECK(VkToChars(VK_SPACE, 0x39, 0, out) == 1 && out[0] == L' ');

    // 队列路径：InputPushCharWchar 产出 Char 事件，控制字符被拒。
    InputEvent e{};
    while (InputPop(&e)) {}
    InputPushCharWchar(L'x');
    CHECK(InputPop(&e) && e.type == InputEvent::Char && e.wch[0] == L'x' && e.wch[1] == 0);
    InputPushCharWchar(L'\t');
    CHECK(!InputPop(&e));
}

// 方案 C：后端策略是纯判定，必须在单测里锁死——它决定「装不装全局钩子」，
// 判错一次就会把系统输入流重新污染回去。
void TestInputBackendPolicy() {
    using namespace pbzfm;

    CHECK(InputModeFromString(nullptr) == InputMode::Auto);
    CHECK(InputModeFromString("") == InputMode::Auto);
    CHECK(InputModeFromString("auto") == InputMode::Auto);
    CHECK(InputModeFromString("AUTO") == InputMode::Auto);
    CHECK(InputModeFromString("engine") == InputMode::Engine);
    CHECK(InputModeFromString("ue4ss") == InputMode::Engine);
    CHECK(InputModeFromString("os") == InputMode::Os);
    CHECK(InputModeFromString("hook") == InputMode::Os);
    CHECK(InputModeFromString("garbage") == InputMode::Auto);   // 未知值不能静默变成 os

    CHECK(std::string(InputModeName(InputMode::Auto)) == "auto");
    CHECK(std::string(InputModeName(InputMode::Engine)) == "engine");
    CHECK(std::string(InputModeName(InputMode::Os)) == "os");

    // auto：引擎就绪才用引擎；显式 os 永远走钩子；显式 engine 不就绪时回退 os。
    CHECK(ResolveInputBackend(InputMode::Auto, true) == InputBackend::Engine);
    CHECK(ResolveInputBackend(InputMode::Auto, false) == InputBackend::Os);
    CHECK(ResolveInputBackend(InputMode::Engine, true) == InputBackend::Engine);
    CHECK(ResolveInputBackend(InputMode::Engine, false) == InputBackend::Os);
    CHECK(ResolveInputBackend(InputMode::Os, true) == InputBackend::Os);
    CHECK(ResolveInputBackend(InputMode::Os, false) == InputBackend::Os);

    // 本测试构建没有引擎后端（PBZFM_ENGINE_PORT=OFF）：auto/os 必须落回 OS 钩子。
    CHECK(!EnginePortActive());
    CHECK(!EnginePortInit(InputMode::Auto));
    CHECK(!EnginePortActive());
    CHECK(!EnginePortInit(InputMode::Engine));   // 显式 engine 也不许假装成功
    CHECK(!EnginePortActive());
    CHECK(EnginePortUnavailableReason() != nullptr && EnginePortUnavailableReason()[0] != 0);
    EnginePortShutdown();
    CHECK(!EnginePortActive());
    // 未激活时转发是空操作，不能崩。
    EnginePortSetMenuOpen(true);
    EnginePortSetMenuOpen(false);
}

// input_mode 必须能从 ini 读回、并被写回（否则玩家改不了后端）。
void TestInputModeConfig() {
    const std::wstring path = pbzfm::RootFile(L"data/input_mode_test.ini");
    DeleteFileW(path.c_str());

    pbzfm::Config def;
    CHECK(def.inputMode == "auto");
    CHECK(!def.captureExclude);
    CHECK(def.SaveDelta(path, pbzfm::Config{}));
    {
        pbzfm::Config back;
        CHECK(back.Load(path));
        CHECK(back.inputMode == "auto");
    }

    // 磁盘上写成 engine 后必须读回 engine。
    const std::string text = "; cfg\n\n[framework]\ninput_mode = engine\ntoggle_key = F8\ncapture_exclude = true\n";
    CHECK(pbzfm::WriteFileAtomic(path, text));
    {
        pbzfm::Config back;
        CHECK(back.Load(path));
        CHECK(back.inputMode == "engine");
        CHECK(back.captureExclude);
    }

    // 0.8.3: the opt-in capture-exclusion flag round-trips through the delta
    // writer too (default false, so a fresh config carries no key).
    pbzfm::Config on;
    on.captureExclude = true;
    CHECK(on.SaveDelta(path, pbzfm::Config{}));
    {
        pbzfm::Config back;
        CHECK(back.Load(path));
        CHECK(back.captureExclude);
    }
    DeleteFileW(path.c_str());
}

// ---- 0.7.0: [ui] panel rect + [session] last-selection round trip ----
// The menu restores its panel rect and opened page from these keys; the rect
// is stored as fractions of the game window's client area (v0.7.0), a
// half-written rect must fall back to "never adjusted" (layout defaults), and
// a fresh config must keep the panel keys out of the file entirely.
void TestUiSessionConfig() {
    const std::wstring ini = pbzfm::UserStateFile(L"ui_session_test.ini");
    DeleteFileW(ini.c_str());

    pbzfm::Config live;
    live.panelX = 0.05f; live.panelY = 0.10f; live.panelW = 0.60f; live.panelH = 0.75f;
    live.fontFile = "NotoSansSC";
    live.fontSize = 21.0f;
    live.lastSection = "PBZPhotoMode/LOOK";
    live.lastPage = 1;
    live.lastSettings = false;
    CHECK(live.SaveDelta(ini, pbzfm::Config{}));
    {
        pbzfm::Config back;
        CHECK(back.Load(ini));
        CHECK(back.panelX == 0.05f && back.panelY == 0.10f);
        CHECK(back.panelW == 0.60f && back.panelH == 0.75f);
        CHECK(back.fontFile == "NotoSansSC");
        CHECK(back.fontSize == 21.0f);
        CHECK(back.lastSection == "PBZPhotoMode/LOOK");
        CHECK(back.lastPage == 1);
        CHECK(!back.lastSettings);
    }

    // lastSettings = true must survive so the settings page can be restored
    pbzfm::Config live2;
    live2.panelX = 0.02f; live2.panelY = 0.03f; live2.panelW = 0.80f; live2.panelH = 0.60f;
    live2.lastSettings = true;
    CHECK(live2.SaveDelta(ini, pbzfm::Config{}));
    {
        pbzfm::Config back;
        CHECK(back.Load(ini));
        CHECK(back.lastSettings);
        CHECK(back.panelW == 0.80f);
    }

    // an out-of-range font size is clamped back into the slider's range
    {
        const std::string big =
            "[ui]\nfont_size = 40\n\n";
        CHECK(pbzfm::WriteFileAtomic(ini, big));
        pbzfm::Config back;
        CHECK(back.Load(ini));
        CHECK(back.fontSize == 26.0f);
    }

    // a rect missing one component is dropped wholesale; a negative page is 0
    const std::string half =
        "[ui]\npanel_x = 0.10\npanel_y = 0.20\npanel_w = 0.50\n\n[session]\nlast_page = -3\n";
    CHECK(pbzfm::WriteFileAtomic(ini, half));
    {
        pbzfm::Config back;
        CHECK(back.Load(ini));
        CHECK(back.panelW == 0.0f && back.panelH == 0.0f && back.panelX == -1.0f);
        CHECK(back.lastPage == 0);
    }

    // never-adjusted config: a delta of nothing carries no panel keys and no
    // [session] section at all (0.7.6 stores only non-default keys).
    DeleteFileW(ini.c_str());
    pbzfm::Config fresh;
    CHECK(fresh.SaveDelta(ini, pbzfm::Config{}));
    const std::string clean = ReadUtf8(ini);
    CHECK(clean.find("panel_x") == std::string::npos);
    CHECK(clean.find("[session]") == std::string::npos);
    DeleteFileW(ini.c_str());
}

// ---- 0.7.0: RegistryPathPrefixes (escaped path -> escaped prefixes) ----
// The menu expands the tree along the restored selection using these.
void TestPathPrefixes() {
    using namespace pbzfm;
    const std::vector<std::string> p = RegistryPathPrefixes("A/B\\/C");
    CHECK(p.size() == 2);
    CHECK(p[0] == "A");
    CHECK(p[1] == "A/B\\/C");
    CHECK(RegistryPathPrefixes("").empty());
    CHECK(RegistryPathPrefixes("Solo").size() == 1);
    CHECK(RegistryPathPrefixes("Solo")[0] == "Solo");
}

// ---- 0.7.0: schema store migration out of the mod folder ----
// A store that still lives beside the mod (pre-0.7.0 layout, Vortex-managed)
// must be adopted into the user state dir once; the legacy file stays in place
// (the mod folder is never written to, not even a delete).
void TestStoreMigration() {
    const std::wstring legacy = pbzfm::RootFile(L"data\\mig_store.json");
    DeleteFileW(legacy.c_str());
    CHECK(WriteUtf8(legacy, "{\"fov\": 55}"));

    // user dir distinct from the mod root: the migration must COPY, not alias
    const std::wstring userDir = pbzfm::ModRoot() + L"\\userstate_mig";
    CreateDirectoryW(userDir.c_str(), nullptr);
    pbzfm::SetUserStateDirForTest(userDir.c_str());
    DeleteFileW((userDir + L"\\data\\mig_store.json").c_str());

    PBZFM_SetSection("TestApi/Mig");
    PBZFM_Config cfg = PBZFM_ConfigCreate("mig_store", "Migration");
    CHECK(cfg != nullptr);
    if (cfg) {
        PBZFM_ConfigAddFloat(cfg, "fov", "FOV", 70.0f, 30.0f, 120.0f, 1.0f, "%.1f");
        CHECK(PBZFM_GetFloat(cfg, "fov") == 55.0f);   // adopted from the legacy store
    }
    CHECK(GetFileAttributesW((userDir + L"\\data\\mig_store.json").c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW(legacy.c_str()) != INVALID_FILE_ATTRIBUTES);

    // a second config for the same store reads the migrated copy (store paths
    // now resolve to the user dir for both)
    PBZFM_SetSection("TestApi/Mig2");
    PBZFM_Config again = PBZFM_ConfigCreate("mig_store", "Migration reload");
    CHECK(again != nullptr);
    if (again) {
        PBZFM_ConfigAddFloat(again, "fov", "FOV", 70.0f, 30.0f, 120.0f, 1.0f, "%.1f");
        CHECK(PBZFM_GetFloat(again, "fov") == 55.0f);
    }

    DeleteFileW(StorePath("mig_store").c_str());
    DeleteFileW(legacy.c_str());
    RemoveDirectoryW((userDir + L"\\data").c_str());
    RemoveDirectoryW(userDir.c_str());
    pbzfm::SetUserStateDirForTest(pbzfm::ModRoot().c_str());   // back to the shared pin
}

// 方案 C：IgnoreMoveInput / IgnoreLookInput 是 uint8 堆叠计数。兜底轮询每 200ms
// 无条件 Set(true) 会把计数叠到几十层，退出只减一层 → 视角永久冻结（实机
// 2026-11-06「关菜单后鼠标不能转视角」的根因）。这里锁死"只在读回为 false 时补一层"。
void TestIgnoreLockTracker() {
    using namespace pbzfm;

    IgnoreLockTracker move;
    CHECK(!move.active);
    CHECK(!move.NeedsReassert(false));   // 还没冻结：不能补
    CHECK(move.LayersToRelease() == 0);

    move.OnFreeze(false);                // 进入菜单：游戏原本未锁，我们加 1 层
    CHECK(move.active);
    CHECK(move.layers == 1);
    CHECK(!move.preIgnored);
    // 已锁着：5Hz 兜底轮询 1000 次也绝不能再加层。
    for (int i = 0; i < 1000; ++i) {
        if (move.NeedsReassert(true)) move.OnReassert();
    }
    CHECK(move.layers == 1);
    // 游戏把锁清掉了：下一次读回才补 1 层；旧的历史层已经归零，不能再累计。
    CHECK(move.NeedsReassert(false));
    move.OnReassert();
    CHECK(move.layers == 1);
    CHECK(move.LayersToRelease() == 1);  // 只释放当前这一层
    // 再次被游戏清零后再补，仍然是 1 层（不会无界增长）。
    CHECK(move.NeedsReassert(false));
    move.OnReassert();
    CHECK(move.layers == 1);

    move.Reset();
    CHECK(!move.active);
    CHECK(move.LayersToRelease() == 0);

    // 进入前游戏自己已持锁：我们只补自己那一层，退出后仍保持 game 的锁。
    IgnoreLockTracker look;
    look.OnFreeze(true);
    CHECK(look.active);
    CHECK(look.layers == 1);
    CHECK(look.preIgnored);
    CHECK(!look.NeedsReassert(true));
    CHECK(look.LayersToRelease() == 1);
}

// 语言默认 auto = 跟随 Windows 显示语言。映射是纯函数（不碰 WinAPI），
// 这里锁死映射表、auto 的容错解析，以及"配置值原样保留、不回写具体标签"。
void TestSystemLanguageMapping() {
    using namespace pbzfm;

    // 主语言 ID -> 支持标签；中文只有一份包，繁体/香港也落 zh-CN
    CHECK(std::string(MapSystemLangToSupported(0x04)) == "zh-CN");
    CHECK(std::string(MapSystemLangToSupported(0x09)) == "en-US");
    CHECK(std::string(MapSystemLangToSupported(0x11)) == "ja-JP");
    CHECK(std::string(MapSystemLangToSupported(0x12)) == "ko-KR");
    // 没有语言包的语言回退英文（不是中文）
    CHECK(std::string(MapSystemLangToSupported(0x07)) == "en-US");   // 德
    CHECK(std::string(MapSystemLangToSupported(0x19)) == "en-US");   // 俄
    CHECK(std::string(MapSystemLangToSupported(0x0C)) == "en-US");   // 法
    CHECK(std::string(MapSystemLangToSupported(0x00)) == "en-US");   // LANG_NEUTRAL

    // 完整 LANGID：内部取 PRIMARYLANGID
    CHECK(std::string(MapLangIdToSupported(0x0804)) == "zh-CN");     // zh-CN
    CHECK(std::string(MapLangIdToSupported(0x0404)) == "zh-CN");     // zh-TW
    CHECK(std::string(MapLangIdToSupported(0x0C04)) == "zh-CN");     // zh-HK
    CHECK(std::string(MapLangIdToSupported(0x0409)) == "en-US");
    CHECK(std::string(MapLangIdToSupported(0x0411)) == "ja-JP");
    CHECK(std::string(MapLangIdToSupported(0x0412)) == "ko-KR");
    // GetUserDefaultUILanguage() 返回 0 的异常：按"不受支持"回退 en-US
    CHECK(std::string(MapLangIdToSupported(0)) == "en-US");

    // "auto" 判定：大小写不敏感 + 容忍首尾空白
    CHECK(IsAutoLanguage("auto"));
    CHECK(IsAutoLanguage("AUTO"));
    CHECK(IsAutoLanguage("  Auto\t"));
    CHECK(!IsAutoLanguage("automatic"));
    CHECK(!IsAutoLanguage(""));
    CHECK(!IsAutoLanguage("zh-CN"));

    // 同一系统语言下，auto 的解析结果与显式标签一致
    CHECK(std::string(MapLangIdToSupported(0x0804)) == std::string("zh-CN"));
    CHECK(std::string(MapLangIdToSupported(0x0411)) == std::string("ja-JP"));

    // 包装层与纯映射一致（不假设本机具体是哪种语言）
    WORD primary = 0;
    const char* sysTag = SystemLanguageTag(&primary);
    CHECK(std::string(sysTag) == std::string(MapLangIdToSupported(::GetUserDefaultUILanguage())));

    // auto 加载后 current_ 落成具体标签（不是 "auto"）
    I18n autoI18n;
    CHECK(autoI18n.Load(L"no-such-languages-dir", L"auto"));
    CHECK(std::string(autoI18n.Current()) == std::string(sysTag));

    // 默认值 + 配置原值不回写
    CHECK(Config().language == "auto");
    const std::wstring ini = RootFile(L"data\\auto_lang_test.ini");
    CHECK(WriteFileAtomic(ini, "[framework]\nlanguage =  AUTO  \n"));
    {
        Config c;
        CHECK(c.Load(ini));
        CHECK(c.language == "AUTO");                 // 只去首尾空白，保留玩家写法
        CHECK(IsAutoLanguage(c.language.c_str()));
        CHECK(c.SaveDelta(ini, Config{}));   // 0.7.6: delta against the defaults
        Config again;
        CHECK(again.Load(ini));
        CHECK(IsAutoLanguage(again.language.c_str()));   // 保存后仍是 auto
    }
    // 显式标签原样保留，不进入 auto 分支
    CHECK(WriteFileAtomic(ini, "[framework]\nlanguage = ja-JP\n"));
    {
        Config c;
        CHECK(c.Load(ini));
        CHECK(c.language == "ja-JP");
        CHECK(!IsAutoLanguage(c.language.c_str()));
    }
    DeleteFileW(ini.c_str());
}

// ---- 0.7.6: config is a read-only template + a writable Documents delta ----
// migration of 0.7.5's mod-folder ini. These assertions are the contract the
// overlay's save path relies on: a key the player never touched follows the
// template, an overridden key always wins, a migrated instance lands as a delta
// while its source stays byte-identical, a refused write is reportable, and a
// NaN/Inf value can never reach the layout.
// Each run uses a fresh subdirectory so the assertions never depend on a
// previous run's leftovers surviving deletion.
void TestConfigLayers() {
    using namespace pbzfm;
    CHECK(ConfigTemplatePath() == RootFile(L"PBZFM.default.ini"));
    CHECK(LegacyModConfigIniPath() == RootFile(L"PBZFM.ini"));
    // Both paths are pure strings: probing them must not create Documents\PBZ.
    CHECK(ConfigUserIniPath().find(L"PBZFM.ini") != std::wstring::npos);
    CHECK(ConfigUserIniPath() != ConfigTemplatePath());

    wchar_t uniq[64]{};
    swprintf_s(uniq, L"cfg_%lu_%llu", GetCurrentProcessId(),
               (unsigned long long)GetTickCount64());
    const std::wstring root = ModRoot() + L"\\" + uniq;
    CHECK(CreateDirectoryW(root.c_str(), nullptr) != FALSE);
    const std::wstring tmpl = root + L"\\PBZFM.default.ini";
    const std::wstring user = root + L"\\user\\PBZFM.ini";
    const std::wstring legacy = root + L"\\PBZFM.ini";
    // WriteFileAtomic does not create parents; the save path does.
    CHECK(CreateDirectoryW((root + L"\\user").c_str(), nullptr) != FALSE);

    // 1) a key the template gained reaches the player: the user delta has no
    //    line for it, so the template value is what runs.
    CHECK(WriteFileAtomic(tmpl, "[framework]\ntoggle_key = F8\n[ui]\nui_opacity = 0.80\n"));
    CHECK(WriteFileAtomic(user, "[meta]\nformat = 2\n\n[ui]\nui_scale = 1.25\n"));
    {
        Config eff, base;
        const ConfigLayers L = LoadLayeredConfig(tmpl, user, legacy, eff, base, false);
        CHECK(L.templateRead && L.userRead && !L.migratedLegacy);
        CHECK(eff.uiOpacity == 0.80f);   // new template key, never overridden
        CHECK(eff.uiScale == 1.25f);     // the player's own value still wins
        CHECK(base.uiOpacity == 0.80f);  // the baseline is the template
        CHECK(base.uiScale == 1.0f);
    }

    // 2) an adjusted template default reaches every key the player never touched
    //    and leaves the overridden one alone.
    CHECK(WriteFileAtomic(tmpl, "[ui]\nui_scale = 1.30\nui_opacity = 0.70\n"));
    {
        Config eff, base;
        LoadLayeredConfig(tmpl, user, legacy, eff, base, false);
        CHECK(eff.uiOpacity == 0.70f);   // follows the new template default
        CHECK(eff.uiScale == 1.25f);     // the player changed this one
    }

    // 3) 0.7.5's mod-folder ini is adopted as the user instance and rewritten as
    //    a delta at the user path; the source is read-only (bytes + mtime).
    //    A separate user directory keeps "no user instance yet" true here.
    const std::wstring migUser = root + L"\\migrate\\PBZFM.ini";
    const std::string legacyText =
        "[framework]\ntoggle_key = F9\n[ui]\nui_scale = 1.25\n";
    CHECK(WriteFileAtomic(legacy, legacyText));
    WIN32_FILE_ATTRIBUTE_DATA legacyAttrBefore{};
    CHECK(GetFileAttributesExW(legacy.c_str(), GetFileExInfoStandard, &legacyAttrBefore) != FALSE);
    {
        Config eff, base;
        const ConfigLayers L = LoadLayeredConfig(tmpl, migUser, legacy, eff, base, true);
        CHECK(L.migratedLegacy && L.migrationSaved);
        CHECK(L.legacySource == legacy);
        CHECK(eff.toggleVk == VK_F9);   // migrated 0.7.5 value
        CHECK(eff.uiScale == 1.25f);
        const std::string delta = ReadUtf8(migUser);
        CHECK(delta.find("[meta]") != std::string::npos);
        CHECK(delta.find("format = 2") != std::string::npos);
        CHECK(delta.find("toggle_key = F9") != std::string::npos);
        CHECK(delta.find("ui_scale = 1.25") != std::string::npos);
        // ui_opacity equals the template value -> it must NOT be in the delta
        CHECK(delta.find("ui_opacity") == std::string::npos);
        // the migration source was only read
        CHECK(ReadUtf8(legacy) == legacyText);
        WIN32_FILE_ATTRIBUTE_DATA after{};
        CHECK(GetFileAttributesExW(legacy.c_str(), GetFileExInfoStandard, &after) != FALSE);
        CHECK(after.ftLastWriteTime.dwLowDateTime == legacyAttrBefore.ftLastWriteTime.dwLowDateTime);
        CHECK(after.ftLastWriteTime.dwHighDateTime == legacyAttrBefore.ftLastWriteTime.dwHighDateTime);
        CHECK(after.nFileSizeLow == legacyAttrBefore.nFileSizeLow);
    }

    // 4) a write that cannot land returns false (a file squats on the parent
    //    path), so the overlay prints ERROR and skips "saved".
    {
        const std::wstring blocker = root + L"\\blocked";
        CHECK(WriteFileAtomic(blocker, "x"));
        Config c;
        CHECK(!c.SaveDelta(blocker + L"\\PBZFM.ini", Config{}));
    }

    // 5) NaN/Inf in the instance falls back to the compiled default instead of
    //    poisoning the layout (they used to pass straight through std::clamp).
    {
        const std::wstring nanIni = root + L"\\nan\\PBZFM.ini";
        CHECK(CreateDirectoryW((root + L"\\nan").c_str(), nullptr) != FALSE);
        CHECK(WriteFileAtomic(nanIni,
                              "[ui]\nui_scale = nan\nui_opacity = 1e999\nfont_size = -1e999\n"
                              "panel_x = nan\npanel_y = 1e999\npanel_w = nan\npanel_h = inf\n"
                              "[demo]\nfov = nan\n"));
        Config c;
        CHECK(c.Load(nanIni));
        CHECK(c.uiScale == 1.0f);
        CHECK(c.uiOpacity == 0.94f);
        CHECK(c.fontSize == 18.0f);
        CHECK(c.fov == 90.0f);
        CHECK(c.panelX == -1.0f && c.panelY == -1.0f && c.panelW == 0.0f && c.panelH == 0.0f);
    }

    // 6) a header-only delta is a valid EMPTY instance, not a corrupt one.
    //    SaveDelta writes exactly that when every value equals the template
    //    (a setting changed and changed back, or a never-modified 0.7.5 ini
    //    migrating onto identical defaults) - flagging it as corrupt logged a
    //    spurious "user instance unreadable" ERROR on every boot (review fix,
    //    2026-11-22). EnsureParentDir must also create the parent here: the
    //    delta's directory does not exist yet.
    {
        const std::wstring emptyUser = root + L"\\empty\\PBZFM.ini";
        Config c;
        CHECK(c.SaveDelta(emptyUser, Config{}));   // nothing differs -> header only
        Config eff, base;
        const ConfigLayers L = LoadLayeredConfig(tmpl, emptyUser, legacy, eff, base, false);
        CHECK(L.userRead && !L.userCorrupt && !L.migratedLegacy);
    }
}

// ---- L4: the 32-slot section-rect table rejects out-of-range indices ----
// The automation export (PBZFM_GetSectionRect) reads this table by index while
// the render thread fills it. An index past the end must be dropped - it is
// logged once by the implementation - instead of writing out of bounds or
// inflating the reported count with phantom zero rects.
void TestSectionRects() {
    using namespace pbzfm;
    float rect[4] = { 10.0f, 20.0f, 30.0f, 40.0f };
    float out[4] = { 0, 0, 0, 0 };

    RegistryResetSectionRects();
    CHECK(RegistryGetSectionRect(0, out) == 0);       // nothing recorded yet

    RegistryRecordSectionRect(0, rect);
    CHECK(RegistryGetSectionRect(0, out) == 1);
    CHECK(out[0] == 10.0f && out[1] == 20.0f && out[2] == 30.0f && out[3] == 40.0f);
    CHECK(RegistryGetSectionRect(1, out) == 0);       // count is not inflated

    float last[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    RegistryRecordSectionRect(31, last);              // last valid slot
    CHECK(RegistryGetSectionRect(31, out) == 1);
    CHECK(out[0] == 1.0f && out[3] == 4.0f);

    // Out of range: refused without touching the table or the count.
    RegistryRecordSectionRect(32, rect);
    CHECK(RegistryGetSectionRect(32, out) == 0);
    RegistryRecordSectionRect(-1, rect);
    CHECK(RegistryGetSectionRect(-1, out) == 0);
    CHECK(RegistryGetSectionRect(31, out) == 1 && out[0] == 1.0f);

    // Reset drops the whole table, including the last slot.
    RegistryResetSectionRects();
    CHECK(RegistryGetSectionRect(31, out) == 0);
}

// ---- 0.8.0: PBZFM_GetLanguage reports the resolved tag, never "auto" ----
// Client mods poll this export to follow the menu language, so it must be safe
// before the framework loads a table (defaults to en-US), must return one of the
// four shipped tags for language=auto, and must agree with I18n::Current() -
// the same table the menu itself renders from.
void TestLanguageExport() {
    using namespace pbzfm;
    // Embedded tables load even when the languages dir does not exist.
    const std::wstring dir = ModRoot() + L"\\missing-languages";

    // Never NULL/empty/auto before Load() - the member starts at en-US.
    CHECK(PBZFM_GetLanguage() != nullptr);
    CHECK(PBZFM_GetLanguage()[0] != '\0');
    CHECK(std::strcmp(PBZFM_GetLanguage(), "en-US") == 0);

    // Explicit tag.
    CHECK(g_i18n.Load(dir, L"ja-JP"));
    CHECK(std::strcmp(g_i18n.Current(), "ja-JP") == 0);
    CHECK(std::strcmp(PBZFM_GetLanguage(), g_i18n.Current()) == 0);

    // language=auto resolves to a concrete tag - the export never echoes "auto".
    CHECK(g_i18n.Load(dir, L"auto"));
    const char* tag = PBZFM_GetLanguage();
    CHECK(tag != nullptr && tag[0] != '\0');
    CHECK(std::strcmp(tag, "auto") != 0);
    CHECK(std::strcmp(tag, g_i18n.Current()) == 0);
    int n = 0;
    const char* const* known = I18n::KnownLanguages(&n);
    bool knownTag = false;
    for (int i = 0; i < n; ++i) {
        if (std::strcmp(tag, known[i]) == 0) knownTag = true;
    }
    CHECK(knownTag);

    // L-C: an unsupported tag falls back to en-US, and the export reports that.
    CHECK(g_i18n.Load(dir, L"fr-FR"));
    CHECK(std::strcmp(PBZFM_GetLanguage(), "en-US") == 0);
}

// ---- Plan A (2026-11-12): Ctrl+click slider -> stock in-place text field ----
// api.cpp/schema.cpp call widgets::Slider* every frame, so the whole Ctrl+click
// interaction is drivable device-free: a bare ImGui context, mouse/key/char
// events pushed through ImGuiIO, and assertions on the observable outcome
// (value, io.WantTextInput, and IsItemDeactivatedAfterEdit - the marker the
// schema callers turn into cfg.FireChange()).
struct SliderProbe {
    float v = 50.0f;
    bool changed = false;
    bool commit = false;
    bool itemActive = false;
    bool hovered = false;
    float nextY = 0.0f;                        // y of the row below the slider
    ImVec2 rmin{ 0.0f, 0.0f }, rmax{ 0.0f, 0.0f };
    void Draw(const char* label, float mn, float mx, int flags) {
        changed = pbzfm::widgets::SliderFloatEx(label, &v, mn, mx, "%.0f", flags) != 0;
        rmin = ImGui::GetItemRectMin();
        rmax = ImGui::GetItemRectMax();
        commit = commit || ImGui::IsItemDeactivatedAfterEdit();
        itemActive = ImGui::IsItemActive();
        hovered = ImGui::IsItemHovered();
    }
};

void TestSliderCtrlClick() {
    using namespace pbzfm;
    const float kMn = 20.0f, kMx = 170.0f;
    const int kNoInput = (int)ImGuiSliderFlags_NoInput;

    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;   // headless: DestroyContext must not drop imgui.ini into the CWD
    io.DisplaySize = ImVec2(800.0f, 600.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.FontDefault = io.Fonts->AddFontDefault();
    io.Fonts->Build();                         // headless: no backend uploads the atlas

    SliderProbe p;
    int flags = 0;
    auto frame = [&]() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(600.0f, 400.0f));
        ImGui::Begin("slider-test");
        p.Draw("FOV", kMn, kMx, flags);
        ImGui::Dummy(ImVec2(10.0f, 10.0f));    // row below: must not move while editing
        p.nextY = ImGui::GetItemRectMin().y;
        ImGui::End();
        ImGui::Render();
    };
    // One character per frame: ImGui trickles queued input, and a real keyboard
    // delivers one stroke per frame anyway.
    auto type = [&](const char* s) {
        for (const char* q = s; *q; ++q) {
            io.AddInputCharacter((unsigned)(unsigned char)*q);
            frame();
        }
    };
    // io.WantTextInput describes the frame that just ended, so a field that closed
    // needs a frame or two before it reports released input.
    auto settleText = [&]() {
        for (int i = 0; i < 4 && io.WantTextInput; ++i) frame();
    };

    frame();                                   // settle, then read the track rect
    CHECK(p.rmax.x > p.rmin.x && p.rmax.y > p.rmin.y);
    const ImVec2 c((p.rmin.x + p.rmax.x) * 0.5f, (p.rmin.y + p.rmax.y) * 0.5f);
    const float rowY = p.nextY;

    // 0) Hovering must NOT trip ImGui's duplicate-ID detector. Resolving hover
    //    twice for one id (an explicit ItemHoverable() plus ButtonBehavior()'s)
    //    used to raise "2 visible items with conflicting ID" for every frame the
    //    cursor sat on a slider. Hover semantics must still work.
    io.AddMousePosEvent(c.x, c.y);
    for (int i = 0; i < 3; ++i) frame();
    CHECK(p.hovered);
    CHECK(ImGui::GetCurrentContext()->HoveredIdPreviousFrameItemCount <= 1);
    CHECK(ImGui::GetCurrentContext()->DebugDrawIdConflictsId == 0);

    // 1) Ctrl+click must not drag the value, and must hand the track to the text
    //    field (WantTextInput is the public "a text widget owns input").
    io.AddMousePosEvent(c.x, c.y);
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddMouseButtonEvent(0, true);
    frame();
    CHECK(p.v == 50.0f);
    io.AddMouseButtonEvent(0, false);
    frame();
    CHECK(io.WantTextInput);
    CHECK(p.itemActive);
    CHECK(p.v == 50.0f);

    // 2) Typing replaces the auto-selected text (Ctrl+A for good measure) and an
    //    exact value lands verbatim.
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    frame();
    io.AddKeyEvent(ImGuiKey_A, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    type("120");
    CHECK(p.v == 120.0f);

    // 3) Digits are clamped as they are typed (a prefix below mn clamps too, while
    //    the field keeps its own text), an out-of-range number lands on the bound,
    //    and Enter closes the field with the commit marker set (schema.cpp ->
    //    cfg.FireChange).
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    frame();
    io.AddKeyEvent(ImGuiKey_A, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    type("999");
    CHECK(p.v == kMx);
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    for (int i = 0; i < 3 && !p.commit; ++i) frame();
    CHECK(p.commit);
    settleText();
    CHECK(io.WantTextInput == false);
    CHECK(p.itemActive == false);
    CHECK(p.v == kMx);

    // 4) Esc cancels: whatever was typed, the value on activation is back.
    p.v = 55.0f;
    p.commit = false;
    io.AddMousePosEvent(c.x, c.y);
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();
    CHECK(io.WantTextInput);
    type("12");
    CHECK(p.v != 55.0f);                       // typing applied live
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    CHECK(p.v == 55.0f);                       // Esc reverted to the activation value
    settleText();
    CHECK(io.WantTextInput == false);

    // 5) Regression: a plain click still drags (and never opens the field).
    settleText();
    io.AddMousePosEvent(p.rmin.x + (p.rmax.x - p.rmin.x) * 0.25f, c.y);
    io.AddMouseButtonEvent(0, true);
    frame();
    CHECK(io.WantTextInput == false);
    CHECK(p.v > kMn && p.v < kMx);
    io.AddMouseButtonEvent(0, false);
    frame();

    // 6) ImGuiSliderFlags_NoInput (PBZFM_SLIDER_NO_INPUT) keeps the field off and
    //    leaves the value alone, since a Ctrl+click must not drag either.
    flags = kNoInput;
    p.v = 50.0f;
    settleText();
    io.AddMousePosEvent(c.x, c.y);
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    CHECK(io.WantTextInput == false);
    CHECK(p.v == 50.0f);

    // 7) The field's InputText owns the row's single ItemSize(): the row below the
    //    slider must sit at the same y before, during and after editing.
    CHECK(p.nextY == rowY);

    flags = 0;
    ImGui::DestroyContext(ctx);
}

void Run(const char* name, void (*fn)()) {
    const int before = g_failures;
    fn();
    std::printf("[test] %-26s %s\n", name, g_failures == before ? "PASS" : "FAIL");
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // a crash must not swallow the test log
    // 0.7.0: pin the user-state dir inside the test root BEFORE anything
    // resolves it - the first UserStateDir() call would otherwise create
    // <Documents>\PBZ\PBZFM on this machine. Every store path below resolves
    // through the pinned dir; TestStoreMigration re-pins and restores it.
    pbzfm::SetUserStateDirForTest(pbzfm::ModRoot().c_str());
    CreateDirectoryW(pbzfm::ModRoot().c_str(), nullptr);
    CreateDirectoryW(pbzfm::UserStateDir().c_str(), nullptr);
    CreateDirectoryW(pbzfm::RootFile(L"data").c_str(), nullptr);   // legacy layout (migration source)

    Run("H4 texture slots", TestTextureSlots);
    Run("H8 path escaping", TestPathEscaping);
    Run("H8 path prefixes", TestPathPrefixes);
    Run("H8 registry concurrency", TestRegistryConcurrency);
    Run("H6/L1/L5 hotkey queue", TestHotkeyQueue);
    Run("H5 orphaned callbacks", TestPurgeOrphaned);
    Run("B1 schema persistence", TestSchemaB1);
    Run("M2 schema key escaping", TestSchemaKeyEscaping);
    Run("key combo codec", TestKeyCodec);
    Run("L1 input queue eviction", TestInputQueueEviction);
    Run("text channel (menu typing)", TestTextChannel);
    Run("C input backend policy", TestInputBackendPolicy);
    Run("C ignore lock tracker", TestIgnoreLockTracker);
    Run("language auto mapping", TestSystemLanguageMapping);
    Run("C input_mode config", TestInputModeConfig);
    Run("0.7.0 ui/session config", TestUiSessionConfig);
    Run("0.7.0 store migration", TestStoreMigration);
    Run("0.7.6 config layers", TestConfigLayers);
    Run("L4 section rect slots", TestSectionRects);
    Run("0.8.0 language export", TestLanguageExport);
    Run("slider Ctrl+click input", TestSliderCtrlClick);

    // Leave the TLS current section outside the subtrees we delete (deleting a
    // node that is still "current" would leave a dangling thread-local pointer).
    pbzfm::RegistryGetOrCreateSection("framework_test_root");
    pbzfm::RegistryDeleteSection("Stress/Live");
    pbzfm::RegistryDeleteSection("Purge/Pages");
    pbzfm::RegistryDeleteSection("Esc");

    std::printf("[framework_test] %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
