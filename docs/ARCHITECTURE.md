# 架构与实机铁律

> 摘自原 README《架构：为什么是 DirectComposition 独立覆盖窗》与《自测方式》章节，
> 内容保持原样；改动历史见 git。模组视角的接入文档见 [MOD_AUTHORS.md](MOD_AUTHORS.md)，
> 验证记录见 [VERIFIED.md](VERIFIED.md)。

## 架构：为什么是 DirectComposition 独立覆盖窗

PBZPhotoMode 的实机取证（其 PROGRESS.md"六连判死"）证明了两条常规路线在本作不可行：

1. **引擎内 UI**（IoStore pak / UMG / WBP / puerts）：定制引擎序列化器拒收、新包名进不了
   名字→包 ID 解析、Shipping 未注册 puerts 模块——全部死路；
2. **DX 交换链 Present 钩子 + ImGui**：与 FSR3 帧生成（amd_fidelityfx_framegeneration_dx12）
   + NVIDIA Streamline 的交换链包装冲突，触发设备移除 → 游戏 RHI fatal。

唯一剩余路线（PBZPhotoMode 终审结论）：**OS 合成器层的独立覆盖窗**。
本原型即此路线的最小实现：

- 顶层窗口 `WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST`，
  跟踪游戏 UnrealWindow 的位置/尺寸；
- `CreateSwapChainForComposition`（FLIP_SEQUENTIAL + PREMULTIPLIED alpha）+ 私有 D3D11
  设备 + ImGui 1.92.1，**完全不碰游戏的交换链与 D3D 对象**；
- d3d11/dxgi/dcomp 全部运行时 `LoadLibrary`（导入表只有系统基础 DLL），初始化推迟到游戏窗口
  出现之后（PBZPhotoMode 1.1.0 的加载期撞 RHI 教训）；
- 输入：低级键盘/鼠标钩子。菜单关闭只截呼出键；菜单打开吞全部键鼠喂给 ImGui
  （鼠标移动同样吞掉——游戏经 Raw Input/鼠标捕获响应镜头，与光标下的窗口无关，
  放行会导致游戏画面跟随鼠标；钩子把绝对位置直接喂给 overlay，菜单光标由 ImGui
  自绘；游戏自己 SendInput 的合成移动只吞不喂），Esc 或呼出键关闭；
  吞全的前提是游戏窗口在前台——Win（开始菜单）/Alt-Tab/点击其他窗口切走后钩子全部放行，
  桌面上系统光标与键盘照常（实机 2026-11-01：否则开始菜单光标冻死），呼出键与 Esc 仍生效，
  回到游戏后按事件增量重新基准轨迹；
  LL 钩子链"后装者先执行"——游戏输入栈/反作弊可能在模组加载后才装自己的低级钩子并
  先行吃掉移动（实机 2026-11-01 症状：双光标重合冻结、镜头仍跟随），因此菜单打开时
  本框架钩子会卸载重装插队到链首，关闭后保持链首直通；移动全部吞掉后 OS 光标不前进，
  每个事件的 pt=冻结位置+本事件增量（实机 raw≈hookMoves 证明本系统 Raw Input 不受
  LL 钩子阻断），故按"事件增量相对真实位置"自累积光标轨迹喂 ImGui（瞬移自归零，
  禁止每帧干预游戏的 ClipCursor/ShowCursor——实测会卡死游戏输入状态机）；系统光标
  悬停在覆盖窗上，其可见性归覆盖窗线程队列所有，打开时在渲染线程直接排到隐藏。
  另两条实机铁律：Raw Input 注册是进程级、每设备一条，RegisterRawInputDevices 会
  顶掉游戏同名设备的注册（本框架借此在菜单期间断掉相机增量——打开时改指向覆盖窗、
  关闭时按保存的原表原样恢复；**仅 OS 钩子路径**，engine 版按 contract 不碰 Raw Input）；RIDEV_REMOVE 是进程级摘除，会连带拆掉游戏自己的
  Raw Input 注册（相机失效直到重启，2026-11-01 实测），任何情况下不得在关闭路径调用；
  对游戏队列做每帧 ShowCursor/ClipCursor 干预同样会卡死其输入状态机，均已在终版移除。
  第三条实机铁律：游戏窗口重新激活会重注册 Raw Input、重设 ClipCursor，其输入栈还可能
  重装 LL 钩子插回链首——菜单打开期间焦点回归即触发重新抢占（钩子插队 + 解除裁剪 + 按
  当前注册表重新改指向），另以 4Hz 轮询注册归属兜底（Steam Input 这类会随时重注册）；
  重新改指向前必须先核对注册仍指向覆盖窗，否则会把本框架自己的注册存成恢复表，关闭后
  相机失效直到重启（0.3.3）。
  已注册的模组热键在菜单打开时保持生效（分发后吞键、不进菜单控件；未注册的按键——
  如 PhotoMode 的截图键——仍被吞，需模组侧经 RegistryAddHotkey 注册才会分发）；
- 光标显示/隐藏通过子类化游戏 WndProc 投递到窗口线程执行（ShowCursor 是线程相关的）；
- 截图两条路。① 直通（按两次，**可在游戏内"设置"页直接编辑**：点组合键重新捕获、× 删除、
  "添加组合键"追加——改完立即写回用户配置（`Documents\PBZ\PBZFM\PBZFM.ini`）并热更新到钩子，无需重启）：菜单打开且游戏在
  前台时，用户配置 `passthrough_keys`
  （默认 `Ctrl+P, Alt+F1`，按你工具的实际热键配置）列出的组合键不再被吞，而是打开一个
  "借用窗口"——键鼠整体放行，游戏镜头仍冻结（Raw Input 仍指向覆盖窗）、菜单仍在背后渲染。
  第一次按下开启借用（**画面无变化属正常**，框架同时合成完整组合键重放）；第二次真实按键
  直达工具——实测 PixPin/N卡 会过滤注入按键（LLKHF_INJECTED 被忽略，合成重放对它们无效，
  只放行末键又拿不到被吞掉的修饰键上下文），所以必须由用户再真实按一次；工具交回前台后
  借用自动关闭、输入隔离恢复，呼出键/Esc 在借用期间始终可关菜单。② 兜底：框架设置页自带
  "截取屏幕"按钮，BitBlt 合成后的桌面区域（游戏窗口范围，**含菜单界面本身**），PNG 存到
  ModRoot\Screenshots\；
- 0.8.3 的采集排除是**可选**的（`[framework] capture_exclude`，默认 false）：NVIDIA 驱动会枚举窗口并查询 `GetWindowDisplayAffinity`，任何非 `WDA_NONE` 的窗口都会让即时重放/ShadowPlay 自动暂停；因此覆盖窗默认不设置 `WDA_EXCLUDEFROMCAPTURE`，只在用户显式开启且菜单可见时临时设置。需要即时重放时保持关闭。
- 配置（0.7.6）：**只读模板 + 可写 Delta 实例**。
  - 模板 `<ModRoot>\PBZFM.default.ini` 随包分发，只提供默认值，升级即整体替换——
    新增键与调整过的默认值靠它传达到玩家；框架从不写它。
  - 实例 `Documents\PBZ\PBZFM\PBZFM.ini` 是唯一写入点，且**只保存与模板不同的键**
    （`[meta] format = 2` 头标记）。启动时先取模板值再用实例覆盖，因此没被改过的键
    自动跟随模板更新，改过的键永远优先；模板缺失/损坏时退回编译期默认值并记日志，
    此时实例存在则整份当作用户值。两文件都不存在时不写任何文件，直到玩家真的改了
    设置。0.7.5 写在模组目录的 `PBZFM.ini` 只在没有实例时被读一次，随后以 delta 写
    到 Documents（源文件只读不改）。
  - 读取后所有浮点先做 `isfinite` 清理再 clamp（`ui_scale` / `ui_opacity` /
    `font_size` / `panel_*` / `fov`），NaN/Inf 一律回落编译默认值。
  - 其余用户态仍在 `Documents\PBZ\PBZFM\`（`data\<store>.json` + `Screenshots\`，
    容错解析，菜单保存/关闭时原子写回；旧位置的 store 0.7.0 首次运行 copy-once 迁移）。
    模组目录被 Vortex 这类模组管理器部署监管——运行时写入会触发“文件在管理器外被修改”，
    管理器重部署还会还原文件清掉设置——所以模组目录只读，全部写入走用户态（Documents
    不可写时回落模组目录，与日志同一兜底策略；该兜底路径同时也是 0.7.5 旧实例名）。
    写入失败打 ERROR、不打印 saved、界面提示"保存失败"（关菜单时失败会暂存，下次打开
    菜单第一帧提示一次），本次运行内存内仍生效，不静默改写到别的路径。
  UI 状态持久化：拖拽后的面板 rect
  （`[ui] panel_*`，按游戏窗口客户区的**比例**存储——换分辨率/换屏不再跑出屏幕；
  0.7.0-rc 的绝对像素值 >2.0 会被识别并在下次保存时转写为比例）与上次分区/页签/
  设置页（`[session] last_*`）随配置保存，下次呼出
  首帧恢复（节点不存在则丢弃，选中路径沿途展开；模组目录从此不会被本框架改动）；
  多语言：languages/*.json（扁平 JSON，
  热切换，内嵌兜底，内置 zh-CN / en-US / ja-JP / ko-KR）；客户端模组的分区名/页签/
  设置项 label 以文本为 key 参与查表（查不到原样显示）；CJK 字体：按界面语言加载系统
  字体（中文/日文用微软雅黑，韩文 UI 优先 Malgun Gothic，ImGui 1.92 动态字体图集）；
  自定义字体（0.7.0）：设置页可选 `fonts\`（随包）或 `Documents\PBZ\PBZFM\fonts\`
  （用户自建）中的 .ttf/.otf 并调字号（14-26），`ReloadFonts()` 在帧间重建图集
  （`_wfopen` 读入 + `AddFontFromMemoryTTF`，模组路径可含非 ASCII）；互补 CJK 字体
  与 FontAwesome 图标字体（`fonts\fa-solid-900.ttf`，标题栏 ×/toast 对勾/捕获键盘
  图标）永久合并进图集、按需加载字形；
  界面主题：玄墨鎏金（src/theme，取自游戏 HUD 的配色语言——玄墨底、银色发丝线、
  鎏金高亮、朱砂点缀，窗体保持直角（银括角装饰需要），控件/弹窗 4px 轻圆角，
  标题栏金线/银括角/朱砂印章装饰，键位捕获态为朱砂；装饰经前景绘制列表绘制，
  规避 1.92 窗口列表的标题栏裁剪）。自绘控件（0.7.0，src/widgets）：布尔项为
  缓动药丸开关、数值项为带进度填充的自绘滑条（Ctrl+点击就地变输入框、键入值夹取到 mn/mx）、分组标题为
  朱砂印 + 鎏金文字 + 延伸细线——全部只读标准 ImGuiCol 槽位，JSON 主题照常换肤；
  反馈以右上角 toast 气泡替代行内闪字；呼出菜单有 0.12s 淡入。键位捕获（0.7.0）
  改为模态弹窗：捕获结果先展示并与呼出键/直通键/同配置键位查冲突，确认后才写入
  目标（apply 逻辑从 RenderFrame 移入 DrawMenu，本就在注册表锁内）。

## UI 缩放与 4K 自适应布局

`ui_scale` 不是单纯的字体大小开关，而是整张菜单的 DPI 缩放：

- `theme::ApplyUiScale()` 从不缩放的基准样式快照重建 ImGui style，同时缩放
  `FontScaleMain` 与 `WindowPadding` / `FramePadding` / `ItemSpacing` /
  `ScrollbarSize` 等全部间距；每帧都从基准快照重算，避免逐帧 `ScaleAllSizes()`
  造成累积取整误差；
- 面板初始尺寸与最小尺寸按 `ui_scale` 同比缩放；运行中拖动"界面缩放"滑条时按
  新旧比例缩放当前面板并夹在游戏窗口内，4K 下 1.8x 的字体因此有足够空间；
- 侧栏宽度不再写死 190px：`ComputeSidebarWidth()` 用当前字体逐项测量树节点
  （含层级缩进、折叠箭头和子页标签），取最大所需宽度并限制在面板的 60% 以内，
  语言切换、长模组名和 `ui_scale` 变化都不会裁掉子菜单文字；
- 所有固定像素宽度的控件（键位按钮、设置页按钮、底部按钮）都按当前字体比例
  计算；键位按钮还会按 `CalcTextSize` 自动加宽，空间不足时自动换行到标签下一行，
  避免 `[CAPSLOCK]`、`[0x01]` 这类文本被 150px 常量裁切。

回归截图：用 host 在 `ui_scale = 1.8` 加长英文分类名验证侧栏不被裁切；
默认 host 流程（`ui_scale = 1.0`）的导出 rect 与可点击区域保持不变。

## 诊断探针、输入熔断与语言标签（0.7.7）

- **探针默认关闭**：0.7.4 的"到底画了多少"诊断（每次打开两次全屏 staging 拷贝 + Map
  强制 GPU 同步 + 面板 1/9 像素扫描 + `draw#`/`probe`/`present#0` 日志）现在只在
  环境变量 `PBZFM_PROBE_RENDER=1` 时启用，行为与 0.7.4 一致；`PBZFM_PROBE_ALPHA`
  仍是 host 视觉回归专用的像素回读开关。普通玩家不再为诊断付固定帧成本；
- **staging 生命周期**：回读用的 staging 纹理是 `g_ov` 成员，随
  `ResetD3DObjects()`（设备重建/清理）与 `ResizeSwapchain()` 释放，并在尺寸/格式与
  当前背缓冲不一致时自动重建；`ID3D11DeviceContext::CopyResource` 本身返回 void，
  因此改为检查设备移除原因与 `Map` 结果，任一失败只记一条日志并跳过扫描，
  扫描边界取自 staging 的 `RowPitch` 与实际 `Width/Height`（不再用窗口尺寸）。
  `CleanupGraphics()` 之后不残留任何跨设备资源；
- **心跳熔断的单一写者**：`OverlayEmergencyInputRestore()` 在钩子线程执行，只置
  `g_menuOpen=false` 与 `rawRestoreRequest`；`rawState` / `rawList` 由渲染线程独占
  写入（打开、关闭、4Hz 重夺、以及消费该请求时的真正交还），避免在 LL 钩子里与
  渲染线程并发改 `std::vector`。代价是渲染线程若永久卡死，键鼠虽立刻恢复但 Raw
  Input 仍指向覆盖窗（镜头冻结）直到游戏重启——旧实现用这个极端场景换掉了堆损坏；
- **语言标签**：`language` 只接受 `KnownLanguages()`（`zh-CN`/`en-US`/`ja-JP`/`ko-KR`），
  其它值（含空串、`../x` 这类路径）一律按未知处理：回退 `en-US`，且**永远不会**被
  拼成磁盘路径；字体主字体按 `i18n->Current()`（实际生效语言）而不是 ini 原始值判断，
  `auto` + 韩文系统也能选到韩文字体。

## 自测方式（host）

自测方式：`host/pbzfm_host.exe` 注册一个名为 `UnrealWindow` 的窗口（框架寻找的目标类）、
`LoadLibrary(PBZFM.dll)`（与 UE4SS 加载方式一致），脚本化 SendInput：F8 → 移动 → 点击 →
逐帧截图到 `build/shots/`。点击目标由 DLL 导出的 `PBZFM_GetDemoButton` 实时查询。
加 `--synthetic` 则改走 DLL 导出的合成输入通道（PBZFM_TestInjectMove/Button/ToggleMenu/
TestDispatchHotkey）：不经 OS 输入流，可在有人正在使用桌面时确定性回归。真实注入路径
依赖无人干扰的输入桌面——UAC/锁屏等安全桌面激活期间 LL 钩子收不到任何输入，属系统行为。
以上测试导出（`PBZFM_GetDemoButton` / `PBZFM_Test*`）只在 `-DPBZFM_TEST_HOOKS=ON` 的构建中
存在，正式包默认不导出（M8）；host 回归另含 M1 原子写与 M10 PNG alpha 断言。
非 synthetic 模式在收尾处追加直通场景（timer 15-18）：F8 开菜单 → 经
`PBZFM_TestSetPassthrough` 配置测试组合键 Ctrl+Alt+F9（刻意避开真实工具的热键）→
SendInput 和弦 → `PBZFM_TestPassthroughActive` 断言借用窗口开启 → 等宽限期 + 移动鼠标
断言隔离自动恢复；失败置退出码 1。
synthetic 模式另有 0.7.7 的 H-A 回归（timer 15 打开 → 23 把窗口改成 1024x600 →
24/25 关闭再打开 → 26 关闭）：配合 `PBZFM_PROBE_RENDER=1`，重开后的 `probe scan`
必须报告新尺寸且没有 `CopyResource`/设备相关失败行。
