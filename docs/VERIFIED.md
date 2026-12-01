# 验证记录

> 承接原 README《已验证》表。约定不变：host 自测可自动化的项标 host 回归；实机
> 结论由用户安装 dist zip 后测试并录入。

## 已验证（模拟游戏窗口，host 自测）

| 项 | 结果 |
| --- | --- |
| 覆盖窗 + DComp 合成 + ImGui 渲染（含中文、逐像素透明） | ✅ |
| F8 快捷键呼出/关闭（低级键盘钩子） | ✅ |
| 菜单打开时鼠标点击命中 ImGui 控件（计数 0→1） | ✅ |
| 配置保存/加载（PBZFM.ini 往返） | ✅ |
| 语言表加载与切换（zh-CN/en-US/ja-JP/ko-KR 内嵌兜底 + 磁盘覆盖回归，24 条/语言） | ✅ |
| 微软雅黑 CJK 字体加载 | ✅ |
| 玄墨鎏金主题（HUD 配色/直角发丝线/标题栏装饰，host 截图比对） | ✅ 2026-11-01 |
| 框架设置入口移出侧边栏（模组列表不再混入框架项），面板左下角"设置"按钮直达框架设置页 | ✅ 2026-11-01 |
| 导入表无 d3d11/dxgi/dcomp（运行时加载） | ✅ |
| 干净卸载（host FreeLibrary 全链退出） | ✅ |
| **实机**：UE4SS 生命周期接入（start_mod/uninstall_mod 空实现） | ✅ 2026-11-01 |
| **实机**：游戏内 F8 开关菜单、2560x1440 渲染、FSR3 帧生成环境稳定 | ✅ 2026-11-01 |
| **实机**：与 PBZPhotoMode 共存（F2 摄影模式 + F8 框架菜单同局） | ✅ 2026-11-01 |
| **实机**：光标管理——游戏进行中开/关、游戏菜单内开/关两种路径均不破坏游戏光标状态 | ✅ 2026-11-01 |
| 菜单打开时鼠标移动输入全吞（游戏镜头不跟随移动）+ ImGui 自绘菜单光标 | ✅ 2026-11-01 |
| **实机**：菜单打开期间镜头冻结、菜单光标 1:1 跟随、系统光标隐藏；关闭后相机与游戏菜单光标即恢复 | ✅ 2026-11-01 |
| **实机**：经框架界面改绑 PBZPhotoMode 键位（key_toggle 捕获）并正常保存 | ✅ 2026-11-01 |
| **实机**：界面拖动移动/调整大小保留（会话内） | ✅ 2026-11-01 |
| 手柄适配（长按选择键呼出/A 点击/摇杆/XInputEnable 冻结往返）host 回归全绿 | ✅ 2026-11-01（0.3.1 已搁置，未进包） |
| 截图直通状态机（Ctrl+Alt+F9 开借用窗口→键鼠放行→宽限期+前台回游戏自动恢复隔离；呼出键始终可关菜单）host 回归 | ✅ 2026-11-01 |
| 截图直通键菜单内编辑（点击组合键重捕获带修饰键、× 删除、添加追加；改完即时生效并写回 ini；host 设置页截图目检） | ✅ 2026-11-02 |

## 0.4.0 新增（host 回归通过；实机复核待做）

| 项 | 结果 |
| --- | --- |
| ABI v2：必需核心 + 可选导出（旧头文件/demo_mod 零改动继续工作） | ✅ 2026-11-01 host 回归 |
| 菜单开关事件（OnMenuEvent）分发（渲染线程，开/关各一次） | ⏳ 待实机（host 未断言） |
| 组合键热键 AddHotkeyEx(vk+mods 严格匹配) / RemoveHotkey | ⏳ 待实机（host 未断言） |
| schema 组合键捕获（SCH_KEYCOMBO，修饰键 + 末键） | ⏳ 待实机（host 未断言） |
| 分区生命周期 RenameSection / DeleteSection / RemoveSectionItem | ⏳ 待实机（host 未断言） |
| 主题 JSON（themes\<name>.json 覆盖颜色/圆角/边框；设置页选择器） | ⏳ 待实机（host 未断言） |
| 纹理 API LoadTexture/Image/DisposeTexture（stb_image，渲染线程上传） | ⏳ 待实机（host 未断言） |
| 新 Widget：InputText/CollapsingHeader/Selectable/ProgressBar/ColorEdit3 | ⏳ 待实机（host 未断言） |
| DLL 版本资源（0.4.0）+ i18n_test 进 CTest（32 条/语言 ALL OK） | ✅ 2026-11-01 |

## 0.5.0 新增（host 回归通过；实机复核待做）

| 项 | 结果 |
| --- | --- |
| 侧边栏分类树（单页模组单行、展开箭头、**默认全部收起**、点击即切换展开/收起、选中金色 + 朱砂条） | ⏳ 待实机（host 截图覆盖） |
| 嵌套路径 API：SetSectionPath / ConfigCreatePath / AddSectionItemPath（'/' 分隔、'\\' 转义、中间节点自动创建） | ✅ demo_mod "演示模组/高级参数" 经 host 回归 |
| 展开状态仅会话内、默认收起（不写 PBZFM.ini，按用户选择） | ✅ 设计确认（0.7.0 起改为：选中路径随 `[session]` 跨会话恢复并沿途展开，其余展开集仍会话内，见下方 0.7.0 节） |
| v1 兼容：单段名 Rename/Delete/Remove 与旧调用不变；GetSectionCount/Rect 仍按根行枚举 | ✅ host 回归全绿 |

## 0.5.1 新增（host 已验证；实机复核待做）

| 项 | 结果 |
| --- | --- |
| 面板缩放联动：拖拽调整面板大小时字体、侧栏与按钮宽度按面板宽度等比缩放（字体整体封顶 0.7–1.8 倍），并受窗口最小/最大尺寸限制 | ✅ 2026-11-02 host 截图对比（默认/放大/最小三态） |

## 0.6.0 新增（host 回归通过；实机复核待做）

| 项 | 结果 |
| --- | --- |
| UI 缩放与 4K 自适应布局：`ui_scale` 整窗缩放（字体/面板/侧栏/固定宽度控件），侧栏按当前语言树文本自动测宽，长分类名与键位按钮不裁切 | ✅ 2026-11-06 构建 + host 回归（默认 1.0）；1.8x 长名截图见 docs/ARCHITECTURE.md |

## 方案 C：引擎内输入（0.6.0，可选构建）

| 项 | 结果 |
| --- | --- |
| 后端策略纯判定（auto/engine/os × 引擎就绪）+ `input_mode` ini 往返 | ✅ 2026-11-05 framework_test |
| `PBZFM_ENGINE_PORT=OFF`：导入表无 UE4SS，行为与 0.5.2 一致 | ✅ 2026-11-05 构建 + ctest 全绿 |
| `PBZFM_ENGINE_PORT=ON`：真实 UE4SS 头 + `UE4SS.lib` 编译链接通过；导入表含 UE4SS.dll + 动态 CRT | ✅ 2026-11-05 build_engine.bat + ctest 全绿 |
| 实机：菜单开着时录屏/截图/游戏栏热键仍有效 | ⏳ 待实机（本机游戏目录已卸载模组） |
| 实机：菜单开着时 WASD/鼠标不动；关闭即恢复；反复开关 20 次 + 切图不过期 | ⏳ 待实机 |
| 窗口消息输入通道（引擎模式无全局钩子）：键盘/呼出键/键位捕获走游戏 WndProc，鼠标走覆盖窗 | ✅ 2026-11-05 两套构建 + ctest；实机行为待验证 |
| 冻结重新施加：WM_ACTIVATE/WM_SETFOCUS 立即补 + 200ms 读回校验（修 N 卡浮层抢焦点后左键漏给 PhotoMode） | ✅ 2026-11-05 两套构建 + host 回归；实机待复核 |
| 引擎模式也做进程级 Raw Input 改指向（鼠标+键盘），挡住绕过 PlayerController 的输入 | ✅ 2026-11-05 host 回归（steal/restore 全链路，sinks removed 正常） |
| Raw Input 归属判定改用 hwndTarget（修 4Hz 重抢导致还原表丢游戏鼠标、关菜单后相机死） | ✅ 2026-11-05 三套构建 + host 回归 |
| **修复：关菜单后鼠标视角永久失效** —— `SetIgnoreMoveInput`/`SetIgnoreLookInput` 是 uint8 堆叠计数；旧代码 `EnsureFrozen` 5Hz 无条件 `Set(true)`，撤销只减一层。现改为读回 `Is*InputIgnored`，只在游戏清零时补一层并记录层数，退出逐层释放 | ✅ 2026-11-06 代码 + `C ignore lock tracker` 单测 + engine/os 双构建；实机复核待做 |
| **修复：引擎模式不再改 Raw Input**（按 `engine_port.h` contract）；OS 模式还原表丢失时不再 `RIDEV_REMOVE`，改为把 mouse 条目交还游戏窗口 | ✅ 2026-11-06 双构建 + host `--synthetic` fail=0 |
| 覆盖窗 WDA_EXCLUDEFROMCAPTURE（N 卡不再把菜单当录制目标，关菜单不再结束录制） | ✅ 2026-11-05 host 日志可见；实机待复核 |

## 2026-11-07 新增可选导出 PBZFM_CloseMenu（未实机）

- v3 可选导出：请求覆盖菜单关闭（g_closeRequest，帧首 SetVisible(false)，延迟到帧边界，
  可在页面渲染回调内安全调用）。
- 用途：PBZPhotoModeCpp 的「点击取焦」按钮——点击即关菜单并进入游戏内取焦态。
- ABI 校验已登记 exports_baseline.txt（67 exports）；release 构建无测试钩子。
- 实机验证：待 PBZPhotoModeCpp 菜单按钮联调。

## 0.7.0 新增（host 回归通过；实机复核待做）

| 项 | 结果 |
| --- | --- |
| 用户态目录 `Documents\PBZ\PBZFM\`：用户 ini + `data\<store>.json` + `Screenshots\`，模组目录零写入 | ✅ 2026-11-07 host 两连跑：模组目录 ini mtime 前后不变；用户 ini 首跑 seed、次跑 "user config loaded" 优先加载 |
| store 迁移：旧 `Mods\PBZFM\data\<store>.json` copy-once 到用户目录，原文件保留（模组目录只读，连删除都不做） | ✅ framework_test「0.7.0 store migration」 |
| `[ui] panel_*` / `[session] last_*` ini 往返；半写 rect（任一分量缺失/哨兵）整体按"未调整"丢弃 | ✅ framework_test「0.7.0 ui/session config」 |
| 面板 rect / 上次分区+页签+设置页 跨会话恢复：首帧恢复、节点不存在丢弃（不清 stored 值）、选中路径沿途展开 | ✅ host 回归（ini 中 panel_x/y/w/h、last_section 为真实渲染路径写回）；实机复核 ⏳ |
| `UserStateDir` 懒初始化竞态（demo 注册线程 vs init 线程，check-then-act 把空目录交给 seed）→ `std::call_once` 修复 | ✅ 2026-11-07 host 复现（seed 落 `\PBZFM.ini` err=5）→ 修复后 seed/加载均正常 |
| 引擎版（PBZFM_ENGINE_PORT=ON）同路径编译 | ✅ 2026-11-07 build_engine.bat 全绿 |
| Documents 不可写回落 ModRoot（与日志同策略） | ⏳ 待实机（需真实受限环境） |
| 实机：Vortex 部署下调设置并关菜单 → 不再出现"文件在管理器外被修改"；Vortex 重部署/更新模组后用户设置仍在 | ⏳ 待实机 |
| 实机：4K 调整面板 + 停在 LOOK 页 → 重启游戏恢复面板与页签 | ⏳ 待实机 |

## 0.7.0 UI 美化包（host 回归 + 截图目检通过；实机复核待做）

| 项 | 结果 |
| --- | --- |
| FontAwesome 图标字体合并（fa-solid-900.ttf）：标题栏 × 图标正常渲染；fonts\ 缺失时回退 '?' 并写警告日志 | ✅ 2026-11-07 host 截图（补 fonts\ 后 × 生效）；实机待复核 |
| 自绘药丸开关（schema BOOL / PBZFM_Checkbox）：行高与原 Checkbox 一致，knob 缓动，点标签也可切换 | ✅ host 截图（演示模组"启用特效"）；实机待复核 |
| 自绘滑条（INT/FLOAT / PBZFM_Slider*）：金色进度填充 + 银 grab + 右对齐数值，Ctrl+点击就地变输入框（键入值夹取到 mn/mx；回车/Tab 提交，Esc 或点别处取消） | ✅ 外观：host 截图（ui_scale / opacity / font_size）；✅ Ctrl+点击 交互：framework_test「slider Ctrl+click input」（2026-11-12 device-free ImGui 驱动，覆盖键入精确值 / 越界夹取 170 / 回车提交标记 / Esc 还原 / 普通点击仍拖动 / NoInput 关闭 / 编辑期间下方行不位移）；⚠️ 弹窗版（含空指针缺陷）已作废，其「FOV 120」截图不再适用；实机复核 ⏳ |
| 分组标题（朱砂印 + 鎏金文字 + 延伸细线）替代 SeparatorText | ✅ 构建通过（host demo schema 无 GROUP 项；实机以 PBZPhotoMode 页面复核）⏳ |
| 控件/弹窗 4px 轻圆角、窗体保持直角（银括角不变） | ✅ host 截图 |
| 开窗 0.12s 淡入（openT 平滑步进，diag openT=1.00） | ✅ host 日志 + 截图 |
| toast 气泡（保存/截图/捕获反馈，右上角，淡入淡出） | ✅ 构建通过；自动化未点截图按钮，实机复核 ⏳ |
| Ctrl+S 保存当前页 + 底栏右侧 "Esc 关闭 · Ctrl+S 保存" 提示 + footer 顶部细线 | ✅ host 截图（提示文案渲染正常）；快捷键实机复核 ⏳ |
| 键位捕获模态：等待态（键盘图标+呼吸）/ 结果态（键名+冲突朱砂提示）/ 保存·取消；Esc 捕获视为取消；弹窗打开时 Esc 不再穿透关闭整菜单 | ✅ 构建通过 + 代码走查；自动化未驱动，实机复核 ⏳ |
| 面板 rect 按窗口比例持久化（panel_w=1.1076 实测往返）；legacy 绝对像素（>2.0）一次性转换 | ✅ host（ini 写回比例）+ framework_test「0.7.0 ui/session config」改版全绿 |
| 自定义字体：fonts\（随包）+ Documents\PBZ\PBZFMonts\ 扫描、字号 14-26、ReloadFonts 帧间重建、用户字体缺 CJK 时自动合并互补字库 | ✅ 设置页截图（系统默认 + 字号 18 渲染正常）；自定义字体实机复核 ⏳ |
| i18n 新键 ×12（footer_hints/no_pages/toast_captured/capture_*/font_*）四语言 + 内嵌表 | ✅ i18n_test 全绿 + JSON 校验 |
| `(no pages)` 本地化、kVersion 编译回退 0.6.0→0.7.0 | ✅ 构建宏验证（host 显示 version 0.7.0） |
| 设备重建（RebuildGraphics）后字体/图标仍可用（LoadFonts 在 InitImGui 内） | ⏳ 待实机（需真实设备丢失） |
| pack.ps1 打包 fonts\；assets\README.txt/PBZFM.ini 注释更新 | ✅ 脚本改动；verify_pack 待跑 ⏳ |
| 侧栏节点卡片化：每个树节点/页签行为独立圆角卡片（depth-0 组卡更强、hover 增亮、选中金色底 + 鎏金边框），行距分隔；行组件钉到卡高（点击区=整卡）、Selectable 方形底透明化、标签像素级垂直居中（自绘 AddText，2026-11-08 按反馈去掉朱砂竖杆并修正文字偏上） | ✅ 2026-11-08 host 截图（演示模组树三卡 + 选中态）；实机以 PBZPhotoMode 11 节点列表复核 ⏳ |
| 枚举下拉/进度条/设置页三个下拉换入自绘控件族（widgets::Combo/ProgressBar，on_open 重扫逻辑保留） | ✅ host 截图（画质预设、语言/主题/字体下拉新样式） |

## v4 mod API + 客户端控件通道（2026-11-08，host 回归通过；实机复核待做）

| 项 | 结果 |
| --- | --- |
| v4 可选导出 `PBZFM_SliderFloatEx`：自绘滑条透传滑条 flags（`PBZFM_SLIDER_LOGARITHMIC` 0x20 = ImGuiSliderFlags_Logarithmic 1.92.1 位值，跨数量级字段用）；Api 结构尾部追加、`PBZFM_API_VERSION` 3→4、exports_baseline.txt 登记（68 exports） | ✅ abi_compat_test 编译守卫 + check_abi_exports「0 missing」（dev 构建仅测试钩子告警）；实机待复核 |
| 自绘滑条提交语义对齐原生：拖动中 `MarkItemEdited`，调用方 `IsItemDeactivatedAfterEdit()` 松手触发（引入 imgui_internal.h）；Ctrl+点击键入由原生 TempInput* 接管（轨道即活动项，MarkItemEdited 断言安全），由调用方「changed 且非拖动态即提交」兜底 | ✅ 代码走查 + 客户端接线上机；实机待复核 |
| 滑条/下拉支持 `SetNextItemWidth`：显式设宽生效（客户端 [控件][按钮] 窄行用），窗口默认（DC.ItemWidth≈65% 宽与显式设宽区分）仍满宽，框架自身页面布局零变化 | ✅ 构建通过；实机以框架设置页复核 ⏳ |
| `PBZFM_Checkbox` 药丸缓动补齐：dt 由 0（瞬跳）改为 `GetIO().DeltaTime`，模组页与框架页同款 knob 缓动 | ✅ host 截图；实机待复核 |
| 客户端 PBZPhotoModeCpp 换皮：Bool 行/滑条行独立开关走药丸（隐藏标签），滑条走 SliderFloatEx（对焦距离/对焦步进对数刻度），Enum/语言/风格预设走框架 Combo；无 v4 导出的旧框架回退原生滑条并恢复「标签在左」旧行布局 | ✅ 客户端 DLL 重建链接通过；实机与框架 0.7.0 控件复核同批次 ⏳ |

## 2026-11-08 修复：自绘控件 `##` 隐藏标签（host 回归 fail=0 + 截图目检通过；实机复核待做）

实机反馈（PBZPhotoMode 摄影页截图）：药丸开关旁原样打印 `##toggle_vignette`、下拉框内打印
`##look_preset_select`。根因：0.7.0 自绘控件族（Switch/Slider/Combo/GroupHeader）自绘文本，
没走 ImGui 的 `FindRenderedTextEnd` —— 原生控件对 `##id` 隐藏标签不显示文本，自绘版原样打印。

| 项 | 结果 |
| --- | --- |
| widgets.cpp 增加 `LabelEnd()`（ImGui::FindRenderedTextEnd 封装），Switch/Slider(轨道+Ctrl弹窗)/Combo/GroupHeader 四处标签按 `##` 截断；`##` 开头 = 不绘制文本项（对齐原生 Checkbox 无标签行为，标签点击切换分支同步守卫）；PushID 仍用全串（id 语义与原生一致） | ✅ host 截图：`##demo_hidden_switch` 开关只渲染药丸、`##demo_hidden_combo` 下拉只渲染值+箭头；可见标签（启用特效/视野/画质预设/语言/主题/字体等）零变化 |
| demo_mod.cpp 自定义页新增两行守卫：`[Checkbox ##id][SameLine][SliderFloat "标签"]` 与 `[Button][SameLine][Combo ##id]`（客户端 PBZPhotoModeCpp 同款行型），防回归 | ✅ 03_custom_page.png 目检 |
| host 回归（真实输入 + --synthetic 两种模式） | ✅ fail=0（含 passthrough 借用窗全流程）；i18n_test / framework_test 全绿 |
| 实机复核：PBZPhotoMode 摄影页五个 `##toggle_*` 开关行 + `##look_preset_select` 下拉 | ⏳ 换新 PBZFM.dll 后待玩家确认 |

## 2026-11-08 修复：Combo 下拉箭头改为自绘三角（host 截图目检通过；实机复核待做）

实机反馈（PBZPhotoMode 客户端页截图）：下拉框值右侧的箭头渲染成 `?`。根因：客户端页整页
`ImGui::PushFont(page_font_)`（只合并 msyh+malgun，无 FontAwesome），框架 `api_.Combo` 在
回调内画 `icon::CaretD`（f0d7）时用的是客户端字体 → 缺字 → `?`。标题栏 ✕ 正常是因为它画在
框架自己的帧里（带图标字体）。侧栏箭头本来就是自绘三角，Combo 改成同一做法后与字体彻底解耦。

| 项 | 结果 |
| --- | --- |
| widgets::Combo 箭头由 `icon::CaretD` 字形改为 `AddTriangleFilled` 自绘三角（尺寸/配色沿用侧栏箭头：r=0.28×行高、hover/展开提亮、TextDisabled 日常态）；hit 区与 valueRight 布局不变 | ✅ host 截图：画质预设/语言/主题/字体/预设下拉三角箭头渲染正常，与侧栏风格一致 |
| 客户端推字体场景不再依赖图标字体（控件族内已无任何字形依赖：Switch/Slider/ProgressBar/GroupHeader 本就无字形，toast/标题栏/捕获弹窗画在框架帧里不受影响） | ✅ 代码走查 + client 源扫查（client 自身无字形使用） |
| 实机复核：PBZPhotoMode 语言/风格下拉与画面效果页（若走框架 Combo）箭头 | ⏳ 换新包待玩家确认 |

## 2026-11-08 调整：侧栏卡片标签水平居中（host 截图目检通过；实机复核待做）

实机反馈（PBZPhotoMode 11 节点列表）：卡片很宽、标签靠左，右侧大片空白，观感不像游戏菜单按钮。
改为标签（连同折叠箭头）在卡片内**水平居中**，与既有垂直居中合成完整的卡片内居中。

| 项 | 结果 |
| --- | --- |
| RenderTreeNode：删掉独立 `##caret` 点击条（合并进整卡 `##row`，点击=展开/收起+选中，与注释声明的"无独立 caret 控件"一致）；三角箭头+标签作为一个块在卡内水平居中（文本超宽时回退左对齐并裁剪）；hover 高亮改用整行 hover | ✅ host 截图（▼演示模组/高级参数/演示模组·自定义 三卡居中 + 选中金色态） |
| 页签子行（pages.size()>1 的 pgi 行）同样居中 | ✅ 代码走查（host 演示模组单页不触发该路径；实机以 PBZPhotoMode 多页节点复核 ⏳） |
| host 回归 fail=0；framework_test 全绿 | ✅ |

## 2026-11-09 修复：菜单打开后整机键鼠无响应 + 菜单内无法键入文本（host 回归 fail=0；实机复核待做）

实机反馈：打开叠加层后"什么都做不了，鼠标没反应，也切换不了英文"。代码走查定位到两个独立缺陷：

1. **搁浅缺陷**：菜单打开时 LL 钩子吞掉全部键鼠，唯一能解除吞食的是渲染线程（消费
   队列、响应 F8/Esc）。若渲染线程在 `SetVisible(true)` 内部死掉或卡死（模组
   `OnMenuEvent`/页面回调、字体重建、设备重建），旧代码没有任何检测——钩子会**永久吞死**
   键鼠，用户只能强杀游戏进程。这正是"打开叠加层后什么都做不了"的机制。
2. **文本缺陷**：钩子把按键吞在输入法之前（`ToUnicode` 从未被调用、`AddInputCharacter*`
   从未被喂），`InputText` 控件收不到任何键入；输入法的切换热键本身也被吞——
   "切换不了英文"。

| 项 | 结果 |
| --- | --- |
| 渲染线程心跳 + 钩子侧熔断：`SetVisible(true)` 先 `InputArmHeartbeat()`（2s 宽限），`RenderFrame` 每帧消费完输入后 `InputPumpHeartbeat()`；KbProc/MouseProc 检测到 `g_menuOpen` 为真但心跳过期 >2s 时调 `OverlayEmergencyInputRestore()`（恢复 Raw Input 归属 + `g_menuOpen=false`），钩子立刻停止吞食。应急路径刻意不碰窗口/ShowWindow（钩子回调里跨线程窗口调用会阻塞）——画面可能仍冻结，但键鼠与呼出键立即还给用户 | ✅ framework_test + synthetic fail=0 |
| 菜单文本通道：`InputEvent::Char`（1-2 个 UTF-16 单元）；OS 钩子路径在 KbProc 下行沿用 `VkToChars()`（`ToUnicodeEx` + 前台窗口布局，Ctrl 不产文本，Esc/Enter 等控制字符走 Key 事件）产出布局字符；引擎模式 `WM_CHAR` → `InputPushCharWchar`。overlay.cpp 消费端 `AddInputCharacterUTF16`（ImGui 自动合并代理对）。逐出策略：Char 可被挤出（丢字可容忍），永不被判成 up-edge | ✅ framework_test "text channel (menu typing)" 全绿（字母大小写/Shift 符号/Ctrl 零产出/控制字符拒绝/空格） |
| host 回归（--synthetic 全流程：开菜单/点击/设置页/直通借用窗/关菜单/B2 子类化还原） | ✅ fail=0 |
| real 模式回归（F8 经 LL 钩子路径） | ⏳ 本机桌面被占用时钩子收不到注入按键（ARCHITECTURE.md 已知系统行为）；需无人值守桌面重跑 |
| 实机复核：开菜单后键鼠立即响应；卡死场景（若复现）≤2s 自动解除吞食并留 `[input] ERROR: menu is open but input has not been consumed` 日志；设置页输入框可键入字母/数字 | ⏳ 换新包待玩家确认 |

## 2026-11-08 美化：Combo 选项弹窗换入卡片族（host 06_combo_popup 目检通过；实机复核待做）

实机反馈：下拉的**选项列表**还是原生 Selectable 样式（闭合控件已换肤，弹窗没换）。弹窗改为
侧栏卡片同族：圆角弹窗 + 每个选项一张圆角卡片（选中=金色字+鎏金描边+暖金底+朱砂竖杆，
hover=亮底+银线，常态=暗底+弱银线），文字随侧栏同步居中；窗口可横向长过控件以放下最长项。

| 项 | 结果 |
| --- | --- |
| widgets::Combo 弹窗：Selectable → InvisibleButton + 自绘卡片（点击/键盘 nav 激活/方向键焦点语义不变，SetItemDefaultFocus 锚定当前值）；WindowRounding/WindowPadding/ItemSpacing 推样式实现圆角弹窗与卡片间距 | ✅ host 截图 06_combo_popup.png（选中金杆金字 + hover/常态卡片层次） |
| host 新增确定性弹窗截图通道：demo_mod 记录隐藏标签 Combo 的 LastItemRect 并导出 `PBZFMDEMO_GetCombo`，host 计时器 21/22 在自定义页点击展开 → `shots/06_combo_popup.png` | ✅ 两次运行稳定（572,261 命中） |
| host 回归 fail=0；framework_test 全绿 | ✅ |
| 实机复核：PBZPhotoMode 语言/风格下拉与冻结模式下拉的选项列表 | ⏳ 换新包待玩家确认 |

## 0.7.6 修复：配置分层 / 保存失败上报（host 回归 fail=0；实机复核待做）

| 项 | 结果 |
| --- | --- |
| 配置拆分：`<模组目录>\PBZFM.default.ini` 只读模板 + `Documents\PBZ\PBZFM\PBZFM.ini` 唯一写入实例（`[meta] format = 2`，只存与模板不同的键）；模板缺省/损坏退回编译默认值 | ✅ framework_test「0.7.6 config layers」 |
| 0.7.5 写在模组目录的 `PBZFM.ini` 首次运行迁移为 Documents delta，源文件字节与 mtime 不变 | ✅ framework_test「0.7.6 config layers」 |
| 保存失败不再伪装成功：`SaveDelta` 返回 false → 日志 ERROR；带 toast 的保存立刻提示，关菜单时置 `pendingSaveFailed`、下次打开首帧补提示 | ✅ 2026-11-10（代码核对 + host 关闭链） |
| 配置浮点 NaN/Inf 清理：`ui_scale`/`ui_opacity`/`font_size`/`fov`/`panel_*` 回落默认值 | ✅ framework_test「0.7.6 config layers」 |
| 随包只发模板：`PBZFM.ini` 一旦出现在包内，`pack.ps1` 直接拒绝打包 | ✅ pack.ps1 守卫 |
| `SchemaSaveConfigNow` 返回值化 + `save_failed` 文案补齐四种语言 | ✅ 2026-11-10 构建 + i18n_test |

## 0.7.7 修复：探针 / 输入熔断 / 语言标签收尾（host 回归 fail=0；实机复核待做）

| 项 | 结果 |
| --- | --- |
| 探针默认关闭，`PBZFM_PROBE_RENDER=1` 恢复 0.7.4 行为（synthetic 回归仍 fail=0） | ✅ 2026-11-10 host |
| H-A：staging 随 `ResizeSwapchain`/`ResetD3DObjects` 释放；窗口 1280x720→1024x600 重开后 `probe scan` 报告新尺寸，无 CopyResource/设备失败行 | ✅ 2026-11-10 host |
| M-C：心跳熔断只置 `g_menuOpen=false` + restore 请求，`rawState`/`rawList` 单写者（渲染线程）；关闭路径回归 | ✅ 2026-11-10 host（静态核对 + 关闭链） |
| L-A/L-C：未知、空、路径式 `language` 回退 `en-US` 且不拼成文件路径（i18n_test 新增 6 条断言） | ✅ 2026-11-10 ctest |
| L-D：主字体按 `i18n->Current()`（实际生效语言）判断 | ⏳ 实机复核（auto + 韩文系统） |
| L-E：热键钩子线程不再 `Log`，孤儿热键改为计数、由渲染线程输出 | ✅ 2026-11-10 |
| L-F：新增 0.7.0 ABI 快照（v3/v4 成员偏移 + 新导出签名），随构建编译；0.5.2 快照保留 | ✅ 2026-11-10 |

## 0.7.8 补齐：语言包一致性断言 + 分区矩形越界覆盖（无运行时改动）

| 项 | 结果 |
| --- | --- |
| S1：内嵌语言表 ↔ `assets/languages/*.json` 键集合必须完全一致（缺键/多键/空值都失败并打印键名与文件名）；四语各 48 键，当前完全一致 | ✅ 2026-11-10 ctest `[s1] OK: 4 language(s) x 48 keys` |
| S1 反向验证：临时副本删掉 `save_failed` 后测试失败并点名 `en-US.json lacks key(s) ... save_failed` | ✅ 2026-11-10（临时副本，已删除） |
| L4：32 槽分区矩形越界路径（index 32 / -1 被拒、count 不膨胀、reset 清空） | ✅ framework_test「L4 section rect slots」 |
| 文档：`PBZFM_PROBE_RENDER=1` 开法已在 README.md 与包内 README.txt 写明（0.7.7 起）；VERIFIED.md 补 0.7.6 条目 | ✅ 2026-11-10 |
| 运行时：除版本资源外 DLL 行为与 0.7.7 一致 | — |

## 0.8.0 新增：`PBZFM_GetLanguage()`（SDK API v5；运行时行为与 0.7.8 一致）

| 项 | 结果 |
| --- | --- |
| 导出 `PBZFM_GetLanguage()` 返回已解析语言标签（`zh-CN`/`en-US`/`ja-JP`/`ko-KR`；`auto` 已解析，未加载表时为 `en-US`，永不 `auto`/NULL/空串） | ✅ `src/api.cpp` 读取 `pbzfm::g_i18n.Current()`；`dumpbin /exports build/PBZFM.dll` 第 33 号导出 `PBZFM_GetLanguage` |
| `PBZFM_Api` 尾部追加 `const char* (*GetLanguage)(void)`（v4 块之后）；`PBZFM_API_VERSION` 4→5；ABI 版本保持 1；旧导出名/签名不变 | ✅ ABI 守卫编译通过（0.7.0 快照 + v5 断言：偏移 == 0.7.0 结构大小、结构只增长一个函数指针、`PBZFM_GetLanguage` 签名 `const char*(*)(void)`） |
| 旧框架缺该字段时 `PBZFM_LoadApi` 保持 NULL（`PBZFM_GET_OPT`） | ✅ 与 v2–v4 可选成员同语义 |
| framework_test：未加载 → `en-US`；显式 `ja-JP`；`language=auto` → 四种标签之一且 ≠ `"auto"`；未知标签 → `en-US`；均与 `I18n::Current()` 一致 | ✅ ctest `framework_test` `[test] 0.8.0 language export PASS` |
| `tests/abi/exports_baseline.txt` 68→69；ABI 闸门 | ✅ `[abi] OK: 69 exports match baseline (missing=0, new=0, test-hooks=0)` |
| OFF Release 构建 + ctest | ✅ `100% tests passed out of 2` |
| 临时 ON 构建 host `--synthetic`，状态目录固定在临时构建目录 | ✅ `[host] host done, fail=0`；日志 `PBZFM 0.8.0 loading`、`[paths] user state dir pinned by PBZFM_STATE_DIR`；真实 `Documents\PBZ\PBZFM\` 零变化（`PBZFM.ini` 仍 558B / 10:01:40） |
| 出包 | ✅ `dist/PBZ-Framework-Menu_0.8.0.zip`（13 项，无 `PBZFM.ini`），包内 DLL 与 `build/PBZFM.dll` SHA256 一致（`A00DAE20…E909F89C`） |
| `assets/PBZFM.default.ini` 是否需要新键 | 不需要：语言沿用既有 `language` 键（`auto` / 四种标签），模板零改动 |
| 实机 | ⏳ 待用户在游戏内确认 PhotoMode 跟随（框架侧查询接口已就绪） |

## 0.8.1：自绘滑条 Ctrl+点击 就地输入（运行时行为与 0.8.0 一致；无 API / ABI / 配置改动）

| 项 | 结果 |
| --- | --- |
| 实现：`widgets::SliderScalarImpl` 改用原生 `TempInputIsActive` / `TempInputScalar`（label 传 `"##track"` 复用 item id），删除 0.7.0 的弹窗外壳 | ✅ `src/widgets.cpp` |
| 修 P0：旧弹窗版 `s_edit.f = *fv; s_edit.i = *iv;` 无条件解引用空指针（float 滑条读 `*iv`、int 滑条读 `*fv`），任何一次 Ctrl+点击 = 读地址 0 → 注入进程（游戏）崩溃 | ✅ 已随弹窗版一并删除 |
| 编辑期间只用 `ItemAdd` 提交 item：`InvisibleButton` 的 `ButtonBehavior` 会在松手帧 `ClearActiveID()`（实测 `ActiveId=0`、`TempInputId==id`），编辑器开出一帧即死 | ✅ `ItemAdd` 负责 `KeepAliveID`（imgui.cpp:5405-5411） |
| 编辑期间只有一次 `ItemSize`（由输入框的 `InputTextEx` 负责）：否则行高翻倍、下方所有行下移（stock 滑条有此现象） | ✅ framework_test 断言下方行 y 全程不变 |
| 键入值恒夹取 `[mn, mx]`（不跟随 stock 的"默认不夹取"）：游戏侧控件不得写入越界值，且 schema 载入时会再夹一次 | ✅ 键入 999 → 170 |
| 回归：`tests/framework_test.cpp` 新增 `slider Ctrl+click input`（device-free：裸 ImGui 上下文 + ImGuiIO 事件驱动，不依赖设备/游戏窗） | ✅ `ctest` 2/2 全绿；覆盖 Ctrl+点击不改值 / 键入 120 精确落值 / 999 夹取到 mx / 回车提交标记 (`IsItemDeactivatedAfterEdit`) / Esc 还原 / 普通点击仍拖动 / `NoInput` 关闭输入框 / 无布局位移 |
| `ImGuiSliderFlags_NoInput`（新增 SDK 宏 `PBZFM_SLIDER_NO_INPUT` = 0x80）可关闭输入框 | ✅ `sdk/pbzfm.h` + 回归用例 |
| ABI / 导出集合 / 配置格式 | 无改动（只新增一个 `#define`；`tests/abi/exports_baseline.txt` 不变） |
| OFF Release 构建 + ctest + 出包 | ✅ `dist/PBZ-Framework-Menu_0.8.1.zip`（`-DPBZFM_TEST_HOOKS=OFF`，ABI 闸门通过） |
| 实机 | ⏳ 待用户在游戏内确认：Ctrl+点击 → **松开 Ctrl** 输入 → 回车；输入法开启时；4K 缩放 |

## 0.8.2：修 0.8.1 的滑条重复 ID 告警（无 API / ABI / 配置改动）

| 项 | 结果 |
| --- | --- |
| 现象（实机回传）：鼠标停在自绘滑条上，ImGui 弹红色 `Programmer error: 2 visible items with conflicting ID!` | 0.8.1 在 `SliderScalarImpl` 里既显式调 `ItemHoverable()`，又调 `ButtonBehavior()`（内部再调一次）→ 同一 id 每帧解析两次悬停 → `HoveredIdPreviousFrameItemCount == 2`，触发 imgui.cpp:4754 / 5386 的重复 ID 检测 |
| 修复：悬停只解析一次——Ctrl+点击 判定改为几何命中（`g.HoveredWindow == 当前窗口 && IsMouseHoveringRect(trackBB)`），hover/active 交给唯一一次 `ButtonBehavior()` | ✅ `src/widgets.cpp`（注释写明原因与出处，防回退） |
| 回归：连续 hover 3 帧后断言 `HoveredIdPreviousFrameItemCount <= 1`、`DebugDrawIdConflictsId == 0`，同时 `IsItemHovered()` 仍为真（悬停语义未丢） | ✅ framework_test「slider Ctrl+click input」新增第 0 步 |
| 0.8.1 的其余行为不变（Ctrl+点击 就地输入、夹取、回车提交、Esc 取消、普通拖动、NoInput） | ✅ 同一用例其余断言全通过 |
| OFF Release 构建 + ctest + 出包 | ✅ `dist/PBZ-Framework-Menu_0.8.2.zip` |
| 实机 | ⏳ 待复核：滑条悬停不再弹错；Ctrl+点击 输入、拖动照旧 |

## 0.8.3：NVIDIA 即时重放兼容（host 构建 + 本机环境核对；实机待复核）

实机反馈：启用 NVIDIA 即时重放时，框架覆盖窗会让即时重放自动关闭。根因是 NVIDIA 驱动
会枚举窗口并查询 `GetWindowDisplayAffinity`：任何声明 `WDA_EXCLUDEFROMCAPTURE` 的窗口都被
当成受保护内容，驱动宁愿暂停录制也不录到黑块。旧版在 `CreateOverlayWindow` 启动时就给覆盖窗
打上该标记，所以只要游戏在运行，即时重放就无法保持开启。

| 项 | 结果 |
| --- | --- |
| 覆盖窗创建时不再设置 `WDA_EXCLUDEFROMCAPTURE`，默认 `WDA_NONE`；启动日志 `overlay capture affinity: WDA_NONE (NVIDIA Instant Replay compatible)` | ✅ host 构建日志 |
| 新增 `[framework] capture_exclude`（默认 false）；开启后仅在菜单可见期间临时设置 WDA，关闭菜单前清除 | ✅ 代码 + framework_test 配置往返 |
| 内置截图在用户开启 capture_exclude 时临时清 WDA 后 BitBlt，再恢复（默认路径无 WDA） | ✅ 代码走查 + host 全流程 fail=0；截图按钮路径未单独点击 |
| 设置页新增“从录屏/截图中隐藏菜单”开关与提示（说明会关闭 NVIDIA 即时重放） | ✅ 构建 + i18n_test |
| 实机：开启 NVIDIA 即时重放（Alt+Shift+F10）后菜单正常开关、即时重放保持开启；默认设置不出现受保护窗口 | ⏳ 待用户实机复核 |
