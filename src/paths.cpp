#include "paths.h"
#include "common.h"
#include <shlobj.h>
#include <mutex>

namespace pbzfm {

namespace {
std::wstring g_userStateDir;
std::once_flag g_resolveOnce;
}

// <Documents>\PBZ\PBZFM, created on demand. Empty when the Documents location
// is unusable - same probe pattern as the log directory in pbzfm.cpp.
static std::wstring DocumentsStateDir() {
    PWSTR docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) return {};
    std::wstring dir = docs;
    CoTaskMemFree(docs);
    dir += L"\\PBZ";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\PBZFM";
    CreateDirectoryW(dir.c_str(), nullptr);
    const DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return {};
    return dir;
}

static std::wstring ResolveUserStateDir() {
    std::wstring d = DocumentsStateDir();
    if (d.empty()) {
        // Same policy as the log: a Documents location that cannot be used
        // (redirected, locked down) falls back beside the mod. Writes then
        // land in the mod folder again - the pre-0.7.0 behavior.
        d = ModRoot();
        Log("[paths] Documents user-state dir unusable - writable state falls back to the mod root");
    } else {
        Log("[paths] user state dir: %ls", d.c_str());
    }
    return d;
}

std::wstring UserStateDir() {
    // Resolved exactly once. call_once is mandatory, not an optimization:
    // client mods register their stores from their own threads (schema
    // StorePath) while the init thread reads the user ini - a plain
    // g_resolved flag raced between the two and handed the init thread an
    // empty dir (host 2026-11-07: seed failed with "\PBZFM.ini").
    std::call_once(g_resolveOnce, [] { g_userStateDir = ResolveUserStateDir(); });
    return g_userStateDir;
}

std::wstring UserStateFile(const wchar_t* name) {
    return UserStateDir() + L"\\" + name;
}

void SetUserStateDirForTest(const wchar_t* dir) {
    // Pins (or re-pins) the dir and marks it resolved: call_once cannot fire
    // again, so every later UserStateDir() returns the pinned value. Tests
    // always pass a real directory; production never calls this.
    g_userStateDir = dir ? dir : L".";
    std::call_once(g_resolveOnce, [] {});
}

} // namespace pbzfm
