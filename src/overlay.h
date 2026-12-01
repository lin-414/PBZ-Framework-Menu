#pragma once
#include <string>
#include <vector>

struct ID3D11Device;

namespace pbzfm {

struct Config;
class I18n;
struct GameWindow;

// M10: BGRA (DIB pixels, alpha meaningless) -> PNG bytes with alpha forced to
// 255. Shared by the screenshot path and the host's alpha regression test.
bool EncodeOpaqueBgraPng(const unsigned char* bgra, int w, int h, std::vector<unsigned char>& png);

// The overlay's private D3D11 device (null until the overlay is up). The
// texture uploader creates its SRVs on it from the render thread.
ID3D11Device* OverlayDevice();

// Hook-thread fail-safe (input.cpp EmergencyDisarm): the render thread stopped
// consuming input while the menu is open - restore raw input to the game and
// stop swallowing. Never blocks (safe inside a low-level hook callback).
void OverlayEmergencyInputRestore();

// 0.8.3: apply/clear the opt-in capture exclusion on the live overlay window.
// Called from the settings page (render thread). Never turns exclusion on while
// the menu is hidden: NVIDIA Instant Replay must see a WDA_NONE window then.
void OverlaySetCaptureExclusion(bool on);

// Owns the DirectComposition overlay window, the private D3D11 device, the
// ImGui context and the render loop. Runs entirely on its own thread and
// never touches the game's swap chain (frame-generation safe).
// `iniPath` is the writable user instance (Documents\PBZ\PBZFM\PBZFM.ini) and
// `cfgBase` the template baseline both must outlive the overlay.
bool OverlayStart(GameWindow* gw, Config* cfg, I18n* i18n, const std::wstring& iniPath,
                  const Config* cfgBase);
// Joins the render thread, then restores the game's WndProc. Returns false when
// either step could not be guaranteed (see the log for the explicit error).
bool OverlayStop();

} // namespace pbzfm
