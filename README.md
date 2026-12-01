# PBZ-Framework Menu — 《影之刃零》模组菜单框架

类似 Skyrim 的 [SKSE Menu Framework 3](https://github.com/QTR-Modding/SKSE-Menu-Framework-3)
的《影之刃零》（Phantom Blade Zero, UE 5.7）模组菜单框架。目标：给
[PBZPhotoMode](https://github.com/lin-414/PBZPhotoMode) 这类 UE4SS C++ DLL 模组提供
**快捷键呼出的游戏内设置界面**、多语言、以及可由框架统一编辑的模组配置（含键位）。
模组如何注册自己的分区、设置页与热键，见《模组作者接入指南》。

当前状态：**0.8.3**。0.8.3 修 **NVIDIA 即时重放兼容**：覆盖窗不再在创建时无条件设置 `WDA_EXCLUDEFROMCAPTURE`——NVIDIA 驱动会枚举窗口并查询 `GetWindowDisplayAffinity`，任何非 `WDA_NONE` 的窗口都会让即时重放/ShadowPlay 自动暂停；默认改为 `WDA_NONE`，需要防录屏的用户可在设置页或 `[framework] capture_exclude = true` 显式开启（开启后即时重放会关闭）；无 API / ABI 改动。输入方案与截图直通（0.2.0/0.3.3）已实机验证，机制与实机铁律
详见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)；验证记录在
[docs/VERIFIED.md](docs/VERIFIED.md)。0.8.2 修掉 0.8.1 的一个回归：鼠标停在滑条上会弹 ImGui 的
"2 visible items with conflicting ID" 程序错误（同一 id 的悬停被解析了两次，撞上重复 ID 检测）；
滑条外观与交互不变，仅此一处修正。0.8.1 是**交互修复**：自绘滑条的 Ctrl+点击 改为原生 `TempInput` 就地输入框
（点击即编辑、回车/Tab 提交、Esc 取消，键入值夹取到声明范围），同时修掉 0.8.0 弹窗版"一 Ctrl+点击
就解引用空指针崩溃"的缺陷；无 API / ABI / 配置改动。0.8.0 是**框架侧新增 API（SDK API v5）**、运行时
行为与 0.7.8 一致：新增导出 `PBZFM_GetLanguage()`，返回框架**已解析**的界面语言
（`zh-CN` / `en-US` / `ja-JP` / `ko-KR`；永不为 `auto`、永不为空），客户端模组每帧
轮询即可实时跟随菜单语言——不必再解析 `PBZFM.ini`（`language = auto` 时 ini 值与实际
生效语言无关，且 0.7.6 起用户实例已移到 `Documents\PBZ\PBZFM\`）。0.7.8 只补测试与文档、
**运行时行为与 0.7.7 一致**：
新增"内嵌语言表 ↔ `assets/languages/*.json` 键集合一致"的 CTest 断言（缺键、多键、
空值都失败并点名具体键与文件名，`save_failed` 这类漏项不会再静默发布），并补上 32 槽
分区矩形表的越界路径覆盖。0.7.7 是 0.7.5 审查的收尾：探针改为**默认关闭**
的诊断开关（`PBZFM_PROBE_RENDER=1` 才打开，见下文）、探针 staging 纹理随设备/交换链重建
释放并在回读失败时跳过扫描、`language` 未知标签统一回退英文且不再拼进文件路径、
字体主字体按**实际生效语言**选择、心跳熔断不再跨线程写 Raw Input 状态（改由渲染线程
执行）、热键钩子线程不再打日志。0.7.6 **把配置拆成"只读模板 + 用户 delta"**：
模组目录里的 `PBZFM.default.ini` 只提供默认值、随版本更新（升级会整体替换它）；
玩家真正的设置在 `Documents\PBZ\PBZFM\PBZFM.ini`，且**只记录与模板不同的键**。
于是升级后：没改过的项自动跟随新默认值，改过的项永远保留；删掉 Documents 那份即
恢复出厂。0.7.5 写在模组目录的 `PBZFM.ini` 会在首次运行时被读入并转成 Documents
delta（日志 `migrated legacy config ...`），旧文件只读不改。用户目录不可写时日志打
ERROR、界面气泡提示"保存失败"，绝不伪装成保存成功（本次运行内设置仍生效，重启回到
文件里的旧值）；NaN/Inf 配置一律回落默认值。0.7.4 起提供"到底画了多少"的诊断探针
（ImDrawData 的 cmds/vtx/idx、面板矩形与 alpha、覆盖窗可见性与置顶、背缓冲回读像素、
Present/Commit 结果）——**0.7.7 起默认关闭**，需要时设置环境变量
`PBZFM_PROBE_RENDER=1` 再启动游戏，行为与 0.7.4 完全一致；0.7.3 记录覆盖窗矩形/置顶/
中心点命中窗口与关闭来源；0.7.2 让界面语言默认跟随系统
（`language = auto`，按 Windows 显示语言选中文/英文/日文/韩文，其它回退英文）；
0.7.1 修复渲染线程卡死吞死键鼠的搁浅缺陷（心跳熔断）并补上菜单文本通道
（输入框可键入、输入法可切换）；0.4.0 是面向模组作者的一版（SDK API 版本 2）：

- **ABI 兼容策略**：必需核心 + 可选导出。旧头文件配新框架继续工作，新功能在旧框架上
  退化为 NULL 指针（判空调用），导出名与签名一旦发布永不更改（[sdk/pbzfm.h](sdk/pbzfm.h)，
  API 版本 5）；
- **界面语言查询（0.8.0 / API v5）**：`PBZFM_GetLanguage()` 返回已解析的语言标签
  （`auto` 已解析成具体语言，永不返回空指针/空串），模组每帧轮询即可跟随菜单语言；
  旧框架上该可选导出为 NULL，判空后回退自己的默认值（用法见《模组作者接入指南》）；
- **可写状态与分发包分离（0.7.0；配置布局 0.7.6）**：模组管理器（Vortex 等）
  重部署/升级不会清掉运行时输出，`data\<store>.json`、`Screenshots\` 与自定义字体仍在
  `Documents\PBZ\PBZFM\`（旧文件首次运行自动迁移）；**配置分两份**：随包的
  `<模组目录>\PBZFM.default.ini` 是只读默认值模板（升级即替换），玩家实例是
  `Documents\PBZ\PBZFM\PBZFM.ini`，只保存与模板不同的键（delta）。启动时先取模板值再用
  实例覆盖：新增键自动获得模板值、上游调整过的默认值对没改过的项自动生效、改过的项永远
  优先。模板缺失/损坏时退回编译默认值并记日志；删掉 Documents 实例即恢复出厂。菜单面板
  的位置/大小与上次打开的分区页签随配置持久化，重启即恢复（照片模式工作流：呼出 →
  调整 → 拍照，不再每次重摆面板）；
- **语言跟随系统**：`language = auto`（默认）时按 Windows 显示语言选择中文/英文/
  日文/韩文，系统语言不属于这四种就回退英文；设置页语言下拉第一项即"跟随系统"，
  也可手动指定 `zh-CN` / `en-US` / `ja-JP` / `ko-KR`（运行中改系统语言需重启游戏）。
  手改 ini 填了其它标签一律按未知处理：回退英文，且该值永远不会被拼成文件路径
  （0.7.7）；
- **分类树与嵌套路径**（0.5.0）：侧边栏按模组树形展开（单页模组仍是单行，会话内记忆
  展开状态），模组用 `SetSectionPath` / `ConfigCreatePath` / `AddSectionItemPath` 以
  `"我的模组/冻结方式"` 式路径声明任意层级分类，点分类右侧只显示该分类；
- **UI 缩放与 4K 自适应**（0.6.0）：`ui_scale` 作为整窗 DPI 缩放同时作用于字体、
  面板、侧栏与固定宽度控件；侧栏按当前语言的树节点文本自动测宽，长分类名和
  长键位按钮不会再被固定列宽裁切（见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)）；
- **菜单开关事件** \`OnMenuEvent\`（渲染线程，开/关各一次，免轮询）；
- **热键与键位升级**：\`AddHotkeyEx\`/\`RemoveHotkey\` 组合键热键（修饰键严格匹配），
  schema 新增组合键键位捕获（\`ConfigAddKeyCombo\`，存储 vk | mods<<8）；
- **分区生命周期**：\`RenameSection\` / \`DeleteSection\` / \`RemoveSectionItem\`；
- **纹理 API**：\`LoadTexture\` / \`Image\` / \`DisposeTexture\`（stb_image，渲染线程上传）；
- **Widget 扩充**：InputText / CollapsingHeader / Selectable / ProgressBar / ColorEdit3；
- **玩家侧**：主题 JSON（\`themes\<name>.json\` + 设置页选择器）；
- **工程化**：MIT LICENSE（SDK 头对客户端模组零义务）、THIRD_PARTY_NOTICES、DLL 版本
  资源（版本单一来源 CMakeLists）、CMakePresets/.clang-format、i18n 与框架单测进 CTest
  （0.7.8 起含内嵌语言表与随包语言包的键集合一致性断言）。

手柄适配（XInput：长按选择键呼出/摇杆虚拟光标/XInputEnable 冻结）已开发完成并经
host 确定性回归，**应用户要求暂时搁置、未进正式包**——源码保留在 src/gamepad.*
（未编译，gamepad.h 头部有完整恢复步骤）。

![菜单截图](docs/prototype_menu_open.png)

## 架构

DirectComposition 独立覆盖窗 + 私有 D3D11 设备 + ImGui 1.92，完全不碰游戏的交换链
与 D3D 对象（FSR3 帧生成 / NVIDIA Streamline 安全）；输入靠低级钩子全吞 + 自绘光标 +
Raw Input 改指向，菜单期间镜头冻结、关闭即恢复。为什么是这条路线、以及全部实机铁律
（LL 钩子链插队、Raw Input 注册归属、ClipCursor/ShowCursor 禁区、截图直通两条路），
见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

**方案 C（0.6.0，可选构建）**：把「冻结游戏」从全局钩子换成引擎内冻结
（`bBlockInput` / `SetIgnore*Input`），模块不再安装任何 `WH_*_LL` 钩子、不再改 Raw Input，
因此录屏 / 截图 / 游戏栏的全局热键在菜单打开时照常有效。设计边界、构建方式与实机
验证清单见 [docs/ENGINE_INPUT_PLAN.md](docs/ENGINE_INPUT_PLAN.md)。默认构建仍是零依赖
的 OS 钩子版；引擎版用 `build_engine.bat` 单独出包。

## 构建

需要 VS 2022 BuildTools（C++ 工具集 + 自带 CMake/Ninja）。不依赖 RE-UE4SS 源码、
不需要 UEPseudo/Rust——原型 DLL 对 UE4SS 是零依赖的普通 DLL。

\`\`\`bat
build_all.bat            :: 构建（cmake + ninja），产物 build\PBZFM.dll + build\pbzfm_host.exe
tools\pack.ps1           :: 出 dist\PBZ-Framework-Menu_<版本>.zip（版本取自 CMakeLists，UE4SS 模组包）
ctest --test-dir build   :: i18n 单测（也可手动跑 build\i18n_test.exe）
\`\`\`

**部署约定**：本仓库的自动化只到"构建 + 打包 dist zip"为止——**不向游戏目录部署或复制
任何文件**。实机安装与测试由用户用模组管理器自行完成，测试结论反馈后录入
[docs/VERIFIED.md](docs/VERIFIED.md)。

## 游戏内安装（用户用模组管理器自行完成，自动化不碰游戏目录）

1. 安装 [UE4SS for PBZ](https://www.nexusmods.com/phantombladezero/mods/5)（KintaroModding fork）。
2. 用模组管理器（或手动解压）把 `dist/PBZ-Framework-Menu_0.8.3.zip` 装到
   `<游戏目录>\platform\steam\ue4ss\Mods\`，形成
   `ue4ss\Mods\PBZFM\{dlls\PBZFM.dll, enabled.txt, PBZFM.default.ini, languages\}`。
   包内只有**只读模板** `PBZFM.default.ini`，装包不会覆盖玩家的
   `Documents\PBZ\PBZFM\PBZFM.ini`；后者才是菜单唯一写入的配置（只存与模板不同的键）。
   用户目录不可写时菜单仍能用，但保存会报失败，需要给
   `Documents\PBZ\PBZFM\` 写权限。
3. 启动游戏按 F8；验证清单见包内 README.txt。排障先看 `Documents\PBZ\Logs\PBZFM.log`
   （系统的“文档”目录，自动创建；该位置不可写时回落到 `ue4ss\Mods\PBZFM\PBZFM.log`）。

## 模组作者接入指南（C API / SDK）

零依赖接入头 [sdk/pbzfm.h](sdk/pbzfm.h)（随 dist zip 分发于 \`PBZFM/sdk/\`），唯一外部头
是 \`windows.h\`；所有函数运行时经 \`GetProcAddress\` 解析。完整指南（最小接入、线程契约、
两类页面、schema 控件、热键与组合键、分区生命周期、菜单事件、纹理、多语言、分发落点）
见 **[docs/MOD_AUTHORS.md](docs/MOD_AUTHORS.md)**；可编译参考
[host/demo_mod.cpp](host/demo_mod.cpp)。

## 许可证

MIT，见 [LICENSE](LICENSE)。**SDK 头（sdk/pbzfm.h）对客户端模组零义务**——只 include
该头与运行中的 PBZFM.dll 通信的模组不是本仓库的衍生作品，可用自己的任意许可证分发。
第三方依赖（ImGui、stb_image、stb_image_write）声明见
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

## 目录

\`\`\`
src/            PBZFM.dll 源码（pbzfm 入口 / overlay DComp 渲染 / input 钩子 /
                gamepad XInput 手柄 / game_window 定位与子类化 / config / i18n / menu /
                theme（含 JSON 主题）/ textures / api+registry+schema 模组注册 C API）
sdk/            模组接入头文件 pbzfm.h（API v5：可选解析 + 兼容策略随头分发）
host/           测试宿主（模拟 UnrealWindow + 脚本输入 + 截图；demo_mod.cpp 为模组接入参考实现）
assets/         随包分发文件（PBZFM.default.ini 只读模板、languages/*.json、README.txt）
tests/          i18n/框架单测（CTest）+ ABI 快照编译期校验（0.5.2 / 0.7.0 + v5 尾部断言）
tools/          pack.ps1（版本取自 CMakeLists）
cmake/          version.rc.in（DLL 版本资源模板）
third_party/    ImGui 1.92.1（vendored）、stb_image_write.h、stb_image.h
docs/           架构与实机铁律 / 接入指南 / 验证记录 / 自测截图
\`\`\`

## 下一阶段（按优先级）

1. **实机验证**：0.4.0 全部新功能待实机复核（清单见 docs/VERIFIED.md 底部表）；0.3.3
   遗留的前台判断 + 焦点回归重新抢占一并复核；剩余环境边角：真独占全屏/多显示器、HDR、
   Steam Overlay。
2. 手柄导航：开发完成（0.3.1 host 回归全绿）但**应用户要求暂时搁置、未进正式包**；
   源码保留在 src/gamepad.*（未编译，恢复步骤见 gamepad.h 头注）。剩余：游戏暂停
   （复用 PBZPhotoMode 已验证的暂停栈）。
3. 把 PBZPhotoMode 的 ImGui 诊断面板接成第一个客户端（其 MenuView/MenuActions 快照桥
   直接复用），顺带压测 SDK v3 的事件/纹理/生命周期路径。
4. 参考项目已验证可行的后续方向：每模组翻译文件（languages/<store>.json，模组自带
   翻译不必等框架发版）、呼出键模式（双击/长按 +
   ConsumeToggleKey）、模组分组/归档/排序（0.5.0 已有分类树，模组组织仍开放）、
   AddWindow / AddHudElement（不暂停小窗与常驻 HUD 层）。
   （自定义字体文件夹已于 0.7.0 落地：fonts\ 目录 + 字号设置，"字形范围开关"在
   ImGui 1.92 动态图集下无必要——互补 CJK 字体与图标字体已永久合并、按需加载。）
