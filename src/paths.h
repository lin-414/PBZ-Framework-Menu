// Writable per-user state locations, shared by config/schema/screenshot code.
#pragma once
#include <string>

namespace pbzfm {

// ---- config: shipped read-only template + writable user instance (0.7.6) ----
// <ModRoot>\PBZFM.default.ini ships with the mod and is never written: it is the
// default-value source, replaced on every upgrade so new keys and adjusted
// defaults reach the player. Missing/corrupt -> compiled defaults (config.h).
std::wstring ConfigTemplatePath();

// <Documents>\PBZ\PBZFM\PBZFM.ini - the ONLY config file this module writes. It
// stores just the keys that differ from the template (a delta), so untouched
// settings follow template updates and deleting the file restores factory
// defaults. The path is computed without creating any directory; the directory
// appears on the first real save.
std::wstring ConfigUserIniPath();

// <ModRoot>\PBZFM.ini was the live instance in 0.7.5. Read once, and only when
// the user instance does not exist yet, then rewritten as a delta in Documents.
// The legacy file itself is left untouched (read-only migration source).
std::wstring LegacyModConfigIniPath();

// ---- other writable state (schema stores, screenshots, user fonts) ----
// Root of the writable user state: <Documents>\PBZ\PBZFM (created on demand),
// falling back to the mod root when that location is unusable. Resolved once
// per process on first use.
//
// The mod folder is what the mod manager (Vortex) deploys and watches, so every
// runtime write (config, per-mod JSON stores, screenshots) stays out of it.
std::wstring UserStateDir();
std::wstring UserStateFile(const wchar_t* name);   // UserStateDir() + "\" + name

// framework_test hook: pin the dir (and mark it resolved) so the test never
// touches the real Documents folder. Tests may re-pin at any time; there is
// no un-pin - production resolution is once per process. Not exported from
// the shipped DLL.
void SetUserStateDirForTest(const wchar_t* dir);

} // namespace pbzfm
