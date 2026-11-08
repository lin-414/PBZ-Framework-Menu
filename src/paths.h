// Writable per-user state locations, shared by config/schema/screenshot code.
#pragma once
#include <string>

namespace pbzfm {

// Root of the writable user state: <Documents>\PBZ\PBZFM (created on demand),
// falling back to the mod root when that location is unusable. Resolved once
// per process on first use.
//
// Why the state lives here: the mod folder is what the mod manager (Vortex)
// deploys and watches. Any file written there at runtime trips "modified
// outside Vortex", and a re-deploy restores the original bytes - silently
// wiping the user's settings. The mod folder is therefore only ever read
// (factory defaults, themes, languages, textures); everything the menu writes
// goes through this directory.
std::wstring UserStateDir();
std::wstring UserStateFile(const wchar_t* name);   // UserStateDir() + "\" + name

// framework_test hook: pin the dir (and mark it resolved) so the test never
// touches the real Documents folder. Tests may re-pin at any time; there is
// no un-pin - production resolution is once per process. Not exported from
// the shipped DLL.
void SetUserStateDirForTest(const wchar_t* dir);

} // namespace pbzfm
