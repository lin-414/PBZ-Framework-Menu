#include "i18n.h"
#include "common.h"
#include <cstdio>
#include <cstdlib>

namespace pbzfm {

static const char* kJsonZh =
R"json({
  "title": "PBZ-Framework Menu",
  "framework_section": "PBZ-Framework Menu",
  "page_settings": "设置",
  "hint": "DirectComposition 独立覆盖窗",
  "btn_test": "测试按钮",
  "count": "计数",
  "sec_display": "显示",
  "sec_demo": "演示参数",
  "sec_keys": "键位",
  "language": "语言",
  "lang_auto": "跟随系统",
  "ui_scale": "界面缩放",
  "ui_opacity": "不透明度",
  "fov": "视野 (FOV)",
  "freeze": "时间冻结",
  "quality": "画质预设",
  "q_low": "低",
  "q_medium": "中",
  "q_high": "高",
  "q_custom": "自定义",
  "toggle_key": "打开/关闭菜单",
  "capturing": "按下新按键…",
  "screenshot": "截取屏幕",
  "shot_saved": "已保存到 Screenshots 文件夹",
  "passthrough": "截图直通热键",
  "passthrough_hint": "菜单打开期间按下这些键:第一次开启输入借用(画面不变属正常),再按一次同样的键,PixPin/N卡 即正常截图(期间镜头保持冻结),回到游戏后自动恢复。在框架设置页(或 Documents\\PBZ\\PBZFM\\PBZFM.ini 的 [framework] passthrough_keys)配置,逗号分隔,如 Ctrl+P, Alt+F1",
  "passthrough_add": "添加组合键",
  "passthrough_edit_tip": "点击后按下新组合键(可带 Ctrl/Shift/Alt;不支持 Win)",
  "passthrough_del_tip": "删除",
  "save": "保存配置",
  "close_menu": "关闭菜单 (Esc)",
  "saved": "已保存到 PBZFM.ini",
  "save_failed": "保存失败：无法写入配置目录（Documents\\PBZ\\PBZFM）。设置本次运行内仍生效，重启后会丢失",
  "theme": "主题",
  "theme_builtin": "玄墨鎏金",
  "select_hint": "在左侧选择一个分类",
  "footer_hints": "Esc 关闭 · Ctrl+S 保存",
  "no_pages": "该分类没有页面",
  "toast_captured": "已捕获 ",
  "capture_waiting": "按下新按键…",
  "capture_result": "新按键:",
  "capture_conflict": "与现有绑定冲突: ",
  "capture_save": "保存",
  "capture_cancel": "取消",
  "font": "字体",
  "font_system": "系统默认",
  "font_size": "字号",
  "font_dir_hint": "把 .ttf/.otf 放入 游戏目录\\fonts 或 Documents\\PBZ\\PBZFM\\fonts",
  "capture_exclude": "从录屏/截图中隐藏菜单",
  "capture_exclude_hint": "开启后 OBS/截图工具看不到菜单；NVIDIA 即时重放/ShadowPlay 会因检测到受保护窗口而自动关闭，需要即时重放时请保持关闭（默认）。"
})json";

static const char* kJsonEn =
R"json({
  "title": "PBZ-Framework Menu",
  "framework_section": "PBZ-Framework Menu",
  "page_settings": "Settings",
  "hint": "Independent DirectComposition overlay",
  "btn_test": "Test button",
  "count": "clicks",
  "sec_display": "Display",
  "sec_demo": "Demo settings",
  "sec_keys": "Key bindings",
  "language": "Language",
  "lang_auto": "Follow system",
  "ui_scale": "UI scale",
  "ui_opacity": "Opacity",
  "fov": "Field of view (FOV)",
  "freeze": "Freeze time",
  "quality": "Quality preset",
  "q_low": "Low",
  "q_medium": "Medium",
  "q_high": "High",
  "q_custom": "Custom",
  "toggle_key": "Toggle menu",
  "capturing": "Press a new key...",
  "screenshot": "Capture screen",
  "shot_saved": "Saved to the Screenshots folder",
  "passthrough": "Screenshot-tool passthrough",
  "passthrough_hint": "While the menu is open, the first press of these chords opens an input borrow (no visual change is normal) and the SECOND press reaches PixPin/NVIDIA for real (the camera stays frozen); isolation resumes when you return to the game. Configure passthrough_keys in the framework settings page (or [framework] in Documents\\PBZ\\PBZFM\\PBZFM.ini), comma-separated, e.g. Ctrl+P, Alt+F1",
  "passthrough_add": "Add chord",
  "passthrough_edit_tip": "Click, then press a new chord (Ctrl/Shift/Alt; Win is not supported)",
  "passthrough_del_tip": "Remove",
  "save": "Save settings",
  "close_menu": "Close menu (Esc)",
  "saved": "Saved to PBZFM.ini",
  "save_failed": "Save failed: cannot write to the config folder (Documents\\PBZ\\PBZFM). Settings stay active for this session but are lost on restart",
  "theme": "Theme",
  "theme_builtin": "Ink & Gold",
  "select_hint": "Pick a category on the left",
  "footer_hints": "Esc Close · Ctrl+S Save",
  "no_pages": "No pages in this section",
  "toast_captured": "Captured ",
  "capture_waiting": "Press a new key…",
  "capture_result": "New key:",
  "capture_conflict": "Conflicts with: ",
  "capture_save": "Save",
  "capture_cancel": "Cancel",
  "font": "Font",
  "font_system": "System default",
  "font_size": "Font size",
  "font_dir_hint": "Drop .ttf/.otf files into the game's fonts folder or Documents\\PBZ\\PBZFM\\fonts",
  "capture_exclude": "Hide menu from capture",
  "capture_exclude_hint": "On: OBS/screenshots cannot see the menu, but NVIDIA Instant Replay/ShadowPlay turns itself off when it detects this protected window. Keep it off (default) when using Instant Replay."
})json";

static const char* kJsonJp =
R"json({
  "title": "PBZ-Framework Menu",
  "framework_section": "PBZ-Framework Menu",
  "page_settings": "設定",
  "hint": "独立した DirectComposition オーバーレイ",
  "btn_test": "テストボタン",
  "count": "クリック数",
  "sec_display": "表示",
  "sec_demo": "デモ設定",
  "sec_keys": "キー設定",
  "language": "言語",
  "lang_auto": "システムに従う",
  "ui_scale": "UI スケール",
  "ui_opacity": "不透明度",
  "fov": "視野角 (FOV)",
  "freeze": "時間停止",
  "quality": "画質プリセット",
  "q_low": "低",
  "q_medium": "中",
  "q_high": "高",
  "q_custom": "カスタム",
  "toggle_key": "メニュー開閉",
  "capturing": "新しいキーを押してください…",
  "screenshot": "スクリーンショット",
  "shot_saved": "Screenshots フォルダに保存しました",
  "passthrough": "スクショツール直通キー",
  "passthrough_hint": "メニュー表示中にこのキーを押すと、1回目で入力借用が開き(見た目は変わりません)、2回目で PixPin/NVIDIA にキーが届き通常どおりキャプチャできます(カメラは凍結のまま)。フレームワーク設定ページ(または Documents\\PBZ\\PBZFM\\PBZFM.ini の [framework] passthrough_keys)でカンマ区切りで指定(例: Ctrl+P, Alt+F1)",
  "passthrough_add": "組合せを追加",
  "passthrough_edit_tip": "クリックして新しい組み合わせを押してください(Ctrl/Shift/Alt 可、Win は非対応)",
  "passthrough_del_tip": "削除",
  "save": "設定を保存",
  "close_menu": "メニューを閉じる (Esc)",
  "saved": "PBZFM.ini に保存しました",
  "save_failed": "保存に失敗しました：設定フォルダー (Documents\\PBZ\\PBZFM) に書き込めません。今回の起動中は有効ですが、再起動すると失われます",
  "theme": "テーマ",
  "theme_builtin": "墨と金",
  "select_hint": "左のカテゴリを選択してください",
  "footer_hints": "Esc 閉じる · Ctrl+S 保存",
  "no_pages": "このカテゴリにページがありません",
  "toast_captured": "キャプチャ: ",
  "capture_waiting": "新しいキーを押してください…",
  "capture_result": "新しいキー:",
  "capture_conflict": "次のバインドと競合: ",
  "capture_save": "保存",
  "capture_cancel": "キャンセル",
  "font": "フォント",
  "font_system": "システム既定",
  "font_size": "フォントサイズ",
  "font_dir_hint": ".ttf/.otf をゲームの fonts フォルダまたは Documents\\PBZ\\PBZFM\\fonts に置いてください",
  "capture_exclude": "メニューをキャプチャから隠す",
  "capture_exclude_hint": "オンにすると OBS/スクリーンショットにメニューが映りませんが、NVIDIA インスタントリプレイは保護ウィンドウを検出して自動停止します。インスタントリプレイを使う場合はオフ（既定）のままにしてください。"
})json";

static const char* kJsonKr =
R"json({
  "title": "PBZ-Framework Menu",
  "framework_section": "PBZ-Framework Menu",
  "page_settings": "설정",
  "hint": "독립 실행형 DirectComposition 오버레이",
  "btn_test": "테스트 버튼",
  "count": "클릭 수",
  "sec_display": "디스플레이",
  "sec_demo": "데모 설정",
  "sec_keys": "키 설정",
  "language": "언어",
  "lang_auto": "시스템 설정 따르기",
  "ui_scale": "UI 배율",
  "ui_opacity": "불투명도",
  "fov": "시야각 (FOV)",
  "freeze": "시간 정지",
  "quality": "화질 프리셋",
  "q_low": "낮음",
  "q_medium": "보통",
  "q_high": "높음",
  "q_custom": "사용자 지정",
  "toggle_key": "메뉴 열기/닫기",
  "capturing": "새 키를 누르세요...",
  "screenshot": "화면 캡처",
  "shot_saved": "Screenshots 폴더에 저장했습니다",
  "passthrough": "스크린샷 도구 직통 키",
  "passthrough_hint": "메뉴가 열려 있는 동안 이 키를 누르면 첫 입력으로 입력 빌려쓰기가 열리고(화면 변화 없음), 두 번째 입력이 PixPin/NVIDIA 에 전달되어 정상 캡처됩니다(카메라는 정지 유지). 프레임워크 설정 페이지(또는 Documents\\PBZ\\PBZFM\\PBZFM.ini 의 [framework] passthrough_keys)에서 쉼표로 구분해 지정(예: Ctrl+P, Alt+F1)",
  "passthrough_add": "조합 추가",
  "passthrough_edit_tip": "클릭한 뒤 새 조합을 누르세요(Ctrl/Shift/Alt 가능, Win 미지원)",
  "passthrough_del_tip": "삭제",
  "save": "설정 저장",
  "close_menu": "메뉴 닫기 (Esc)",
  "saved": "PBZFM.ini에 저장했습니다",
  "save_failed": "저장 실패: 설정 폴더(Documents\\PBZ\\PBZFM)에 쓸 수 없습니다. 이번 실행 중에는 적용되지만 재시작하면 사라집니다",
  "theme": "테마",
  "theme_builtin": "먹과 금",
  "select_hint": "왼쪽에서 카테고리를 선택하세요",
  "footer_hints": "Esc 닫기 · Ctrl+S 저장",
  "no_pages": "이 카테고리에 페이지가 없습니다",
  "toast_captured": "캡처됨: ",
  "capture_waiting": "새 키를 누르세요…",
  "capture_result": "새 키:",
  "capture_conflict": "다음 바인딩과 충돌: ",
  "capture_save": "저장",
  "capture_cancel": "취소",
  "font": "글꼴",
  "font_system": "시스템 기본값",
  "font_size": "글꼴 크기",
  "font_dir_hint": ".ttf/.otf 파일을 게임 fonts 폴더 또는 Documents\\PBZ\\PBZFM\\fonts에 넣으세요",
  "capture_exclude": "메뉴 캡처 숨기기",
  "capture_exclude_hint": "켜면 OBS/스크린샷에 메뉴가 보이지 않지만, NVIDIA 즉시 재생은 보호된 창을 감지하면 자동으로 꺼집니다. 즉시 재생을 사용할 때는 기본값(끔)을 유지하세요."
})json";

static std::wstring Utf8ToWide(const std::string& u) {
    if (u.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), w.data(), n);
    return w;
}

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

// Flat "key": "value" object parser (good enough for the shipped tables).
static bool ParseFlatJson(const std::string& utf8, std::map<std::string, std::string>& out) {
    size_t i = 0;
    const size_t n = utf8.size();
    auto skipWs = [&](size_t& p) { while (p < n && (utf8[p] == ' ' || utf8[p] == '\t' || utf8[p] == '\r' || utf8[p] == '\n')) ++p; };
    auto parseString = [&](size_t& p, std::string& str) -> bool {
        skipWs(p);
        if (p >= n || utf8[p] != '"') return false;
        ++p;
        str.clear();
        while (p < n) {
            char c = utf8[p++];
            if (c == '"') return true;
            if (c == '\\' && p < n) {
                char e = utf8[p++];
                switch (e) {
                    case '"': str += '"'; break;
                    case '\\': str += '\\'; break;
                    case '/': str += '/'; break;
                    case 'n': str += '\n'; break;
                    case 't': str += '\t'; break;
                    case 'r': str += '\r'; break;
                    case 'b': str += '\b'; break;
                    case 'f': str += '\f'; break;
                    case 'u': {
                        if (p + 4 > n) return false;
                        unsigned cp = (unsigned)strtoul(utf8.substr(p, 4).c_str(), nullptr, 16);
                        p += 4;
                        // BMP-only UTF-8 encode; our tables never use surrogates.
                        if (cp < 0x80) str += (char)cp;
                        else if (cp < 0x800) { str += (char)(0xC0 | (cp >> 6)); str += (char)(0x80 | (cp & 0x3F)); }
                        else { str += (char)(0xE0 | (cp >> 12)); str += (char)(0x80 | ((cp >> 6) & 0x3F)); str += (char)(0x80 | (cp & 0x3F)); }
                        break;
                    }
                    default: return false;
                }
            } else str += c;
        }
        return false;
    };
    skipWs(i);
    if (i >= n || utf8[i] != '{') return false;
    ++i;
    while (true) {
        skipWs(i);
        if (i < n && utf8[i] == '}') return true;
        std::string key, val;
        if (!parseString(i, key)) return false;
        skipWs(i);
        if (i >= n || utf8[i] != ':') return false;
        ++i;
        if (!parseString(i, val)) return false;
        out[key] = val;
        skipWs(i);
        if (i < n && utf8[i] == ',') { ++i; continue; }
        if (i < n && utf8[i] == '}') return true;
        return false;
    }
}

static std::string ReadFileText(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
    std::string out;
    char buf[4096];
    size_t rd;
    while ((rd = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, rd);
    fclose(f);
    if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF)
        out.erase(0, 3);
    return out;
}

static bool LoadTable(const std::wstring& path, const char* embedded, std::map<std::string, std::string>& out) {
    std::string text = ReadFileText(path);
    if (text.empty() && embedded) text = embedded;
    if (text.empty()) return false;
    std::map<std::string, std::string> parsed;
    if (!ParseFlatJson(text, parsed) && embedded) {
        if (!ParseFlatJson(embedded, parsed)) return false;
    }
    out.swap(parsed);
    return !out.empty();
}

// Embedded copy per shipped language: the dropdown languages keep working
// even without the languages dir. L-C: an unknown tag falls back to en-US (the
// neutral choice, same as "auto" when the system language is unsupported);
// falling back to zh-CN made the menu switch to Chinese behind the user's back.
static const char* EmbeddedTable(const std::string& lang) {
    if (lang == "zh-CN") return kJsonZh;
    if (lang == "ja-JP") return kJsonJp;
    if (lang == "ko-KR") return kJsonKr;
    return kJsonEn;
}

// ---- 跟随系统（"auto"）的语言解析 ----
// 纯函数：不碰 Windows API，framework_test 可以直接断言映射表。
const char* MapSystemLangToSupported(WORD primaryLangId) {
    switch (primaryLangId) {
        case 0x04: return "zh-CN";   // 中文：zh-CN / zh-TW / zh-HK 只有一份中文包
        case 0x09: return "en-US";
        case 0x11: return "ja-JP";
        case 0x12: return "ko-KR";
        default:
            // 法/德/俄/西等没有语言包：回退英文而不是中文。"跟随系统"的语义
            // 是"系统用什么就用什么"，系统语言不受支持时英文是中性回退，
            // 落到中文会让非中文用户看到一个自己看不懂的界面。
            return "en-US";
    }
}

const char* MapLangIdToSupported(WORD langid) {
    // GetUserDefaultUILanguage() 返回 0 表示系统没有可用的用户 UI 语言
    // （隐藏/异常配置），按"不受支持"回退 en-US。
    if (langid == 0) return "en-US";
    return MapSystemLangToSupported(PRIMARYLANGID(langid));
}

const char* SystemLanguageTag(WORD* outPrimaryLangId) {
    const LANGID langid = ::GetUserDefaultUILanguage();
    if (outPrimaryLangId) *outPrimaryLangId = (langid == 0) ? 0 : PRIMARYLANGID(langid);
    return MapLangIdToSupported(langid);
}

bool IsAutoLanguage(const char* utf8Lang) {
    if (!utf8Lang) return false;
    const char* p = utf8Lang;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    const char* e = p;
    while (*e) ++e;
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) --e;
    if (e - p != 4) return false;
    static const char kAuto[] = "auto";
    for (int i = 0; i < 4; ++i) {
        char c = p[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != kAuto[i]) return false;
    }
    return true;
}

// L-A: the on-disk path is built from the configured tag
// (<languages dir>\<tag>.json), so a hand-edited ini could point the loader at
// any .json on disk. Only the shipped tags are accepted.
static bool IsSupportedLanguage(const std::string& lang) {
    int n = 0;
    const char* const* langs = I18n::KnownLanguages(&n);
    for (int i = 0; i < n; ++i) {
        if (lang == langs[i]) return true;
    }
    return false;
}

bool I18n::Resolve(const std::string& lang) {
    // L-A/L-C: validate before the tag becomes a file name; unknown -> en-US.
    const bool supported = IsSupportedLanguage(lang);
    const std::string tag = supported ? lang : std::string("en-US");
    if (!supported) Log("[i18n] unsupported language '%s' - using en-US", lang.c_str());
    std::map<std::string, std::string> table;
    if (!LoadTable(languagesDir_ + L"\\" + Utf8ToWide(tag) + L".json", EmbeddedTable(tag), table)) return false;
    strings_.swap(table);
    current_ = tag;
    return true;
}

bool I18n::Load(const std::wstring& languagesDir, const std::wstring& lang) {
    languagesDir_ = languagesDir;
    LoadTable(languagesDir + L"\\en-US.json", kJsonEn, fallback_);
    const std::string configured = WideToUtf8(lang);
    WORD primary = 0;
    const bool autoSel = IsAutoLanguage(configured.c_str());
    // auto 只在这里映射成具体标签；调用方（Config）保留原始值，避免玩家
    // 一次启动就永久丢失"跟随系统"状态。
    if (!Resolve(autoSel ? SystemLanguageTag(&primary) : configured)) {
        // L-C: the neutral fallback is English, matching Resolve()'s unknown-tag
        // rule; this path is defensive (embedded tables always load).
        LoadTable(languagesDir + L"\\en-US.json", kJsonEn, strings_);
        current_ = "en-US";
    }
    // 日志打实际生效值：language=auto 单独标出系统主语言 ID，避免把配置值
    // 误读成界面语言。
    if (autoSel) {
        Log("[i18n] language=%s -> %s (system primary=0x%02X), entries=%zu (en fallback=%zu)",
            configured.c_str(), current_.c_str(), (unsigned)primary,
            strings_.size(), fallback_.size());
    } else {
        Log("[i18n] language=%s -> %s, entries=%zu (en fallback=%zu)",
            configured.c_str(), current_.c_str(), strings_.size(), fallback_.size());
    }
    return true;
}

bool I18n::SetLanguage(const char* utf8Lang) {
    const std::string configured = utf8Lang ? utf8Lang : "";
    WORD primary = 0;
    const bool autoSel = IsAutoLanguage(configured.c_str());
    if (!Resolve(autoSel ? SystemLanguageTag(&primary) : configured)) return false;
    if (autoSel) {
        Log("[i18n] language=%s -> %s (system primary=0x%02X)",
            configured.c_str(), current_.c_str(), (unsigned)primary);
    } else {
        Log("[i18n] language=%s -> %s", configured.c_str(), current_.c_str());
    }
    return true;
}

const char* I18n::T(const char* key) const {
    auto it = strings_.find(key);
    if (it != strings_.end()) return it->second.c_str();
    auto fb = fallback_.find(key);
    if (fb != fallback_.end()) return fb->second.c_str();
    return key;
}

// Pure static by design (no i18n context needed) - keep in sync with the
// embedded tables above and assets/languages/*.json.
const char* const* I18n::KnownLanguages(int* count) {
    static const char* const langs[] = { "zh-CN", "en-US", "ja-JP", "ko-KR" };
    if (count) *count = 4;
    return langs;
}

} // namespace pbzfm
