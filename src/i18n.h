#pragma once
#include <windows.h>
#include <string>
#include <map>

namespace pbzfm {

// "跟随系统"的语言解析（纯逻辑，便于 framework_test 无窗口覆盖）。
// MapSystemLangToSupported: 主语言 ID -> 支持的语言标签；没有语言包的语言
// 回退 en-US（系统语言不受支持时英文是中性回退，比落回中文更符合语义）。
const char* MapSystemLangToSupported(WORD primaryLangId);
// 完整 LANGID -> 支持标签（内部取 PRIMARYLANGID）；langid == 0 表示系统没有
// 可用的用户 UI 语言，按"不受支持"回退 en-US。
const char* MapLangIdToSupported(WORD langid);
// "auto" 判定：去首尾空白 + 大小写不敏感。
bool IsAutoLanguage(const char* utf8Lang);
// Windows 包装：GetUserDefaultUILanguage -> PRIMARYLANGID -> 映射；返回的
// 标签永远是受支持的四项之一，outPrimaryLangId 供日志打印原始主语言 ID。
const char* SystemLanguageTag(WORD* outPrimaryLangId);

// Minimal flat-JSON string table ("key": "value"), stored as UTF-8 because
// ImGui takes UTF-8 (char*) directly. Embedded defaults ship in the binary;
// files in <languages dir>/<lang>.json override them.
class I18n {
public:
    bool Load(const std::wstring& languagesDir, const std::wstring& lang);
    // One of KnownLanguages(); anything else (including an empty value from a
    // hand-edited ini) resolves to en-US and never becomes a file name.
    bool SetLanguage(const char* utf8Lang);
    const char* T(const char* key) const;                // missing -> en-US -> key itself
    const char* Current() const { return current_.c_str(); }

    static const char* const* KnownLanguages(int* count);

private:
    bool Resolve(const std::string& utf8Lang);
    std::wstring languagesDir_;
    std::string current_ = "en-US";
    std::map<std::string, std::string> strings_;         // current language
    std::map<std::string, std::string> fallback_;        // en-US
};

} // namespace pbzfm
