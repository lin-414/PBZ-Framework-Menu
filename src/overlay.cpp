// DirectComposition overlay: own top-level window + own D3D11 device +
// swapchain created with CreateSwapChainForComposition. Nothing here touches
// the game's swap chain or D3D objects, so FSR3 frame generation / Streamline
// (which killed the Present-hook route, see PBZPhotoMode PROGRESS 1.1.x) is
// unaffected. Graphics DLLs are loaded at runtime, after the game window
// exists, so the PE import table stays clean while UE4SS loads us early.
#include "overlay.h"

#include "common.h"
#include "config.h"
#include "engine_port.h"
#include "i18n.h"
#include "game_window.h"
#include "input.h"
#include "menu.h"
#include "layout.h"
#include "paths.h"
#include "registry.h"
#include "schema.h"
#include "textures.h"
#include "theme.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

using Microsoft::WRL::ComPtr;

namespace pbzfm {

namespace {

typedef HRESULT(WINAPI* PFN_D3D11CreateDevice)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
    const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
typedef HRESULT(WINAPI* PFN_CreateDXGIFactory2)(UINT Flags, REFIID riid, void** ppFactory);
typedef HRESULT(WINAPI* PFN_DCompositionCreateDevice)(IDXGIDevice* pDxgiDevice, REFIID riid, void** ppDevice);
typedef HRESULT(WINAPI* PFN_D3DCompile)(LPCVOID pSrcData, SIZE_T SrcDataSize, LPCSTR pSourceName,
    const D3D_SHADER_MACRO* pDefines, ID3DInclude* pInclude, LPCSTR pEntrypoint, LPCSTR pTarget,
    UINT Flags1, UINT Flags2, ID3DBlob** ppCode, ID3DBlob** ppErrorMsgs);

constexpr wchar_t kOverlayClassBase[] = L"PBZFMOverlayWnd";

// H1: raw-input ownership state machine. `rawList` is only meaningful in the
// StolenWithGameEntry state (the game's exact registrations captured before we
// re-pointed the mouse entry at our overlay).
enum RawMouseState {
    kRawNotStolen,          // nothing of ours registered; restore is a no-op
    kRawStolenWithGameEntry,// our sink replaced a game mouse entry; rawList must be put back
    kRawStealFailed,         // RegisterRawInputDevices failed; the game's entry is untouched
    kRawStolenOnlyOurs       // no game mouse entry existed; remove only our sink on close
};

struct Overlay {
    HWND hwnd = nullptr;
    bool visible = false;
    bool captureExcluded = false;   // WDA_EXCLUDEFROMCAPTURE currently applied
    int  w = 0, h = 0;
    // H7: the overlay window class is registered under THIS DLL's module with a
    // process/time-unique name, so a hot-reloaded DLL never inherits the atom of
    // a previous instance (whose WndProc may already be unmapped).
    std::wstring className;
    HINSTANCE classInstance = nullptr;
    bool classRegistered = false;

    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> sc;
    ComPtr<ID3D11RenderTargetView> rtv;   // flip model: GetBuffer(0) is always the current back buffer
    ComPtr<ID3D11VertexShader> fsVs;
    ComPtr<ID3D11PixelShader> fsPs;
    ComPtr<ID3D11BlendState> premulBs;
    ComPtr<ID3D11RasterizerState> rs;

    ComPtr<IDCompositionDevice> ddev;
    ComPtr<IDCompositionTarget> dtarget;
    ComPtr<IDCompositionVisual> dvisual;

    // M11: the graphics DLL handles are cached for the process lifetime: a
    // rebuild reuses them instead of loading d3dcompiler a second time, and
    // CleanupGraphics releases them once.
    HMODULE hD3d11 = nullptr;
    HMODULE hDxgi = nullptr;
    HMODULE hDcomp = nullptr;
    HMODULE hD3dc = nullptr;

    bool imguiReady = false;
    // M12: device-removed/reset requests a rebuild on the next frame; if that
    // also fails the overlay degrades to inert instead of drawing into a dead
    // device or a null RTV.
    bool rebuildPending = false;
    bool graphicsLost = false;
    bool cursorHiddenByUs = false;  // we hid a previously visible cursor, restore on close
    bool mousePosValid = false;     // ImGui mouse position known since menu open
    bool cursorVerifyPending = false;   // log the actual cursor state ~1s after restore
    LARGE_INTEGER cursorVerifyAt{};
    LARGE_INTEGER qpcNow{};
    LARGE_INTEGER qpcFreq{};
    LARGE_INTEGER qpcLast{};
    LARGE_INTEGER diagNext{};           // 1 Hz input/present diagnostics while the menu is open
    float presentMaxMs = 0.0f;
    // 0.7.4 探针：本次打开后已经画了多少帧（前几帧记录 ImDrawData/面板矩形/回读像素）。
    int framesSinceOpen = 0;
    bool drawFullLogged = false;   // 淡入完成那一帧的绘制统计只记一次
    int autoProbeRuns = 0;         // 淡入完成后自动回读像素的次数（上限 2）
    // H-A: the readback staging texture belongs to the current device/swapchain.
    // It is released by ResetD3DObjects() (device rebuild / cleanup) and by
    // ResizeSwapchain() (a stale size makes CopyResource fail silently).
    ComPtr<ID3D11Texture2D> probeStaging;
    bool gameWasFg = false;            // foreground edge detector for the reclaim watchdog
    LARGE_INTEGER rawWatchNext{};      // periodic raw-input ownership check (4 Hz)
    std::vector<RAWINPUTDEVICE> rawList;   // game's raw-input registrations, saved on open
    RawMouseState rawState = kRawNotStolen;
    // M-C: the heartbeat fail-safe runs on a hook thread and must not touch
    // rawState/rawList (only the render thread writes them). It raises this flag;
    // the render thread performs the restore on its next tick.
    std::atomic<bool> rawRestoreRequest{ false };

    GameWindow* gw = nullptr;
    Config* cfg = nullptr;
    I18n* i18n = nullptr;
    // 0.7.6: the writable user instance (Documents\PBZ\PBZFM\PBZFM.ini) is the
    // only file we write; `cfgBase` is the template baseline it is a delta of.
    std::wstring iniPath;
    const Config* cfgBase = nullptr;
    MenuUi ui;
    HANDLE thread = nullptr;
};

Overlay g_ov;

LRESULT CALLBACK OverlayWndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_ERASEBKGND) return 1;

    // ---- 方案 C：引擎模式的鼠标通道 ----------------------------------------
    // 没有全局鼠标钩子时，指针落在覆盖窗上，消息自然进这里；钩子路径不走到这里
    // （EnginePortActive() 为假），行为与旧版完全一致。
    if (EnginePortActive()) {
        switch (msg) {
            case WM_MOUSEMOVE: {
                POINT p{ (LONG)(short)LOWORD(l), (LONG)(short)HIWORD(l) };
                ClientToScreen(h, &p);
                InputPushMoveScreen(p.x, p.y);
                return 0;
            }
            case WM_LBUTTONDOWN: case WM_LBUTTONUP:
                if (msg == WM_LBUTTONDOWN) SetCapture(h); else ReleaseCapture();
                InputPushMouseButton(0, msg == WM_LBUTTONDOWN);
                return 0;
            case WM_RBUTTONDOWN: case WM_RBUTTONUP:
                InputPushMouseButton(1, msg == WM_RBUTTONDOWN);
                return 0;
            case WM_MBUTTONDOWN: case WM_MBUTTONUP:
                InputPushMouseButton(2, msg == WM_MBUTTONDOWN);
                return 0;
            case WM_XBUTTONDOWN: case WM_XBUTTONUP: {
                const unsigned xb = HIWORD(w);
                if (xb == XBUTTON1 || xb == XBUTTON2)
                    InputPushMouseButton(2 + (int)xb, msg == WM_XBUTTONDOWN);
                return 0;
            }
            case WM_MOUSEWHEEL:
                InputPushWheel((float)GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA);
                return 0;
            case WM_MOUSEHWHEEL:
                return 0;
            case WM_SETCURSOR:
                // 系统光标是可见的（引擎侧 bShowMouseCursor），这里只保证它是箭头。
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            default:
                break;
        }
    }
    return DefWindowProcW(h, msg, w, l);
}

// OS 钩子路径：这个游戏的镜头会读 Raw Input，且本 Windows 版本上 Raw Input 不受
// LL 钩子阻挡 - 只吞钩子事件不够。Raw Input 注册是进程级、每设备一条，注册即重定向。
// 所以菜单打开时把 mouse 条目改指向我们的覆盖窗（INPUTSINK），关闭时按原样恢复；
// 任何情况下都不能用 RIDEV_REMOVE（会连游戏自己的注册一起拆掉，相机直到重启才恢复，
// 2026-11-01 实机验证）。
bool RawMouseIsOurs();   // defined below; the steal checks ownership first

// OS 钩子路径专用：菜单打开时把进程级 mouse Raw Input 改指向覆盖窗，挡住绕过
// LL 钩子的镜头增量。引擎模式按 engine_port.h 的 contract 完全不碰 Raw Input。

// 找当前实时注册表里的 mouse 条目（有且只会有一条）。
// 三态：Found / None / Error —— 不能把“查询失败”当成“没有条目”，否则会误清
// 还原表并进入 only-ours，关菜单时又没有原条目可还原（相机死到重启）。
enum class MouseQuery { Found, None, Error };
MouseQuery QueryLiveMouseEntry(RAWINPUTDEVICE* out) {
    UINT n = 0;
    SetLastError(0);
    GetRegisteredRawInputDevices(nullptr, &n, sizeof(RAWINPUTDEVICE));
    const DWORD countErr = GetLastError();
    if (n == 0) return countErr == 0 ? MouseQuery::None : MouseQuery::Error;   // 没有任何 Raw 注册
    if (n > 4096) return MouseQuery::Error;   // 计数异常

    // 文档：缓冲区不足时 GetRegisteredRawInputDevices 返回 (UINT)-1 并把
    // puiNumDevices 更新成所需数量。必须识别 -1 并在重试前按 got 扩容，
    // 否则 got > list.size() 时按 got 遍历会越界读。
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::vector<RAWINPUTDEVICE> list(n);
        UINT got = n;
        SetLastError(0);
        const UINT ret = GetRegisteredRawInputDevices(list.data(), &got, sizeof(RAWINPUTDEVICE));
        const DWORD err = GetLastError();
        if (ret != 0 && ret != 0xFFFFFFFF) {
            if (got > list.size()) got = (UINT)list.size();   // defensive clamp
            for (UINT i = 0; i < got; ++i) {
                if (list[i].usUsagePage == 0x01 && list[i].usUsage == 0x02) {
                    if (out) *out = list[i];
                    return MouseQuery::Found;
                }
            }
            return MouseQuery::None;
        }
        if (err == ERROR_INSUFFICIENT_BUFFER && got > n && got <= 4096) {
            n = got;   // 两次查询之间列表增长：按新数量重试一次
            continue;
        }
        return MouseQuery::Error;
    }
    return MouseQuery::Error;
}

bool StealGameRawInput() {
    RAWINPUTDEVICE liveMouse{};
    const MouseQuery live = QueryLiveMouseEntry(&liveMouse);
    if (live == MouseQuery::Error) {
        Log("[ov] ERROR: raw input query failed - not stealing (game input untouched)");
        return false;
    }
    const bool hasLiveMouse = (live == MouseQuery::Found);
    // 归属判据只用 hwndTarget（实机证明 GetRegisteredRawInputDevices 回报的 dwFlags
    // 并不总是带 RIDEV_INPUTSINK）：即使列表里看不到我们的 sink，也不能因此
    // 把游戏原来的 mouse 条目当成"我们的"重新保存。
    if (hasLiveMouse && liveMouse.hwndTarget == g_ov.hwnd) {
        if (g_ov.rawState == kRawNotStolen) g_ov.rawState = kRawStolenOnlyOurs;
        Log("[ov] raw mouse already points at the overlay - steal skipped");
        return true;
    }

    // 还原表只在**第一次**真正接管时保存，之后任何重抢（4Hz 兜底/焦点回归）都
    // 绝不再覆盖它。旧代码在游戏短暂清空 mouse 条目的瞬间重抢，把还原表写成
    // "only-ours"，关菜单时 RIDEV_REMOVE 就把游戏自己的 Raw 鼠标注册永久删掉
    // （2026-11-06 实机：关一次菜单鼠标视角就死，直到重启游戏）。
    const bool keepSaved = (g_ov.rawState == kRawStolenWithGameEntry && !g_ov.rawList.empty());
    if (!keepSaved) {
        g_ov.rawList.clear();
        if (hasLiveMouse) g_ov.rawList.push_back(liveMouse);   // 只保存我们要替换的 mouse 条目
    }

    RAWINPUTDEVICE ours{};
    ours.usUsagePage = 0x01;
    ours.usUsage = 0x02;               // mouse
    ours.dwFlags = RIDEV_INPUTSINK;    // deliver even though the game keeps focus
    ours.hwndTarget = g_ov.hwnd;
    if (!RegisterRawInputDevices(&ours, 1, sizeof(RAWINPUTDEVICE))) {
        // A failed steal leaves the process-wide registration exactly as it was.
        Log("[ov] ERROR: raw mouse re-point failed err=%lu - game input untouched", GetLastError());
        // 已有有效还原表时保留状态，下次关闭仍能按原条目恢复；只有第一次接管
        // 就失败才标记 failed（此时确实没有任何需要还原的东西）。
        if (!keepSaved) g_ov.rawState = kRawStealFailed;
        return false;
    }

    if (!keepSaved) {
        g_ov.rawState = hasLiveMouse ? kRawStolenWithGameEntry : kRawStolenOnlyOurs;
    }
    Log("[ov] raw mouse re-pointed to overlay (restore=%s, liveMouse=%d target=%p flags=0x%X, state=%s)",
        keepSaved ? "kept" : (hasLiveMouse ? "captured" : "none"), (int)hasLiveMouse,
        (void*)liveMouse.hwndTarget, liveMouse.dwFlags,
        g_ov.rawState == kRawStolenWithGameEntry ? "with-game-entry" : "only-ours");
    return true;
}

void RestoreGameRawInput() {
    // H1: a failed steal must never trigger a restore - the game's registration
    // was never replaced, so any registration call here could only damage it.
    if (g_ov.rawState == kRawStealFailed) {
        Log("[ov] raw mouse: earlier steal failed - nothing to restore");
        g_ov.rawState = kRawNotStolen;
        return;
    }

    // 注意：这里**永远不调用 RIDEV_REMOVE**。RIDEV_REMOVE 是进程级摘除，会连带
    // 拆掉游戏自己的 Raw 注册（相机失效直到重启，2026-11-01 实机铁律）。没有
    // 还原表时就把 mouse 条目交还给游戏窗口，而不是“删掉我们自己那条”。
    RAWINPUTDEVICE liveMouse{};
    const MouseQuery live = QueryLiveMouseEntry(&liveMouse);
    const bool hasLiveMouse = (live == MouseQuery::Found);
    const bool oursLive = hasLiveMouse && liveMouse.hwndTarget == g_ov.hwnd;
    if (live == MouseQuery::Error) {
        Log("[ov] WARNING: raw input query failed - restoring by saved state without live verification");
    }

    if (g_ov.rawState == kRawStolenWithGameEntry && !g_ov.rawList.empty()) {
        if (hasLiveMouse && !oursLive) {
            // 游戏/其他模组已经重新注册了自己的 mouse 条目——不要拿旧快照覆盖它。
            Log("[ov] raw mouse: registration was replaced by the game - nothing to restore");
            g_ov.rawList.clear();
            g_ov.rawState = kRawNotStolen;
            return;
        }
        // rawList 现在只存被替换的那一条 mouse 注册（保留完整原条目：hwndTarget /
        // dwFlags 原样恢复）。老版本可能存多条，这里按 usage 找 mouse 那条。
        const RAWINPUTDEVICE* savedMouse = nullptr;
        for (const RAWINPUTDEVICE& d : g_ov.rawList) {
            if (d.usUsagePage == 0x01 && d.usUsage == 0x02) { savedMouse = &d; break; }
        }
        RAWINPUTDEVICE restore = savedMouse ? *savedMouse : RAWINPUTDEVICE{ 0x01, 0x02, 0, g_ov.gw->hwnd };
        if (!RegisterRawInputDevices(&restore, 1, sizeof(RAWINPUTDEVICE))) {
            Log("[ov] ERROR: raw mouse restore failed err=%lu (game camera may stay frozen)", GetLastError());
            return;   // keep state/list：下次关闭还能再试
        }
        Log("[ov] raw mouse registration restored to game (target=%p flags=0x%X)",
            (void*)restore.hwndTarget, restore.dwFlags);
        g_ov.rawList.clear();
        g_ov.rawState = kRawNotStolen;
        return;
    }

    if (!hasLiveMouse || oursLive) {
        // 本来就没有游戏 mouse 条目（或我们的 sink 还在）：把 mouse 条目交给游戏窗口。
        // 这既恢复了游戏镜头，也不会像 RIDEV_REMOVE 那样拆掉其他模组的注册。
        RAWINPUTDEVICE handback{ 0x01, 0x02, 0, g_ov.gw ? g_ov.gw->hwnd : nullptr };
        if (handback.hwndTarget && RegisterRawInputDevices(&handback, 1, sizeof(RAWINPUTDEVICE))) {
            Log("[ov] raw mouse handed back to the game window (no saved entry to restore)");
        } else {
            Log("[ov] ERROR: raw mouse handback failed err=%lu", GetLastError());
        }
    } else {
        Log("[ov] raw mouse: registration was replaced by the game - nothing to restore");
    }
    g_ov.rawList.clear();
    g_ov.rawState = kRawNotStolen;
}

// True while the process-wide mouse raw-input entry still points at our
// overlay. Never re-steal while it returns true: StealGameRawInput saves the
// list it sees as the restore state, and seeing our own entry there would
// make close-time restore re-register OUR registration instead of the game's
// (camera dead until restart, the exact failure the save/restore exists for).
bool RawMouseIsOurs() {
    RAWINPUTDEVICE mouse{};
    const MouseQuery query = QueryLiveMouseEntry(&mouse);
    // 查询失败时返回 true（fail-closed）：宁可这一拍不重抢，也不能在状态不明时
    // 清掉还原表或重新保存一份错误的注册快照。
    if (query == MouseQuery::Error) return true;
    return query == MouseQuery::Found && mouse.hwndTarget == g_ov.hwnd;
}

// M10: lives outside the anonymous namespace so the test hook in pbzfm.cpp
// calls the exact encoder the capture path uses; the banner below restores it.
} // namespace

// M10: 32bpp DIB pixels are BGRA and BitBlt leaves the alpha byte at 0, so a
// 4-channel PNG came out fully transparent. Convert to RGBA and force alpha to
// 255 in the same pass; every capture path (and the host's alpha test) goes
// through this one encoder.
bool EncodeOpaqueBgraPng(const unsigned char* bgra, int w, int h, std::vector<unsigned char>& png) {
    if (!bgra || w <= 0 || h <= 0) return false;
    std::vector<unsigned char> rgba((size_t)w * (size_t)h * 4);
    const size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i) {
        rgba[i * 4 + 0] = bgra[i * 4 + 2];
        rgba[i * 4 + 1] = bgra[i * 4 + 1];
        rgba[i * 4 + 2] = bgra[i * 4 + 0];
        rgba[i * 4 + 3] = 255;   // DIB alpha is 0, not a real transparency value
    }
    png.clear();
    png.reserve(rgba.size());
    stbi_write_png_to_func([](void* ctx, void* data, int size) {
        auto* out = (std::vector<unsigned char>*)ctx;
        const auto* p = (const unsigned char*)data;
        out->insert(out->end(), p, p + size);
    }, &png, w, h, 4, rgba.data(), w * 4);
    return !png.empty();
}

namespace {

// L-B: the 0.7.4 automatic probe costs two full-screen staging copies + a Map
// (a forced GPU sync) per menu open, plus ~14 log lines. It is a diagnostic,
// not a feature, so it is off unless PBZFM_PROBE_RENDER is set. With the
// variable set the behavior is identical to 0.7.4; PBZFM_PROBE_ALPHA stays a
// separate switch for the host visual regression (pixel readback only).
static bool ProbeRenderEnabled() {
    static const bool on = getenv("PBZFM_PROBE_RENDER") != nullptr;
    return on;
}

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

// 0.8.3: NVIDIA Instant Replay / ShadowPlay compatibility. The NVIDIA driver
// enumerates top-level windows and calls GetWindowDisplayAffinity; any window
// that reports something other than WDA_NONE is treated as protected content and
// makes the driver pause/disable Instant Replay for the whole process. Therefore
// the overlay stays WDA_NONE by default, and capture exclusion is opt-in via
// [framework] capture_exclude - only applied while the menu is actually visible.
void SetCaptureExclusion(bool on, const char* why) {
    if (!g_ov.hwnd || g_ov.captureExcluded == on) return;
    if (SetWindowDisplayAffinity(g_ov.hwnd, on ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE)) {
        g_ov.captureExcluded = on;
        Log("[ov] capture exclusion %s (%s)", on ? "on" : "off", why);
    } else {
        Log("[ov] WARNING: SetWindowDisplayAffinity(%s) failed err=%lu (%s)",
            on ? "WDA_EXCLUDEFROMCAPTURE" : "WDA_NONE", GetLastError(), why);
    }
}

// Full composited-desktop capture of the game window region: DWM hands us the
// final image, so the menu overlay itself is in the shot - N卡/PixPin style
// global tools cannot run while the menu owns the input, this is the escape.
static void CaptureGameScreen() {
    GameWindow* gw = g_ov.gw;
    if (!gw || gw->w <= 0 || gw->h <= 0) return;

    std::vector<unsigned char> png;
    bool ok = false;
    // 0.8.3: capture exclusion is opt-in and only active while the menu is
    // visible; the built-in screenshot deliberately includes the menu, so drop
    // it for the BitBlt and restore it afterwards.
    const bool hadExclusion = g_ov.captureExcluded;
    if (hadExclusion) SetCaptureExclusion(false, "built-in screenshot");
    HDC screen = GetDC(nullptr);
    if (screen) {
        HDC mem = CreateCompatibleDC(screen);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = gw->w;
        bi.bmiHeader.biHeight = -gw->h;   // top-down rows
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp && bits) {
            HGDIOBJ old = SelectObject(mem, bmp);
            BitBlt(mem, 0, 0, gw->w, gw->h, screen, gw->x, gw->y, SRCCOPY);
            SelectObject(mem, old);
            ok = EncodeOpaqueBgraPng((const unsigned char*)bits, gw->w, gw->h, png);
        }
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
    }
    if (hadExclusion) SetCaptureExclusion(true, "built-in screenshot done");
    if (!ok) {
        Log("[ov] screenshot FAILED (%dx%d)", gw->w, gw->h);
        return;
    }

    std::wstring dir = UserStateDir() + L"\\Screenshots";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t wide[MAX_PATH]{};
    swprintf(wide, MAX_PATH, L"%s\\PBZFM_%04u%02u%02u_%02u%02u%02u.png", dir.c_str(),
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::ofstream file(wide, std::ios::binary);   // wide path: immune to the ANSI codepage
    file.write((const char*)png.data(), (std::streamsize)png.size());
    ok = (bool)file;
    Log("[ov] screenshot %ls (%dx%d, %zu bytes)", wide, gw->w, gw->h, png.size());
}

// H7: window classes must be registered under the DLL's own module (the game
// exe's HINSTANCE was the old (wrong) owner) and that same handle is required to
// unregister the class at shutdown.
HMODULE OverlayModule() {
    static HMODULE m = [] {
        HMODULE h = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)&OverlayModule, &h);
        return h;
    }();
    return m;
}

void UnregisterOverlayWindowClass();   // H7: definition follows CleanupGraphics

bool CreateOverlayWindow() {
    const HMODULE self = OverlayModule();
    if (!self) {
        Log("[ov] failed to resolve own module for the overlay window class");
        return false;
    }
    // H7: a unique class name means a hot-reloaded DLL can never pick up the atom
    // registered by its previous instance (whose OverlayWndProc is unmapped).
    wchar_t cls[96];
    swprintf(cls, 96, L"%s_%08lX_%llX", kOverlayClassBase, (unsigned long)GetCurrentProcessId(),
             (unsigned long long)GetTickCount64());
    g_ov.className = cls;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = (HINSTANCE)self;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = g_ov.className.c_str();
    if (!RegisterClassExW(&wc)) {
        // H7: refuse rather than reuse a same-named class - it could be owned by
        // someone else or by an older instance of this DLL.
        const DWORD err = GetLastError();
        Log("[ov] ERROR: RegisterClassEx failed err=%lu (class=%ls) - overlay aborted", err, cls);
        g_ov.className.clear();
        return false;
    }
    g_ov.classRegistered = true;
    g_ov.classInstance = (HINSTANCE)self;

    g_ov.w = g_ov.gw->w;
    g_ov.h = g_ov.gw->h;
    g_ov.hwnd = CreateWindowExW(
        WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        g_ov.className.c_str(), L"PBZFM Overlay", WS_POPUP,
        g_ov.gw->x, g_ov.gw->y, g_ov.w, g_ov.h,
        nullptr, nullptr, (HINSTANCE)self, nullptr);
    if (!g_ov.hwnd) {
        Log("[ov] CreateWindowEx failed err=%lu", GetLastError());
        // The class atom stays until OverlayStop/cleanup; leaving it registered
        // is harmless (unique name) but we still drop it when no window uses it.
        UnregisterOverlayWindowClass();
        return false;
    }
    g_ov.captureExcluded = false;   // fresh window: affinity is WDA_NONE
    Log("[ov] overlay window created (%dx%d at %d,%d, class=%ls)", g_ov.w, g_ov.h, g_ov.gw->x, g_ov.gw->y, cls);

    // 0.8.3: do NOT set WDA_EXCLUDEFROMCAPTURE at creation. A hidden-but-marked
    // overlay is enough for the NVIDIA driver to refuse Instant Replay for the
    // whole process (see SetCaptureExclusion). Default is WDA_NONE; the setting
    // is applied only while the menu is visible if the user opted in.
    Log("[ov] overlay capture affinity: WDA_NONE (NVIDIA Instant Replay compatible)");
    return true;
}

bool LoadGraphicsApis(PFN_D3D11CreateDevice* d3dCreate, PFN_CreateDXGIFactory2* factory2,
                      PFN_DCompositionCreateDevice* dcompCreate, PFN_D3DCompile* d3dCompile) {
    // M11: bare LoadLibraryW resolves against the game directory first, so a
    // planted d3d11.dll could win; System32-only loading pins the OS copy.
    // Handles are cached in g_ov and reused by a device rebuild, then freed in
    // CleanupGraphics (the old code leaked every handle and loaded d3dcompiler
    // twice).
    wchar_t sysDir[MAX_PATH]{};
    if (!GetSystemDirectoryW(sysDir, MAX_PATH)) {
        Log("[ov] GetSystemDirectoryW failed err=%lu", GetLastError());
        return false;
    }
    auto load = [&](HMODULE& slot, const wchar_t* name) {
        if (slot) return true;   // already loaded by a previous (re)build
        std::wstring path = std::wstring(sysDir) + L"\\" + name;
        slot = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!slot) Log("[ov] load %ls failed err=%lu", path.c_str(), GetLastError());
        return slot != nullptr;
    };
    if (!load(g_ov.hD3d11, L"d3d11.dll") || !load(g_ov.hDxgi, L"dxgi.dll") ||
        !load(g_ov.hDcomp, L"dcomp.dll") || !load(g_ov.hD3dc, L"d3dcompiler_47.dll")) {
        return false;
    }
    *d3dCreate = (PFN_D3D11CreateDevice)GetProcAddress(g_ov.hD3d11, "D3D11CreateDevice");
    *factory2 = (PFN_CreateDXGIFactory2)GetProcAddress(g_ov.hDxgi, "CreateDXGIFactory2");
    *dcompCreate = (PFN_DCompositionCreateDevice)GetProcAddress(g_ov.hDcomp, "DCompositionCreateDevice");
    *d3dCompile = (PFN_D3DCompile)GetProcAddress(g_ov.hD3dc, "D3DCompile");
    if (!*d3dCreate || !*factory2 || !*dcompCreate || !*d3dCompile) {
        Log("[ov] graphics proc resolve failed");
        return false;
    }
    return true;
}

// M12: a removed/reset device reports through these HRESULTs; any other failure
// is a per-frame hiccup that must not trigger a full rebuild.
bool IsDeviceLossHr(HRESULT hr) {
    return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET;
}

// Flip model: buffer 0 always refers to the current back buffer, so one RTV
// serves every frame. Retry lazily if the swap chain was just resized.
bool EnsureRtv() {
    if (g_ov.rtv) return true;
    ComPtr<ID3D11Texture2D> tex;
    HRESULT hr = g_ov.sc->GetBuffer(0, IID_PPV_ARGS(tex.GetAddressOf()));
    if (FAILED(hr)) {
        Log("[ov] GetBuffer(0) failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    hr = g_ov.dev->CreateRenderTargetView(tex.Get(), nullptr, g_ov.rtv.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        Log("[ov] CreateRenderTargetView failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    return true;
}

bool ResizeSwapchain(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    g_ov.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    g_ov.rtv.Reset();
    HRESULT hr = g_ov.sc->ResizeBuffers(0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
        Log("[ov] ResizeBuffers(%d,%d) failed hr=0x%08lX", w, h, (unsigned long)hr);
        return false;
    }
    g_ov.w = w;
    g_ov.h = h;
    // H-A: the staging texture must match the new back buffer exactly; keeping
    // the old one would make CopyResource fail on every probe.
    g_ov.probeStaging.Reset();
    g_ov.rtv.Reset();
    EnsureRtv();
    Log("[ov] swapchain resized to %dx%d", w, h);
    return true;
}

bool InitD3DAndComposition() {
    PFN_D3D11CreateDevice d3dCreate = nullptr;
    PFN_CreateDXGIFactory2 factory2 = nullptr;
    PFN_DCompositionCreateDevice dcompCreate = nullptr;
    PFN_D3DCompile d3dCompile = nullptr;
    if (!LoadGraphicsApis(&d3dCreate, &factory2, &dcompCreate, &d3dCompile)) return false;

    D3D_FEATURE_LEVEL fl{};
    HRESULT hr = d3dCreate(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                           D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                           g_ov.dev.GetAddressOf(), &fl, g_ov.ctx.GetAddressOf());
    if (FAILED(hr)) {
        Log("[ov] D3D11CreateDevice failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    Log("[ov] D3D11 device ready (feature level 0x%04X)", (unsigned)fl);

    ComPtr<IDXGIFactory2> factory;
    hr = factory2(0, IID_PPV_ARGS(factory.GetAddressOf()));
    if (FAILED(hr)) {
        Log("[ov] CreateDXGIFactory2 failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = (UINT)g_ov.w;
    sd.Height = (UINT)g_ov.h;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    hr = factory->CreateSwapChainForComposition(g_ov.dev.Get(), &sd, nullptr, g_ov.sc.GetAddressOf());
    if (FAILED(hr)) {
        Log("[ov] CreateSwapChainForComposition failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    ComPtr<IDXGIDevice> dxgiDev;
    g_ov.dev.As(&dxgiDev);
    hr = dcompCreate(dxgiDev.Get(), IID_PPV_ARGS(g_ov.ddev.GetAddressOf()));
    if (FAILED(hr)) {
        Log("[ov] DCompositionCreateDevice failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    hr = g_ov.ddev->CreateTargetForHwnd(g_ov.hwnd, TRUE, g_ov.dtarget.GetAddressOf());
    if (FAILED(hr)) {
        Log("[ov] CreateTargetForHwnd failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    hr = g_ov.ddev->CreateVisual(g_ov.dvisual.GetAddressOf());
    if (SUCCEEDED(hr)) hr = g_ov.dvisual->SetContent(g_ov.sc.Get());
    if (SUCCEEDED(hr)) hr = g_ov.dtarget->SetRoot(g_ov.dvisual.Get());
    if (SUCCEEDED(hr)) hr = g_ov.ddev->Commit();
    if (FAILED(hr)) {
        Log("[ov] dcomp visual tree failed hr=0x%08lX", (unsigned long)hr);
        return false;
    }
    EnsureRtv();
    Log("[ov] DirectComposition target ready (composition swapchain)");
    return true;
}

bool InitPremulPipeline() {
    // M11: reuse the handle LoadGraphicsApis cached; loading d3dcompiler here
    // again leaked a second reference on every (re)build.
    if (!g_ov.hD3dc) return false;
    PFN_D3DCompile d3dCompile = (PFN_D3DCompile)GetProcAddress(g_ov.hD3dc, "D3DCompile");
    if (!d3dCompile) return false;

    // Fullscreen triangle in the premultiply blend pass: out.rgb = dest.rgb * dest.a
    // (blend factors ZERO / DEST_ALPHA), out.a = dest.a (ZERO / ONE).
    const char* vsSrc = R"SHADER(
struct VSOut { float4 pos : SV_POSITION; };
VSOut main(uint vid : SV_VertexID) {
    float2 uv = float2((vid << 1) & 2, vid & 2);
    VSOut o;
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    return o;
})SHADER";
    const char* psSrc = "float4 main() : SV_Target { return 0; }";

    ComPtr<ID3DBlob> code, err;
    HRESULT hr = d3dCompile(vsSrc, strlen(vsSrc), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), err.GetAddressOf());
    if (FAILED(hr)) { Log("[ov] premul VS compile failed hr=0x%08lX", (unsigned long)hr); return false; }
    hr = g_ov.dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, g_ov.fsVs.GetAddressOf());
    if (FAILED(hr)) return false;
    code.Reset();
    hr = d3dCompile(psSrc, strlen(psSrc), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, code.GetAddressOf(), err.ReleaseAndGetAddressOf());
    if (FAILED(hr)) { Log("[ov] premul PS compile failed hr=0x%08lX", (unsigned long)hr); return false; }
    hr = g_ov.dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, g_ov.fsPs.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_DEST_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = g_ov.dev->CreateBlendState(&bd, g_ov.premulBs.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    hr = g_ov.dev->CreateRasterizerState(&rd, g_ov.rs.GetAddressOf());
    return SUCCEEDED(hr);
}

// ---- fonts (v0.7.0) ---------------------------------------------------------
// Base font: the user's pick (cfg.fontFile, a stem from <ModRoot>\fonts or
// <UserStateDir>\fonts) wins, then the system CJK chain. The complementary
// script and the FontAwesome icon font (assets/fonts/fa-solid-900.ttf, see
// FONT-AWESOME-LICENSE.txt) are merged into the same atlas; ImGui 1.92 loads
// glyphs on demand, so language / font switches need no range tables.

ImFont* AddFontFileW(const std::wstring& path, float size, const ImFontConfig* cfg) {
    // Read through _wfopen: mod paths can contain non-ASCII (Chinese game
    // installs), which fopen's ANSI codepage would mangle.
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return nullptr;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return nullptr; }
    void* data = malloc((size_t)n);   // ownership passes to the atlas
    if (fread(data, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(data); return nullptr; }
    fclose(f);
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, n, size, cfg);
}

std::wstring FontPathWide(const char* utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, 0);
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w.data(), n);
    return w;
}

ImFont* TryUserFont(const char* stemUtf8, float size) {
    if (!stemUtf8 || !*stemUtf8) return nullptr;
    const std::wstring stem = FontPathWide(stemUtf8);
    const std::wstring dirs[2] = { ModRoot() + L"\\fonts", UserStateDir() + L"\\fonts" };
    for (const std::wstring& dir : dirs) {
        for (const wchar_t* ext : { L".ttf", L".otf" }) {
            if (ImFont* f = AddFontFileW(dir + L"\\" + stem + ext, size, nullptr)) return f;
        }
    }
    return nullptr;
}

// (Re)builds the font sources. Returns false only when nothing could be
// loaded (the caller then falls back to the ImGui default font).
bool AddFontSet(float baseSize) {
    ImGuiIO& io = ImGui::GetIO();
    static const char* const kYahei = "C:/Windows/Fonts/msyh.ttc";
    static const char* const kMalgun = "C:/Windows/Fonts/malgun.ttf";
    static const char* const kFallback = "C:/Windows/Fonts/segoeui.ttf";
    static const char* const kYaheiBold = "C:/Windows/Fonts/msyhbd.ttc";
    static const char* const kMalgunBold = "C:/Windows/Fonts/malgunbd.ttf";
    // L-D: judge by the *effective* language, not the raw ini value - with
    // "auto" (or an unknown tag, which resolves to en-US) cfg.language alone
    // never says ko-KR even when the system language made Korean the active UI.
    const bool koreanUi = g_ov.i18n && strcmp(g_ov.i18n->Current(), "ko-KR") == 0;
    const char* primary = koreanUi ? kMalgun : kYahei;
    const char* primaryBold = koreanUi ? kMalgunBold : kYaheiBold;
    const char* other = koreanUi ? kYahei : kMalgun;   // merged for the other script

    ImFont* base = nullptr;
    std::string baseName;
    if (g_ov.cfg && !g_ov.cfg->fontFile.empty()) {
        if ((base = TryUserFont(g_ov.cfg->fontFile.c_str(), baseSize))) baseName = g_ov.cfg->fontFile;
        else Log("[ov] user font '%s' not found in fonts dirs - using the system chain",
                 g_ov.cfg->fontFile.c_str());
    }
    if (!base) {
        const char* chain[] = { primary, primaryBold, other, kFallback };
        for (const char* cand : chain) {
            if ((base = AddFontFileW(FontPathWide(cand), baseSize, nullptr))) {
                baseName = cand;
                break;
            }
        }
    }
    if (!base) return false;
    Log("[ov] font loaded: %s (%.0fpx)", baseName.c_str(), baseSize);

    // Merge glyphs the base font cannot cover.
    const bool baseIsYahei = baseName == kYahei || baseName == kYaheiBold || baseName == kFallback;
    const bool baseIsUserFont = g_ov.cfg && baseName == g_ov.cfg->fontFile;
    ImFontConfig merge;
    merge.MergeMode = true;
    const char* mergeFont = baseIsYahei ? kMalgun : kYahei;
    if (AddFontFileW(FontPathWide(mergeFont), baseSize, &merge)) {
        Log("[ov] font merged: %s (runtime language switch keeps glyphs)", mergeFont);
    }
    if (baseIsUserFont) {
        // A user font can be anything: merge BOTH CJK scripts so every UI
        // language still renders while the custom font covers Latin.
        ImFontConfig merge2;
        merge2.MergeMode = true;
        const char* second = baseIsYahei ? kYahei : kMalgun;
        if (AddFontFileW(FontPathWide(second), baseSize, &merge2)) {
            Log("[ov] font merged: %s (user-font CJK fallback)", second);
        }
    }
    // Icon glyphs (xmark / check / keyboard / ...).
    if (AddFontFileW(RootFile(L"fonts\\fa-solid-900.ttf"), baseSize, &merge)) {
        Log("[ov] icon font merged: fa-solid-900.ttf");
    } else {
        Log("[ov] WARNING: icon font not found (fonts\\fa-solid-900.ttf) - icons render as '?'");
    }
    return true;
}

void ReloadFonts() {
    if (!g_ov.imguiReady) return;
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const float size = g_ov.cfg ? std::clamp(g_ov.cfg->fontSize, 14.0f, 26.0f) : 18.0f;
    if (!AddFontSet(size)) {
        io.Fonts->AddFontDefault();
        Log("[ov] font reload fell back to the ImGui default font");
    }
    // The dx11 backend picks up the new atlas on the next NewFrame; drop the
    // cached device objects so no stale SRV survives the swap.
    ImGui_ImplDX11_InvalidateDeviceObjects();
    ImGui_ImplDX11_CreateDeviceObjects();
    Log("[ov] fonts reloaded (size=%.0f)", size);
}

bool InitImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendPlatformName = "pbzfm_dc_overlay";
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    // M5: the font used to be chosen once at startup, so switching to ko-KR at
    // runtime kept YaHei and Hangul rendered as boxes. Load the primary font for
    // the STARTUP language, then MERGE the other script's font into the same
    // atlas: ImGui 1.92 loads glyphs on demand (RendererHasTextures), so a live
    // language switch needs neither an atlas rebuild nor a new texture.
    if (!AddFontSet(g_ov.cfg ? g_ov.cfg->fontSize : 18.0f)) {
        io.Fonts->AddFontDefault();
        Log("[ov] WARNING: no system font found, falling back to ImGui default (CJK will show boxes)");
    }

    if (!ImGui_ImplDX11_Init(g_ov.dev.Get(), g_ov.ctx.Get())) {
        Log("[ov] ImGui_ImplDX11_Init failed");
        return false;
    }

    theme::ApplyPbzTheme(g_ov.cfg ? g_ov.cfg->uiOpacity : 0.94f);
    theme::ApplyThemeByName(g_ov.cfg ? g_ov.cfg->theme : "ink");   // themes\<name>.json overrides

    g_ov.imguiReady = true;
    Log("[ov] ImGui ready (backend dx11, dynamic CJK fonts)");
    return true;
}

void SetVisible(bool v);   // defined below RenderFrame; used by device rebuild

// 0.7.6: one writable target (Documents\PBZ\PBZFM\PBZFM.ini), written as a delta
// against the shipped template. A failed write must never look like a
// successful one: no "saved" line, no success toast, and the in-memory values
// stay valid for this run. The close path saves silently, so its failure is
// stashed and the next menu open reports it once.
bool SaveConfig(const char* why, bool toast) {
    if (!g_ov.cfg || !g_ov.cfgBase) return false;
    if (g_ov.cfg->SaveDelta(g_ov.iniPath, *g_ov.cfgBase)) {
        Log("[ov] config saved (%s): %ls", why, g_ov.iniPath.c_str());
        g_ov.ui.pendingSaveFailed = false;
        if (toast) g_ov.ui.PushToast(g_ov.i18n ? g_ov.i18n->T("saved") : "Saved");
        return true;
    }
    Log("ERROR: config save failed (%s): %ls - the user config folder is not writable; "
        "this run keeps the new settings in memory, they will be lost on restart",
        why, g_ov.iniPath.c_str());
    if (toast) g_ov.ui.PushToast(g_ov.i18n ? g_ov.i18n->T("save_failed") : "Save failed");
    else g_ov.ui.pendingSaveFailed = true;
    return false;
}

void ResetD3DObjects() {
    g_ov.probeStaging.Reset();   // H-A: bound to the device being torn down
    g_ov.rtv.Reset();
    g_ov.fsVs.Reset();
    g_ov.fsPs.Reset();
    g_ov.premulBs.Reset();
    g_ov.rs.Reset();
    g_ov.sc.Reset();
    g_ov.dvisual.Reset();
    g_ov.dtarget.Reset();
    g_ov.ddev.Reset();
    g_ov.ctx.Reset();
    g_ov.dev.Reset();
}

// M12: recovery from DXGI_ERROR_DEVICE_REMOVED / DEVICE_RESET. Tears the ImGui
// context + backend down with the dead device (so its textures die with it) and
// rebuilds device, composition, pipeline and backend on the same render thread.
// A failure leaves graphicsLost set: the menu stays inert rather than drawing
// into dead objects or a null RTV.
bool RebuildGraphics(const char* why) {
    Log("[ov] %s - rebuilding the private device", why);
    if (g_ov.visible) SetVisible(false);   // restores raw input/cursor and saves state
    TexturesShutdown();
    if (g_ov.imguiReady) {
        ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext();
        g_ov.imguiReady = false;
    }
    ResetD3DObjects();
    if (!InitD3DAndComposition()) return false;
    if (!InitPremulPipeline()) return false;
    if (!InitImGui()) return false;
    QueryPerformanceCounter(&g_ov.qpcLast);   // no giant dt on the resumed frame
    Log("[ov] device rebuilt");
    return true;
}

void RenderFrame() {
    if (g_ov.rebuildPending) {
        g_ov.rebuildPending = false;
        if (!RebuildGraphics("device removed/reset")) {
            g_ov.graphicsLost = true;
            Log("[ov] ERROR: device rebuild failed - overlay disabled until restart");
            SetVisible(false);
            return;
        }
    }
    if (!g_ov.rtv && !EnsureRtv()) {
        // M12: never render into a null RTV. A removed device queues a rebuild;
        // any other failure just retries lazily on the next frame.
        if (g_ov.dev && FAILED(g_ov.dev->GetDeviceRemovedReason()))
            g_ov.rebuildPending = true;
        return;
    }

    ImGuiIO& io = ImGui::GetIO();

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    float dt = (float)((double)(now.QuadPart - g_ov.qpcLast.QuadPart) / (double)g_ov.qpcFreq.QuadPart);
    g_ov.qpcLast = now;
    dt = std::clamp(dt, 1.0f / 240.0f, 0.1f);

    // Focus watchdog while the menu is open. Win/Alt-Tab away: the hooks pass
    // input through (input.cpp GameHasForeground) and the steal keeps the
    // camera frozen. Back on the game window: reclaim everything the
    // re-activation can have taken - the game re-registers raw input (its
    // camera then tracks the mouse with the menu open, in-game 2026-11-01),
    // re-asserts its cursor clip, and its input stack can re-hook itself
    // ahead of us in the LL chain. The 4 Hz poll covers re-registrations
    // without an activation edge (Steam Input does this at any time).
    bool gameFg = g_ov.gw->hwnd && GetForegroundWindow() == g_ov.gw->hwnd;
    if (gameFg && !g_ov.gameWasFg) {
        // LL 钩子链插队、解除裁剪和 Raw Input 重抢都只属于 OS 钩子路径。
        // 引擎模式按 contract 不碰 Raw Input（见 engine_port.h）：冻结全部由引擎后端负责。
        if (EnginePortActive()) {
            Log("[ov] game regained foreground (engine mode)");
        } else {
            InputRehook();
            g_ov.gw->UnclipCursor();
            bool restolen = !RawMouseIsOurs();
            if (restolen) StealGameRawInput();
            Log("[ov] game regained foreground - %sraw re-steal + rehook + unclip",
                restolen ? "" : "no ");
        }
    }
    g_ov.gameWasFg = gameFg;
    if (!EnginePortActive() && now.QuadPart >= g_ov.rawWatchNext.QuadPart) {
        g_ov.rawWatchNext.QuadPart = now.QuadPart + g_ov.qpcFreq.QuadPart / 4;
        if (!RawMouseIsOurs()) StealGameRawInput();
    }

    InputEvent ev;
    bool gotPos = false;
    while (InputPop(&ev)) {
        switch (ev.type) {
            case InputEvent::Key: io.AddKeyEvent((ImGuiKey)ev.key, ev.down); break;
            case InputEvent::Btn:
                // B3: never hand ImGui an index outside 0..ImGuiMouseButton_COUNT-1
                // (AddMouseButtonEvent's assert is compiled out in Release and
                // would write past MouseDown[5]). Any source - hooks, test
                // injection, a future backend - is filtered here once.
                if (ev.key < 0 || ev.key >= ImGuiMouseButton_COUNT) {
                    static bool warned = false;
                    if (!warned) {
                        warned = true;
                        Log("[ov] dropped out-of-range mouse button %d (valid 0..%d)", ev.key,
                            ImGuiMouseButton_COUNT - 1);
                    }
                    break;
                }
                io.AddMouseButtonEvent(ev.key, ev.down);
                break;
            case InputEvent::Wheel: io.AddMouseWheelEvent(ev.wx, ev.wy); break;
            case InputEvent::Char:
                // One UTF-16 unit per call; ImGui merges surrogate pairs fed in
                // sequence (InputQueueSurrogate).
                if (ev.wch[0]) io.AddInputCharacterUTF16((ImWchar16)ev.wch[0]);
                if (ev.wch[1]) io.AddInputCharacterUTF16((ImWchar16)ev.wch[1]);
                break;
            case InputEvent::Move: {
                POINT p{ (LONG)ev.wx, (LONG)ev.wy };
                ScreenToClient(g_ov.hwnd, &p);
                io.AddMousePosEvent((float)p.x, (float)p.y);
                gotPos = true;
                break;
            }
        }
    }
    if (!gotPos && !g_ov.mousePosValid) {
        // Seed once per open from the real cursor; afterwards the position
        // comes from the hook's Move events - the real cursor is frozen, so
        // polling it every frame would snap the menu cursor back.
        POINT p{};
        GetCursorPos(&p);
        ScreenToClient(g_ov.hwnd, &p);
        io.AddMousePosEvent((float)p.x, (float)p.y);
    }
    g_ov.mousePosValid = true;

    if (g_inputReset.exchange(0, std::memory_order_acq_rel)) {
        // The passthrough borrow window let keys through to a capture tool;
        // ImGui's idea of the keyboard is stale the moment isolation resumes
        // (modifier-downs fed before the chord, mouse buttons clicked there).
        io.ClearInputKeys();
        // B3: the borrow window also lets XButton down/up reach the tool, so a
        // side-button can be left "down" in ImGui (ClearInputKeys skips mouse
        // keys). Clear the mouse state too; it invalidates MousePos, so reseed
        // the position from the (frozen) real cursor to keep the menu cursor.
        io.ClearInputMouse();
        InputResetDropStats();   // L1: a reset is a new input session for the counters
        POINT mp{};
        GetCursorPos(&mp);
        ScreenToClient(g_ov.hwnd, &mp);
        io.AddMousePosEvent((float)mp.x, (float)mp.y);
    }

    // Heartbeat: this frame consumed everything the hooks queued. The hook
    // thread disarms the swallow when this goes silent for >2 s (render thread
    // dead or wedged), so the user can never be stranded by a frozen menu.
    InputPumpHeartbeat();

    if (now.QuadPart >= g_ov.diagNext.QuadPart) {
        g_ov.diagNext.QuadPart = now.QuadPart + g_ov.qpcFreq.QuadPart;
        POINT rp{};
        GetCursorPos(&rp);
        Log("[ov] diag: hookMoves=%d imgui=(%.0f,%.0f) real=(%ld,%ld) present<=%.1fms openT=%.2f",
            g_hookMoves.exchange(0, std::memory_order_relaxed),
            io.MousePos.x, io.MousePos.y, rp.x, rp.y, g_ov.presentMaxMs, g_ov.ui.openT);
        g_ov.presentMaxMs = 0.0f;
    }
    io.DisplaySize = ImVec2((float)g_ov.w, (float)g_ov.h);
    io.DisplayFramebufferScale = ImVec2(1, 1);
    io.DeltaTime = dt;
    // v0.7.0: panel fade-in (DrawMenu reads MenuUi::openT).
    if (g_ov.ui.openT < 1.0f) g_ov.ui.openT = std::min(1.0f, g_ov.ui.openT + dt / 0.12f);

    // Key capture result -> stash into MenuUi. The capture modal (DrawMenu)
    // shows the captured key, checks conflicts and only applies it on the
    // user's confirmation; ApplyCapture runs under the frame's registry lock.
    UINT captured = g_capturedVk.exchange(0, std::memory_order_acq_rel);
    if (captured) {
        if (g_ov.ui.captureWaiting) {
            g_ov.ui.captureWaiting = false;
            g_ov.ui.captureResult = true;
            g_ov.ui.captureVk = captured;
            g_ov.ui.captureMods = g_capturedMods.load(std::memory_order_acquire) & 0xFu;
            Log("[ov] key captured: %s (awaiting confirmation)", Config::VkName(captured));
        } else {
            // Nobody is waiting (the modal was dismissed while the hook was
            // collecting): drop the result and stop swallowing keys.
            g_capCfg = nullptr;
            g_capItem = nullptr;
            Log("[ov] dropped stale capture result (%s)", Config::VkName(captured));
        }
        g_captureMode.store(0, std::memory_order_relaxed);
        g_captureKind.store(CAP_NONE, std::memory_order_relaxed);
    }

    // v0.7.0: font settings changed -> rebuild the atlas here, before the next
    // frame (DrawMenu requests it; never rebuild mid-frame).
    if (g_ov.ui.requestFontReload) {
        g_ov.ui.requestFontReload = false;
        ReloadFonts();
    }

    TexturesProcessPending();   // v2 texture uploads + dispose reaping
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();

    // Esc handling moved into DrawMenu: with a popup open (capture modal,
    // combo list) Esc must close that popup, not the whole panel.
    DrawMenu(*g_ov.cfg, *g_ov.i18n, g_ov.ui, dt);
    if (g_ov.ui.requestSave) {
        g_ov.ui.requestSave = false;
        SaveConfig("menu action", true);
    }
    if (g_ov.ui.requestScreenshot) {
        g_ov.ui.requestScreenshot = false;
        CaptureGameScreen();
    }

    {
        int cx = g_btnCliX.load(std::memory_order_relaxed);
        int cy = g_btnCliY.load(std::memory_order_relaxed);
        if (cx >= 0) {
            POINT pt{ cx, cy };
            ClientToScreen(g_ov.hwnd, &pt);
            g_btnScrX.store(pt.x, std::memory_order_relaxed);
            g_btnScrY.store(pt.y, std::memory_order_relaxed);
        }
    }

    ImGui::Render();

    // ---- 0.7.4 探针：区分"没画"与"画了但看不见" ----
    // 默认关闭（L-B：PBZFM_PROBE_RENDER=1 才输出，见 ProbeRenderEnabled）。
    // 打开后的前三帧记录 ImDrawData 规模、Begin() 实际采用的面板矩形与不透明度、
    // 覆盖窗可见性/置顶状态；淡入完成（openT=1）那一帧再记一次，随后回读背缓冲像素。
    // 一条日志就能把问题钉死：
    //   vtx=0                     -> 这一帧 ImGui 什么都没生成（没画）
    //   矩形为 0 / 落在屏幕外      -> 布局把面板摆丢了
    //   vtx>0 但回读像素全 0       -> 画进了缓冲，可表面仍是全透明（混合被吞）
    //   vtx>0 且回读有非零值       -> 表面没问题，是系统合成/显示层面没显示出来
    auto LogDrawProbe = [](const char* tag, const ImDrawData* d) {
        Log("[ov] draw%s: cmds=%d vtx=%d idx=%d panel=(%.0f,%.0f %.0fx%.0f) alpha=%.2f "
            "openT=%.2f uiScale=%.2f disp=%.0fx%.0f windowVisible=%d topmost=%d",
            tag, d ? d->CmdListsCount : -1, d ? d->TotalVtxCount : -1, d ? d->TotalIdxCount : -1,
            g_ov.ui.panelRect[0], g_ov.ui.panelRect[1], g_ov.ui.panelRect[2], g_ov.ui.panelRect[3],
            g_ov.ui.panelAlpha, g_ov.ui.openT, g_ov.cfg ? g_ov.cfg->uiScale : 0.0f,
            (float)g_ov.w, (float)g_ov.h,
            IsWindowVisible(g_ov.hwnd) ? 1 : 0,
            (GetWindowLongPtrW(g_ov.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) ? 1 : 0);
    };
    const int frameIdx = g_ov.framesSinceOpen;
    const ImDrawData* dd = ImGui::GetDrawData();
    const bool probeOn = ProbeRenderEnabled();
    if (probeOn && frameIdx < 3) {
        ++g_ov.framesSinceOpen;
        char tag[12];
        snprintf(tag, sizeof(tag), "#%d", frameIdx);
        LogDrawProbe(tag, dd);
    }
    if (probeOn && !g_ov.drawFullLogged && g_ov.ui.openT >= 1.0f) {
        g_ov.drawFullLogged = true;
        LogDrawProbe("#full", dd);
    }

    ID3D11RenderTargetView* rtv = g_ov.rtv.Get();
    const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    g_ov.ctx->OMSetRenderTargets(1, &rtv, nullptr);
    g_ov.ctx->ClearRenderTargetView(rtv, clear);
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, (float)g_ov.w, (float)g_ov.h, 0.0f, 1.0f };
    g_ov.ctx->RSSetViewports(1, &vp);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    // premultiply for DirectComposition's premultiplied-alpha surface
    g_ov.ctx->OMSetBlendState(g_ov.premulBs.Get(), nullptr, 0xffffffff);
    g_ov.ctx->RSSetState(g_ov.rs.Get());
    g_ov.ctx->VSSetShader(g_ov.fsVs.Get(), nullptr, 0);
    g_ov.ctx->PSSetShader(g_ov.fsPs.Get(), nullptr, 0);
    g_ov.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_ov.ctx->IASetInputLayout(nullptr);
    g_ov.ctx->Draw(3, 0);

    LARGE_INTEGER p0{}, p1{};
    QueryPerformanceCounter(&p0);
    // PBZFM_PROBE_ALPHA=1: read back a few surface pixels (host visual regression
    // only) - logs straight BGRA right after the premul pass.
    static bool probe = getenv("PBZFM_PROBE_ALPHA") != nullptr;
    static int probeRuns = 0;
    // 0.7.4: 除了 PBZFM_PROBE_ALPHA 的 host 回归，每次打开后也自动回读两次，但必须
    // 等淡入完成（openT=1）——否则 alpha 还在 0 附近，回读必然是 0x00000000，会把
    // "淡入中"误判成"表面全透明"。采样点用菜单本帧真正提交的面板矩形。
    // L-B: 自动回读默认关闭（PBZFM_PROBE_RENDER=1 打开），host 回归不受影响。
    const bool autoProbe = probeOn && g_ov.visible && g_ov.ui.openT >= 1.0f &&
                           g_ov.autoProbeRuns < 2;
    if (autoProbe) ++g_ov.autoProbeRuns;
    if (((probe && probeRuns < 5) || autoProbe) && g_ov.visible && g_ov.dev && g_ov.ctx) {
        ++probeRuns;
        ComPtr<ID3D11Texture2D> backTex;
        if (SUCCEEDED(g_ov.sc->GetBuffer(0, IID_PPV_ARGS(backTex.GetAddressOf())))) {
            D3D11_TEXTURE2D_DESC td{};
            backTex->GetDesc(&td);
            td.Usage = D3D11_USAGE_STAGING;
            td.BindFlags = 0;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            td.MiscFlags = 0;
            // Flip-model GetBuffer(0) is stable, so one staging copy is reused -
            // but only while it still matches the buffer it is copied from.
            D3D11_TEXTURE2D_DESC cur{};
            if (g_ov.probeStaging) g_ov.probeStaging->GetDesc(&cur);
            if (g_ov.probeStaging &&
                (cur.Width != td.Width || cur.Height != td.Height || cur.Format != td.Format)) {
                g_ov.probeStaging.Reset();
            }
            if (!g_ov.probeStaging &&
                FAILED(g_ov.dev->CreateTexture2D(&td, nullptr, g_ov.probeStaging.GetAddressOf()))) {
                g_ov.probeStaging.Reset();
                Log("[ov] probe: staging texture creation failed - readback skipped");
            }
            if (g_ov.probeStaging) {
                // H-A: ID3D11DeviceContext::CopyResource returns void, so there is
                // no HRESULT to check (the audit's premise). The failures that
                // actually corrupt the scan - a removed device, or a staging copy
                // that no longer matches the back buffer - are checked here, and a
                // failed Map skips the scan instead of reading stale memory.
                g_ov.ctx->CopyResource(g_ov.probeStaging.Get(), backTex.Get());
                const HRESULT hrDev = g_ov.dev->GetDeviceRemovedReason();
                if (FAILED(hrDev)) {
                    Log("[ov] probe: device removed hr=0x%08lX - readback skipped",
                        (unsigned long)hrDev);
                    g_ov.probeStaging.Reset();
                } else {
                    D3D11_MAPPED_SUBRESOURCE m{};
                    const HRESULT hrMap = g_ov.ctx->Map(g_ov.probeStaging.Get(), 0, D3D11_MAP_READ, 0, &m);
                    if (FAILED(hrMap)) {
                        Log("[ov] probe: Map failed hr=0x%08lX - readback skipped",
                            (unsigned long)hrMap);
                    } else {
                        // H-A: sample bounds come from the staging texture itself
                        // (RowPitch/actual Width) instead of the window size.
                        D3D11_TEXTURE2D_DESC sd{};
                        g_ov.probeStaging->GetDesc(&sd);
                        const int bw = (int)sd.Width;
                        const int bh = (int)sd.Height;
                        auto px = [&](int x, int y) {
                            x = x < 0 ? 0 : (x >= bw ? bw - 1 : x);
                            y = y < 0 ? 0 : (y >= bh ? bh - 1 : y);
                            const unsigned* p = (const unsigned*)((const unsigned char*)m.pData +
                                                                  (size_t)y * m.RowPitch + (size_t)x * 4);
                            unsigned v = *p;
                            Log("[ov] probe px(%d,%d) = BGRA(0x%08X)", x, y, v);
                        };
                        const float px0 = g_ov.ui.panelRect[0];
                        const float py0 = g_ov.ui.panelRect[1];
                        const float pw = g_ov.ui.panelRect[2];
                        const float ph = g_ov.ui.panelRect[3];
                        if (pw > 8.0f && ph > 8.0f) {
                            px((int)(px0 + 40.0f), (int)(py0 + 12.0f));           // title bar
                            px((int)(px0 + 40.0f), (int)(py0 + ph * 0.5f));       // sidebar
                            px((int)(px0 + pw * 0.6f), (int)(py0 + ph * 0.5f));   // content
                            // 面板矩形内每 3 像素取样，统计 alpha 分布：
                            //   只有半透明底色 -> maxAlpha 约等于 panelAlpha*255、opaque≈0
                            //   文字/边框/控件在 -> opaque 明显大于 0（几千个）
                            const int y0 = std::max(0, (int)py0);
                            const int y1 = std::min((int)(py0 + ph), bh);
                            const int xa = std::max(0, (int)px0);
                            const int xb = std::min((int)(px0 + pw), bw);
                            int maxA = 0, opaquePx = 0, sampled = 0;
                            for (int y = y0; y < y1; y += 3) {
                                const unsigned* row = (const unsigned*)((const unsigned char*)m.pData +
                                                                        (size_t)y * m.RowPitch);
                                for (int x = xa; x < xb; x += 3) {
                                    const int a = (int)(row[x] >> 24);
                                    if (a > maxA) maxA = a;
                                    if (a >= 0x80) ++opaquePx;
                                    ++sampled;
                                }
                            }
                            Log("[ov] probe scan: rect=%d,%d..%d,%d sampled=%d maxAlpha=0x%02X opaque=%d",
                                xa, y0, xb, y1, sampled, maxA, opaquePx);
                        } else {
                            px(400, 63);    // title bar (host layout default)
                            px(300, 400);   // sidebar
                            px(500, 350);   // content
                        }
                        g_ov.ctx->Unmap(g_ov.probeStaging.Get(), 0);
                    }
                }
            }
        }
    }
    HRESULT hrPresent = g_ov.sc->Present(1, 0);
    HRESULT hrCommit = SUCCEEDED(hrPresent) ? g_ov.ddev->Commit() : hrPresent;
    // 0.7.4 探针：打开后的第一帧无论如何都记一次 Present/Commit 结果（旧代码只在
    // 失败时记录，成功=0x0 时看不出来到底有没有真正提交上去）。
    if (probeOn && frameIdx == 0)
        Log("[ov] present#0: present=0x%08lX commit=0x%08lX",
            (unsigned long)hrPresent, (unsigned long)hrCommit);
    QueryPerformanceCounter(&p1);
    float pms = (float)((double)(p1.QuadPart - p0.QuadPart) * 1000.0 / (double)g_ov.qpcFreq.QuadPart);
    if (pms > g_ov.presentMaxMs) g_ov.presentMaxMs = pms;
    if (FAILED(hrPresent) || FAILED(hrCommit)) {
        // M12: the old code discarded these HRESULTs and kept drawing on a dead
        // device. A removed/reset device queues a rebuild; other failures are
        // logged at most once a second so a transient hiccup cannot spam.
        bool lost = IsDeviceLossHr(hrPresent) || IsDeviceLossHr(hrCommit) ||
                    (g_ov.dev && FAILED(g_ov.dev->GetDeviceRemovedReason()));
        if (lost) {
            Log("[ov] device lost (present=0x%08lX commit=0x%08lX) - rebuild queued",
                (unsigned long)hrPresent, (unsigned long)hrCommit);
            g_ov.rebuildPending = true;
        } else {
            static LARGE_INTEGER lastLog{};
            if (p1.QuadPart - lastLog.QuadPart >= g_ov.qpcFreq.QuadPart) {
                lastLog = p1;
                Log("[ov] WARNING: present/commit failed (present=0x%08lX commit=0x%08lX)",
                    (unsigned long)hrPresent, (unsigned long)hrCommit);
            }
        }
    }
}

void SetVisible(bool v) {
    if (v == g_ov.visible) return;
    g_ov.visible = v;
    if (v) {
        // Arm the input heartbeat FIRST: the mod menu-open dispatch below runs
        // client code on this thread, and if it (or the first frame) never
        // returns, the hooks must see a stale heartbeat and give the user their
        // input back instead of swallowing it forever.
        InputArmHeartbeat();
        g_ov.framesSinceOpen = 0;   // 0.7.4 探针：新一次打开重新记录前几帧
        g_ov.drawFullLogged = false;
        g_ov.autoProbeRuns = 0;
        g_ov.gw->UpdateGeometry();
        if (g_ov.gw->w != g_ov.w || g_ov.gw->h != g_ov.h) {
            ResizeSwapchain(g_ov.gw->w, g_ov.gw->h);
        }
        // Apply the opt-in exclusion while the window is still hidden, so it is
        // already marked when it first becomes visible to the NVIDIA driver.
        SetCaptureExclusion(g_ov.cfg && g_ov.cfg->captureExclude, "menu opening");
        SetWindowPos(g_ov.hwnd, HWND_TOPMOST, g_ov.gw->x, g_ov.gw->y, g_ov.gw->w, g_ov.gw->h, SWP_NOACTIVATE);
        ShowWindow(g_ov.hwnd, SW_SHOWNA);
        if (EnginePortActive()) {
            // 方案 C：引擎后端负责冻结 look/move 和显示光标（真正的引擎调用
            // 在游戏线程执行）。本模式按 engine_port.h 的 contract 不碰 Raw Input、
            // 不动 ShowCursor 计数、不解除游戏的 ClipCursor。
            EnginePortSetMenuOpen(true);
            g_ov.cursorHiddenByUs = false;
            ImGui::GetIO().MouseDrawCursor = false;   // 系统光标由引擎显示，不画第二个
            // 没有钩子就没有"第一次移动"事件：先按当前光标位置播种一次，
            // 否则 ImGui 的 MousePos 会停在 -FLT_MAX，菜单要等鼠标动一下才能点。
            POINT seed{};
            if (GetCursorPos(&seed)) InputPushMoveScreen(seed.x, seed.y);
        } else {
            // The input hook freezes the real cursor and ImGui draws its own
            // (MouseDrawCursor), so the real one is hidden while the menu is open.
            // Only hide it when it was visible; a hidden (gameplay) cursor is left
            // untouched so closing our menu cannot break the game's cursor state.
            CURSORINFO ci{ sizeof(CURSORINFO) };
            if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)) {
                g_ov.gw->ShowCursor(false);
                g_ov.cursorHiddenByUs = true;
            } else {
                g_ov.cursorHiddenByUs = false;
            }
            g_ov.gw->UnclipCursor();
            StealGameRawInput();
            // The cursor sits over OUR overlay window, so its visibility follows
            // THIS thread's ShowCursor count - hiding it here never touches the
            // game's own bookkeeping (the game-thread drain wedged the game's
            // input state). ImGui draws the only cursor.
            ImGui::GetIO().MouseDrawCursor = true;
            while (ShowCursor(FALSE) >= 0) {}
        }
        // L3: a new session must seed its cursor from the real GetCursorPos, not
        // from Move events left unread when the previous session closed; L1
        // counters are per session as well.
        InputClearPendingMoves();
        InputResetDropStats();
        g_ov.mousePosValid = false;
        // v0.7.0: the panel fades in on every open; a fresh session also starts
        // with a clean toast queue and no stale capture modal.
        g_ov.ui.openT = 0.0f;
        g_ov.ui.toasts.clear();
        g_ov.ui.captureWaiting = false;
        g_ov.ui.captureResult = false;
        g_ov.ui.captureCfg = nullptr;
        g_ov.ui.captureItem = nullptr;
        // Seed the edge detector so the first frame after open does not count
        // as a "game regained foreground" transition.
        g_ov.gameWasFg = g_ov.gw->hwnd && GetForegroundWindow() == g_ov.gw->hwnd;
        QueryPerformanceCounter(&g_ov.qpcLast);
        // 0.7.3 诊断：现场反馈"按 F8 打不开"时，日志里只有这一行和紧随其后的
        // 关闭行，无法区分"窗口没摆上去 / 被别的窗口盖住 / 面板淡到看不见"。
        // 把覆盖窗真实矩形、TOPMOST 位、面板中心点的头部窗口（WindowFromPoint：
        // 返回的不是我们自己的 hwnd 就说明该点被别的窗口占着）一起记下来。
        RECT wr{};
        GetWindowRect(g_ov.hwnd, &wr);
        const POINT pc{ (wr.left + wr.right) / 2, (wr.top + wr.bottom) / 2 };
        const HWND atCenter = WindowFromPoint(pc);
        Log("[ov] menu open (hotkey, cursorHiddenByUs=%d, gameFg=%d, "
            "rect=(%ld,%ld)-(%ld,%ld) game=(%d,%d %dx%d) topmost=%d, wfp=%p ours=%d)",
            (int)g_ov.cursorHiddenByUs, (int)g_ov.gameWasFg,
            wr.left, wr.top, wr.right, wr.bottom,
            g_ov.gw->x, g_ov.gw->y, g_ov.gw->w, g_ov.gw->h,
            (int)((GetWindowLongW(g_ov.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0),
            (void*)atCenter, (int)(atCenter == g_ov.hwnd));
    } else {
        // H2: a pending key capture belongs to the open menu. Clear it on close
        // so (a) the hook stops swallowing gameplay keys and (b) the stale
        // (config,item) target cannot be written after the page is gone.
        g_captureMode.store(0, std::memory_order_relaxed);
        g_captureKind.store(CAP_NONE, std::memory_order_relaxed);
        g_captureIndex.store(-1, std::memory_order_relaxed);
        g_capturedVk.store(0, std::memory_order_release);
        g_capturedMods.store(0, std::memory_order_release);
        g_capCfg = nullptr;
        g_capItem = nullptr;
        g_ov.ui.captureWaiting = false;
        g_ov.ui.captureResult = false;
        g_ov.ui.captureCfg = nullptr;
        g_ov.ui.captureItem = nullptr;
        g_ov.ui.toasts.clear();

        ImGui::GetIO().MouseDrawCursor = false;
        if (EnginePortActive()) {
            // 方案 C：只让引擎线程解冻/恢复光标。Raw Input 按 contract 完全不动，
            // 关闭菜单后游戏的鼠标注册保持原样，不存在“还原表丢失→相机死”的路径。
            EnginePortSetMenuOpen(false);
            g_ov.cursorHiddenByUs = false;
        } else {
            // OS 模式：先还原 Raw Input（趁覆盖窗还在），再隐藏覆盖窗。
            RestoreGameRawInput();
            ShowCursor(TRUE);   // our queue: back to 0 (visible), exact undo of the open drain
        }
        ShowWindow(g_ov.hwnd, SW_HIDE);
        SetCaptureExclusion(false, "menu hidden");
        // L2: a key/button held while the menu is toggled off never produces a
        // queue event (the hook passes it to the game once closed), so ImGui
        // would keep it "down" until the next reset. Clear both here so a
        // reopen never starts with phantom held input.
        ImGui::GetIO().ClearInputKeys();
        ImGui::GetIO().ClearInputMouse();
        InputResetDropStats();
        if (!EnginePortActive() && g_ov.cursorHiddenByUs) {
            g_ov.gw->ShowCursor(true);   // force back to the pre-menu visible state
            g_ov.cursorHiddenByUs = false;
            // The posted restore runs on the game window thread; verify the
            // actual global cursor state one second later.
            QueryPerformanceCounter(&g_ov.qpcNow);
            g_ov.cursorVerifyAt.QuadPart = g_ov.qpcNow.QuadPart + g_ov.qpcFreq.QuadPart;
            g_ov.cursorVerifyPending = true;
        }
        // Closing always persists the session — but a read-only mod folder must
        // not pretend it did. SaveConfig() logs the ERROR and skips "saved".
        SaveConfig("menu close", false);
        SchemaSaveAllDirty();
        Log("[ov] menu closed");
    }
    g_menuOpen.store(v, std::memory_order_release);
    RegistryDispatchMenuEvent(v);   // v2 menu open/close listeners (render thread)
    if (v && !EnginePortActive()) InputRehook();   // jump our hooks to the LL chain front (see input.h)
}

void CleanupGraphics() {
    TexturesShutdown();   // SRVs reference the device being torn down below
    if (g_ov.imguiReady) {
        ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext();
        g_ov.imguiReady = false;
    }
    ResetD3DObjects();
    // M11: release the graphics DLL references exactly once, on the way down.
    auto release = [](HMODULE& h) {
        if (h) {
            FreeLibrary(h);
            h = nullptr;
        }
    };
    release(g_ov.hD3d11);
    release(g_ov.hDxgi);
    release(g_ov.hDcomp);
    release(g_ov.hD3dc);
    if (g_ov.hwnd) {
        DestroyWindow(g_ov.hwnd);
        g_ov.hwnd = nullptr;
    }
}

// H7: called only once the overlay window is destroyed (CleanupGraphics on the
// render thread) and the game WndProc restore has run (OverlayStop). Never while
// a window still uses the class - Windows refuses that, and the class must not
// linger after the DLL unloads.
void UnregisterOverlayWindowClass() {
    if (!g_ov.classRegistered) return;
    if (g_ov.hwnd) {
        Log("[ov] overlay window still alive - window class left registered");
        return;
    }
    if (!UnregisterClassW(g_ov.className.c_str(), g_ov.classInstance)) {
        Log("[ov] WARNING: UnregisterClassW failed err=%lu (class=%ls)", GetLastError(),
            g_ov.className.c_str());
    } else {
        Log("[ov] overlay window class unregistered");
    }
    g_ov.classRegistered = false;
    g_ov.classInstance = nullptr;
    g_ov.className.clear();
}

DWORD WINAPI RenderThread(LPVOID) {
    Log("[ov] render thread start");
    if (!CreateOverlayWindow()) return 1;
    if (!InitD3DAndComposition()) { CleanupGraphics(); return 1; }
    if (!InitPremulPipeline()) { Log("[ov] premul pipeline failed"); CleanupGraphics(); return 1; }
    if (!InitImGui()) { CleanupGraphics(); return 1; }
    QueryPerformanceFrequency(&g_ov.qpcFreq);
    QueryPerformanceCounter(&g_ov.qpcLast);
    Log("[ov] overlay ready - waiting for hotkey");

    bool gameValid = true;
    int findTick = 0;
    while (g_running.load(std::memory_order_relaxed)) {
        // H6: mod hotkey callbacks are queued by the keyboard hook and executed
        // here on the render thread (menu open or closed), never inside the LL
        // hook where a slow callback would stall all game input.
        RegistryFlushQueuedHotkeys();

        // M-C: the hook-thread fail-safe only raised a flag (it must not touch
        // rawState/rawList); grant it here, where the raw-input state is owned.
        if (g_ov.rawRestoreRequest.exchange(false, std::memory_order_acq_rel)) {
            Log("[ov] emergency input restore (heartbeat was stale) - handing input back");
            if (g_ov.visible) SetVisible(false);   // full close path (raw/engine + config)
            else if (!EnginePortActive()) RestoreGameRawInput();
        }

        if (g_ov.graphicsLost) {
            // M12: degraded mode - the menu cannot render, so swallow toggle
            // requests while gameplay hotkeys (above) and shutdown stay clean.
            g_wantToggle.store(false, std::memory_order_relaxed);
            g_closeRequest.store(false, std::memory_order_relaxed);
            Sleep(100);
            continue;
        }

        // 0.7.3 诊断：两种关闭源原来只会写 "menu closed (config saved)"，日志上
        // 分不出是谁关的。切换键关闭 = 又收到一次切换键按下边沿（0.7.2 实机日志里
        // F8 每次打开后 0.1~0.6s 就被关掉，就是卡在这一条上）；UI 关闭 = Esc /
        // 关闭按钮 / 手柄 B。只加一行日志，开关语义不变。
        if (g_wantToggle.exchange(false, std::memory_order_acq_rel)) {
            if (g_ov.visible) Log("[ov] menu close requested by hotkey");
            SetVisible(!g_ov.visible);
        }
        if (g_closeRequest.exchange(false, std::memory_order_acq_rel)) {
            if (g_ov.visible) Log("[ov] menu close requested by UI (Esc / close button / gamepad)");
            SetVisible(false);
        }

        if (g_ov.gw->Valid()) {
            if (!gameValid) Log("[ov] game window reacquired");
            gameValid = true;
            if (g_ov.gw->UpdateGeometry() && g_ov.visible) {
                SetWindowPos(g_ov.hwnd, HWND_TOPMOST, g_ov.gw->x, g_ov.gw->y, g_ov.gw->w, g_ov.gw->h, SWP_NOACTIVATE);
                if (g_ov.gw->w != g_ov.w || g_ov.gw->h != g_ov.h) ResizeSwapchain(g_ov.gw->w, g_ov.gw->h);
            }
        } else {
            if (gameValid) {
                SetVisible(false);
                Log("[ov] game window lost; reacquiring");
            }
            gameValid = false;
            if (++findTick >= 60 && g_ov.gw->Find()) findTick = 0;  // ~2 s
        }

        if (g_ov.visible) {
            MSG msg;
            while (PeekMessageW(&msg, g_ov.hwnd, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            RenderFrame();
        } else {
            if (g_ov.cursorVerifyPending) {
                QueryPerformanceCounter(&g_ov.qpcNow);
                if (g_ov.qpcNow.QuadPart >= g_ov.cursorVerifyAt.QuadPart) {
                    g_ov.cursorVerifyPending = false;
                    CURSORINFO ci{ sizeof(CURSORINFO) };
                    bool visible = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0;
                    Log("[ov] cursor verify (1s after close): visible=%d", (int)visible);
                }
            }
            Sleep(30);
        }
    }

    SetVisible(false);
    CleanupGraphics();
    Log("[ov] render thread exit");
    return 0;
}

} // namespace

// Hook-thread fail-safe (see input.cpp EmergencyDisarm): the render thread has
// stopped consuming input while the menu claims to be open. Drop the menu-open
// flag so both hooks stop swallowing and ask the render thread to hand raw
// input back.
// M-C: this runs inside a low-level hook, and rawState/rawList are owned by the
// render thread (open, close, 4 Hz re-steal). Calling RestoreGameRawInput here
// would mutate a std::vector concurrently with those paths, so this only records
// the request; the single writer grants it on its next tick (RenderThread).
// Nothing here touches windows either: window APIs would block on a wedged
// window thread. If the render thread never recovers, keys/buttons reach the
// game immediately but the raw mouse stays registered on the overlay (camera
// frozen) until the game restarts - the old code traded that rare case for a
// data race.
void OverlayEmergencyInputRestore() {
    g_ov.rawRestoreRequest.store(true, std::memory_order_release);
    g_menuOpen.store(false, std::memory_order_release);
}

void OverlaySetCaptureExclusion(bool on) {
    // Only meaningful while the menu is visible; SetVisible(true/false) applies
    // the setting at the edges and clears it after hiding the window.
    if (g_ov.visible) SetCaptureExclusion(on, "settings toggle");
}

ID3D11Device* OverlayDevice() {
    return g_ov.dev.Get();
}

bool OverlayStart(GameWindow* gw, Config* cfg, I18n* i18n, const std::wstring& iniPath,
                  const Config* cfgBase) {
    g_ov.gw = gw;
    g_ov.cfg = cfg;
    g_ov.i18n = i18n;
    g_ov.iniPath = iniPath;
    g_ov.cfgBase = cfgBase;
    g_ov.thread = CreateThread(nullptr, 0, RenderThread, nullptr, 0, nullptr);
    if (!g_ov.thread) {
        Log("[ov] render thread creation failed");
        return false;
    }
    // Wait for the window (=> init succeeded) or thread death (=> init failed).
    for (int i = 0; i < 200; ++i) {
        if (g_ov.hwnd) return true;
        DWORD wait = WaitForSingleObject(g_ov.thread, 100);
        if (wait == WAIT_OBJECT_0) {
            CloseHandle(g_ov.thread);
            g_ov.thread = nullptr;
            Log("[ov] overlay init failed");
            return false;
        }
    }
    // M12: a 20 s no-window timeout is an init FAILURE - the old "return true"
    // let the caller believe the overlay was usable while the render thread was
    // still stuck. OverlayStop() by the caller then applies the B2/H9 rollback
    // and pins the module if the thread cannot be joined.
    Log("[ov] ERROR: overlay init timed out after 20s (no window)");
    return false;
}

bool OverlayStop() {
    if (g_ov.thread) {
        if (WaitForSingleObject(g_ov.thread, 5000) != WAIT_OBJECT_0) {
            // B2/H9: do not continue with the restore while the render thread
            // may still be using the game window/overlay state. Keep the handle
            // (and the subclass) and report the failure instead of pretending
            // we unloaded cleanly - the caller pins the module on false.
            Log("[ov] ERROR: render thread still running after 5s - skipping WndProc restore");
            return false;
        }
        CloseHandle(g_ov.thread);
        g_ov.thread = nullptr;
    }
    // B2: the render thread is confirmed gone, so the game window can no
    // longer be re-found/re-subclassed underneath us; undo the subclass now.
    bool ok = true;
    if (g_ov.gw && !g_ov.gw->Detach()) {
        Log("[ov] ERROR: game window subclass restore failed");
        ok = false;
    }
    // H7: the overlay window is already destroyed (CleanupGraphics ran on the
    // render thread before it exited) and the game WndProc restore has been
    // attempted; only now is it safe to drop the class atom. Doing this before
    // the join could unregister a class a live window still uses.
    UnregisterOverlayWindowClass();
    return ok;
}

} // namespace pbzfm
