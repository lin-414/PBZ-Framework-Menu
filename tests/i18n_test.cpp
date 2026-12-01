#include "../src/i18n.cpp"
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>
namespace pbzfm { void Log(const char*, ...) {} }

static int Check(const char* what, const char* got, const char* want) {
    bool ok = strcmp(got, want) == 0;
    printf("%-34s got=\"%s\" want=\"%s\" -> %s\n", what, got, want, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

// 0.7.8 S1: two tables must carry exactly the same key set. `tested` is the one
// under suspicion; `reference` is the authority. Names are printed verbatim so a
// failure says which file/language lost or gained which key.
static int CompareLangKeys(const std::map<std::string, std::string>& tested,
                           const char* testedName,
                           const std::map<std::string, std::string>& reference,
                           const char* referenceName) {
    int bad = 0;
    std::string missing, extra;
    for (const auto& kv : reference)
        if (!tested.count(kv.first)) missing += " " + kv.first;
    for (const auto& kv : tested)
        if (!reference.count(kv.first)) extra += " " + kv.first;
    if (!missing.empty()) {
        printf("[s1] FAIL %s lacks key(s) present in %s:%s\n",
               testedName, referenceName, missing.c_str());
        ++bad;
    }
    if (!extra.empty()) {
        printf("[s1] FAIL %s has extra key(s) absent from %s:%s\n",
               testedName, referenceName, extra.c_str());
        ++bad;
    }
    return bad;
}

int main() {
    using namespace pbzfm;
    int fails = 0;

    std::map<std::string, std::string> m;
    bool ok = ParseFlatJson(kJsonEn, m);
    printf("ParseFlatJson(kJsonEn) ok=%d size=%zu\n", (int)ok, m.size());
    if (!ok) ++fails;

    int langCount = 0;
    I18n::KnownLanguages(&langCount);
    printf("KnownLanguages count=%d\n", langCount);
    if (langCount != 4) ++fails;

    // No languages dir anywhere: every shipped language must come from its
    // embedded table; unknown keys fall through to the key itself.
    I18n zh;
    zh.Load(L"no-such-dir", L"zh-CN");
    fails += Check("zh T(fov)", zh.T("fov"), "视野 (FOV)");
    fails += Check("zh missing key -> key", zh.T("no_such_key"), "no_such_key");

    I18n en;
    en.Load(L"no-such-dir", L"en-US");
    fails += Check("en T(fov)", en.T("fov"), "Field of view (FOV)");

    I18n jp;
    jp.Load(L"no-such-dir", L"ja-JP");
    fails += Check("ja T(page_settings)", jp.T("page_settings"), "設定");
    fails += Check("ja T(close_menu)", jp.T("close_menu"), "メニューを閉じる (Esc)");

    I18n kr;
    kr.Load(L"no-such-dir", L"ko-KR");
    fails += Check("ko T(quality)", kr.T("quality"), "화질 프리셋");
    fails += Check("ko T(save)", kr.T("save"), "설정 저장");

    // Regression: Resolve() used to build the disk path without the .json
    // extension, so disk tables were never read. A table on disk must win
    // over the embedded copy, and missing keys must fall through to en-US.
    // The scratch dir is relative: run the test from build/ (ctest does), so a
    // scanner holding a file open cannot leave artifacts in the source tree.
    {
        std::filesystem::path dir = std::filesystem::absolute("i18n_test_langs");
        std::filesystem::create_directories(dir);
        {
            std::ofstream f(dir / "zh-CN.json", std::ios::binary);
            f << "{\n  \"page_settings\": \"DISK_VALUE\",\n  \"disk_only\": \"from disk\"\n}\n";
        }
        I18n d;
        d.Load(dir.wstring(), L"zh-CN");
        fails += Check("disk override T(page_settings)", d.T("page_settings"), "DISK_VALUE");
        fails += Check("disk-only key T(disk_only)", d.T("disk_only"), "from disk");
        fails += Check("disk gap falls back to en", d.T("fov"), "Field of view (FOV)");
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    // 0.7.7 L-A/L-C: the loader only accepts KnownLanguages(); an unknown tag
    // must never become a file name (a hand-edited ini could otherwise point at
    // any .json) and resolves to en-US instead of zh-CN.
    {
        std::filesystem::path dir = std::filesystem::absolute("i18n_test_unknown");
        std::filesystem::create_directories(dir / "sub");
        {
            std::ofstream f(dir / "sub" / "evil.json", std::ios::binary);
            f << "{\n  \"page_settings\": \"TRAVERSED\"\n}\n";
        }
        I18n evil;
        evil.Load(dir.wstring(), L"sub/evil");
        fails += Check("path-like tag -> en-US", evil.Current(), "en-US");
        fails += Check("path-like tag T(page_settings)", evil.T("page_settings"), "Settings");

        I18n unknown;
        unknown.Load(dir.wstring(), L"xx-YY");
        fails += Check("unknown tag -> en-US", unknown.Current(), "en-US");
        fails += Check("unknown tag T(fov)", unknown.T("fov"), "Field of view (FOV)");
        fails += Check("empty SetLanguage -> en-US",
                       unknown.SetLanguage("") ? unknown.Current() : "FAIL", "en-US");
        fails += Check("SetLanguage(en-US) -> en-US",
                       unknown.SetLanguage("en-US") ? unknown.Current() : "FAIL", "en-US");
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    // 0.7.8 S1: the embedded tables and the shipped assets/languages/*.json must
    // carry the same key set with non-empty values. 0.7.5 shipped save_failed
    // missing from the files for exactly this reason: nothing compared them, so
    // the menu rendered the raw key instead of the message. The directory is a
    // compile-time path because ctest runs from build/; PBZFM_LANG_ASSETS
    // redirects the check at a scratch copy, which is how the "one key deleted"
    // failure below is demonstrated.
    {
        const int s1Before = fails;
        const char* redirect = getenv("PBZFM_LANG_ASSETS");
        const std::filesystem::path langDir = (redirect && *redirect)
            ? std::filesystem::path(redirect)
            : std::filesystem::path(PBZFM_LANGUAGES_DIR);
        printf("[s1] languages dir: %s\n", langDir.string().c_str());

        int langN = 0;
        const char* const* tags = I18n::KnownLanguages(&langN);
        const std::string refTag = langN > 0 ? tags[0] : "en-US";
        std::map<std::string, std::map<std::string, std::string>> embedded, onDisk;

        for (int i = 0; i < langN; ++i) {
            const std::string tag = tags[i];
            std::map<std::string, std::string> emb;
            if (!ParseFlatJson(EmbeddedTable(tag), emb)) {
                printf("[s1] FAIL embedded table for %s does not parse\n", tag.c_str());
                ++fails;
            }
            embedded[tag] = emb;

            std::ifstream f(langDir / (tag + ".json"), std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(f)),
                                   std::istreambuf_iterator<char>());
            std::map<std::string, std::string> disk;
            const bool okDisk = !text.empty() && ParseFlatJson(text, disk);
            printf("[s1] %-6s embedded=%2zu file=%2zu\n", tag.c_str(), emb.size(), disk.size());
            if (!okDisk) {
                printf("[s1] FAIL %s.json is missing or does not parse\n", tag.c_str());
                ++fails;
            }
            onDisk[tag] = disk;

            // An empty string is as bad as a missing key: the row renders blank.
            for (const auto& kv : emb)
                if (kv.second.empty()) {
                    printf("[s1] FAIL embedded %s: empty value for '%s'\n", tag.c_str(),
                           kv.first.c_str());
                    ++fails;
                }
            for (const auto& kv : disk)
                if (kv.second.empty()) {
                    printf("[s1] FAIL %s.json: empty value for '%s'\n", tag.c_str(),
                           kv.first.c_str());
                    ++fails;
                }
        }

        // Key sets: every embedded table and every file must equal one reference
        // set (the first supported language), so the four languages cannot drift
        // apart from each other or from the copy compiled into the DLL.
        for (int i = 0; i < langN; ++i) {
            const std::string tag = tags[i];
            fails += CompareLangKeys(embedded[tag], ("embedded " + tag).c_str(),
                                     embedded[refTag], ("embedded " + refTag).c_str());
            fails += CompareLangKeys(onDisk[tag], (tag + ".json").c_str(),
                                     embedded[refTag], ("embedded " + refTag).c_str());
        }

        // No orphan .json: a fifth file would ship a language the menu cannot pick.
        std::vector<std::string> files;
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(langDir, ec))
            if (e.path().extension() == ".json") files.push_back(e.path().filename().string());
        if (ec) {
            printf("[s1] FAIL cannot list %s\n", langDir.string().c_str());
            ++fails;
        }
        if ((int)files.size() != langN) {
            printf("[s1] FAIL %zu .json file(s) in %s, expected %d\n", files.size(),
                   langDir.string().c_str(), langN);
            ++fails;
        }
        for (const auto& fn : files) {
            bool known = false;
            for (int i = 0; i < langN; ++i)
                if (fn == std::string(tags[i]) + ".json") known = true;
            if (!known) {
                printf("[s1] FAIL %s is not one of the supported languages\n", fn.c_str());
                ++fails;
            }
        }

        if (fails == s1Before)
            printf("[s1] OK: %d language(s) x %zu keys - embedded == assets/languages\n",
                   langN, embedded[refTag].size());
    }

    printf("%s (%d failure(s))\n", fails == 0 ? "ALL OK" : "FAILED", fails);
    return fails;
}
