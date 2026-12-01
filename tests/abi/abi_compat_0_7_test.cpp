// ABI compile-time guard, API v3/v4/v5 slice: the 0.5.2 snapshot predates every
// name below, so abi_compat_test.cpp cannot check it at all. This translation
// unit includes the 0.7.0 snapshot (the release that introduced the path API,
// GetApiVersion, CloseMenu and SliderFloatEx) next to the current header and
// pins the tail of PBZFM_Api plus the new exports.
//
// Snapshot 0.7.0 = API version 4; the current header this guards is 0.8.0 =
// API version 5 (v5 added PBZFM_GetLanguage).
//
// Compile-only OBJECT library, same contract as abi_compat_test.cpp: a break
// fails the build (and therefore packaging), never a warning.

#include <windows.h>

#include <cstddef>
#include <type_traits>

// Current header first, at global scope. Its include guard and version macros
// are removed below so the snapshot can be included a second time.
#include "pbzfm.h"

constexpr int kCurrentAbi = PBZFM_ABI_VERSION;
constexpr int kCurrentApi = PBZFM_API_VERSION;

#undef PBZFM_SDK_H
#undef PBZFM_ABI_VERSION
#undef PBZFM_API_VERSION

// Snapshot in its own namespace: same names, distinct types. The inline loader
// is renamed because it is an extern "C"-linked function and MSVC rejects a
// second definition of that name even inside a namespace.
#define PBZFM_LoadApi PBZFM_LoadApi_070
namespace abi_070 {
#include PBZFM_ABI_BASELINE_HEADER   // pbzfm_0_7_0.h (PBZFM_ABI_BASELINE_TAG)
}
#undef PBZFM_LoadApi

constexpr int kBaseAbi = PBZFM_ABI_VERSION;
constexpr int kBaseApi = PBZFM_API_VERSION;

static_assert(kBaseAbi == 1, "0.7.0 snapshot must record ABI version 1");
static_assert(kBaseApi == 4, "0.7.0 snapshot must record API version 4");
static_assert(kCurrentAbi == kBaseAbi,
              "PBZFM_ABI_VERSION changed: breaking ABI change or stale 0.7.0 snapshot");
static_assert(kCurrentApi >= kBaseApi,
              "PBZFM_API_VERSION went backwards");

using BaseApi = abi_070::PBZFM_Api;
using CurrentApi = PBZFM_Api;

static_assert(sizeof(CurrentApi) >= sizeof(BaseApi),
              "PBZFM_Api shrank: a 0.7.0 member was removed or replaced");
static_assert(alignof(CurrentApi) == alignof(BaseApi),
              "PBZFM_Api alignment changed");

// Tail members introduced by v3/v4. The 0.5.2 guard cannot see these names; a
// future header must keep each offset and type so a mod built against 0.7.0
// still binds the right function pointer.
#define ABI_MEMBER_070(name)                                                                 \
    static_assert(offsetof(BaseApi, name) == offsetof(CurrentApi, name),                    \
                  #name " moved inside PBZFM_Api (append new members at the end only)");    \
    static_assert(std::is_same_v<decltype(BaseApi::name), decltype(CurrentApi::name)>,      \
                  #name " changed type inside PBZFM_Api")

/* v3 additions */
ABI_MEMBER_070(SetSectionPath);
ABI_MEMBER_070(AddSectionItemPath);
ABI_MEMBER_070(ConfigCreatePath);
ABI_MEMBER_070(GetApiVersion);
/* v4 additions */
ABI_MEMBER_070(CloseMenu);
ABI_MEMBER_070(SliderFloatEx);

#undef ABI_MEMBER_070

// v5 addition: the 0.7.0 snapshot has no GetLanguage, so its offset is pinned
// against the snapshot's size - appended right after the v4 block, never
// inserted - and the struct must grow by exactly one function pointer.
static_assert(kCurrentApi == 5,
              "0.8.0 adds PBZFM_GetLanguage: PBZFM_API_VERSION must stay 5 or bump it deliberately");
static_assert(offsetof(CurrentApi, GetLanguage) == sizeof(BaseApi),
              "GetLanguage must be appended after the v4 block (offset == 0.7.0 struct size)");
static_assert(std::is_same_v<decltype(CurrentApi::GetLanguage), const char* (*)(void)>,
              "PBZFM_Api::GetLanguage must be const char* (*)(void)");
static_assert(sizeof(CurrentApi) == sizeof(BaseApi) + sizeof(const char*),
              "0.8.0 must add exactly one pointer to PBZFM_Api");
static_assert(std::is_same_v<decltype(&::PBZFM_GetLanguage), const char* (*)(void)>,
              "PBZFM_GetLanguage export must be const char* PBZFM_GetLanguage(void)");

// Exported free functions added with v3/v4: same declaration on both sides.
#define ABI_FN_070(name)                                                                      \
    static_assert(std::is_same_v<decltype(&abi_070::name), decltype(&::name)>,                \
                  #name " export signature changed")

ABI_FN_070(PBZFM_SetSectionPath);
ABI_FN_070(PBZFM_AddSectionItemPath);
ABI_FN_070(PBZFM_ConfigCreatePath);
ABI_FN_070(PBZFM_GetApiVersion);
ABI_FN_070(PBZFM_CloseMenu);
ABI_FN_070(PBZFM_SliderFloatEx);

#undef ABI_FN_070
