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

std::wstring ConfigTemplatePath() {
    // 0.7.6: a name of its own, so installing a new version can never overwrite
    // the player's PBZFM.ini (0.7.5 wrote exactly that file into this folder).
    return RootFile(L"PBZFM.default.ini");
}

std::wstring ConfigUserIniPath() {
#if PBZFM_TEST_HOOKS
    // Test builds only: the host pins writable state to its throwaway build
    // directory, so the regression never reads or writes the real Documents ini.
    wchar_t env[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"PBZFM_STATE_DIR", env, MAX_PATH) > 0 && env[0])
        return std::wstring(env) + L"\\PBZFM.ini";
#endif
    // Pure path: no CreateDirectory here. Probing for the instance must not
    // resurrect the folder the player just deleted; SaveDelta() creates it on
    // the first real save.
    PWSTR docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)))
        return UserStateDir() + L"\\PBZFM.ini";
    std::wstring dir = docs;
    CoTaskMemFree(docs);
    return dir + L"\\PBZ\\PBZFM\\PBZFM.ini";
}

std::wstring LegacyModConfigIniPath() {
#if PBZFM_TEST_HOOKS
    // Test builds only: keep the migration source inside the host's temp tree.
    wchar_t env[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"PBZFM_LEGACY_INI", env, MAX_PATH) > 0 && env[0]) return env;
#endif
    // 0.7.5's live instance, beside the mod. Read-only in 0.7.6.
    return RootFile(L"PBZFM.ini");
}

static std::wstring ResolveUserStateDir() {
#if PBZFM_TEST_HOOKS
    // Test builds only: the host regression pins writable state to a throwaway
    // directory through the environment BEFORE LoadLibrary (an exported setter
    // would be too late - the render thread may resolve this first). Ship builds
    // ignore it entirely.
    wchar_t env[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"PBZFM_STATE_DIR", env, MAX_PATH) > 0 && env[0]) {
        Log("[paths] user state dir pinned by PBZFM_STATE_DIR (test build): %ls", env);
        return env;
    }
#endif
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
