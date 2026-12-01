# 滑条「Ctrl+点击键入数值」可行性核查与实现方案

> 结论先行：**可行，且下层管线已经全通**；真正的问题不在「能不能做」，而在
> 现在工作区里那一版实现（src/widgets.cpp）**必崩**（空指针解引用），
> 且提交语义/焦点/i18n/flags 与 stock 语义有偏差。
> 建议按方案 A（stock 同款原地临时输入框）重做，方案 B 只作 P0 一行止血。

## 1. 为什么「原生 Ctrl+点击」在本框架里不会自动生效

| 层 | 事实 | 位置 |
|---|---|---|
| Dear ImGui | SliderXXX 原生支持 CTRL+Click 转输入框，**默认不夹取**越界值 | third_party/imgui/imgui.h:681、1891-1896；imgui_widgets.cpp:2698-2736（Slider） / 3301-3322（Drag） |
| 本框架 | 滑条是**自绘**的：`InvisibleButton` + DrawList，**没有调用** ImGui::SliderScalar | src/widgets.cpp:73-216（`SliderScalarImpl`）、276-291（三个包装） |
| 结论 | 原生行为不会自动继承，必须在自绘实现里自己接；但库存内部 API 可复用 | third_party/imgui/imgui_internal.h:3597-3599（`TempInputText` / `TempInputScalar` / `TempInputIsActive`），且 widgets.cpp:7 已经 include 了 imgui_internal.h |

## 2. 现状：工作区里已经有一版实现（未提交）

- src/widgets.cpp:34-40 —— 单例 `s_edit`（id/isFloat/f/i）
- src/widgets.cpp:113-120 —— `hovered && IsMouseClicked(Left) && io.KeyCtrl` → `OpenPopup("##edit")`
- src/widgets.cpp:187-211 —— 弹窗里 `InputFloat/InputInt` + OK/Cancel，apply 时 `std::clamp` 后写回
- src/widgets.h:36-51、sdk/pbzfm.h:234-242、docs/ARCHITECTURE.md:99、docs/MOD_AUTHORS.md:193、docs/VERIFIED.md:112/133 都已登记
- 覆盖范围：框架自身设置页（menu.cpp:423 font_size / 641 ui_scale / 643 ui_opacity）、schema 表单（schema.cpp:357-374 SCH_INT/SCH_FLOAT）、mod API（api.cpp:399-415 → `PBZFM_SliderFloat/Int/SliderFloatEx`）

也就是说：**mod 侧零改动即可获得该交互**，只要框架这一处做对。

## 3. 下层管线核查（三项全通，不需要新做输入管线）

1. **Ctrl 状态**：input.cpp:356-359 把 VK_CONTROL/VK_LCONTROL/VK_RCONTROL 映射成 `ImGuiMod_Ctrl` 并作为 Key 事件下发（overlay.cpp:1001 `io.AddKeyEvent`），与 imgui_impl_win32 同构 → `io.KeyCtrl` 可靠。
2. **字符通道**：低级钩子先吃掉按键，框架自己用 `ToUnicodeEx` 还原字符（input.cpp:518-534、783-801），转成 `InputEvent::Char`，由 overlay.cpp:1019-1024 `io.AddInputCharacterUTF16` 交给 ImGui。数字、小数点、负号的都能到（`>= 0x20` 过滤，input.cpp:798）。Enter/Backspace 走 Key 事件（input.cpp:763-771）。
3. **弹窗/浮层**：Combo 已在用同一套 `OpenPopup/BeginPopup`（widgets.cpp:341-344 起）。所以弹窗能画在覆盖窗上。

**一个必须知道的约束**：input.cpp:785 `if (mods & 0x1u) return 0; // Ctrl+key is shortcut semantics, never text`
—— 按住 Ctrl 时**不产生字符**。所以交互必须是「Ctrl+点击 → 松开 Ctrl → 打字 → 回车」。
如果用户一直按着 Ctrl 打字，输入框会一个字符都收不到。这一点要写进提示文案。

## 4. 现在这版的缺陷（按严重度）

### P0 空指针解引用（必崩，先修）
```cpp
// src/widgets.cpp:114-120
if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::GetIO().KeyCtrl) {
    s_edit.id = id;
    s_edit.isFloat = isFloat;
    s_edit.f = *fv;        // SliderInt 时 fv == nullptr
    s_edit.i = *iv;        // SliderFloat 时 iv == nullptr  ← 读地址 0
    ImGui::OpenPopup("##edit");
}
```
两个包装各自只传一个有效指针：widgets.cpp:279 `(…, v, nullptr, …)`、284 `(nullptr, v, …)`。
两个解引用都是无条件的 → 每次 Ctrl+点击都是一次对地址 0 的读取 → 访问违例；
DLL 在游戏进程内，等于游戏崩溃。**静态结论；上机前请用 host 冒烟确认一次。**
（docs/VERIFIED.md:112 的「已验证」与此不符，应降级为待复核。）

### P1 焦点与取消
- 没有 `SetKeyboardFocusHere()`：弹窗出现后 `InputFloat` 不是活动项，用户得先点一下输入框才能打字（stock 是点击即进入编辑）。
- `Cancel` 分支只把 `apply` 置 false，**没有 CloseCurrentPopup()**（widgets.cpp:197-206）→ 点 Cancel 弹窗不关。
- 没有 Esc 取消。

### P2 提交语义丢失
弹窗路径不经过 `MarkItemEdited`（widgets.cpp:145-149 的注释说明了原因：轨道不是活动项，会踩调试断言），
而调用方靠 `IsItemDeactivatedAfterEdit()` 触发变更通知（schema.cpp:363/372 `cfg.FireChange`）。
结果：键入改值会写进配置（`cfg.dirty`）但 **on_change 回调不触发**。文档也承认了这点（MOD_AUTHORS.md:193 / VERIFIED.md:133）。
另外 `IsItemActive()` 在弹窗期间为 false（menu.cpp:430 字号延迟重建、642 `ui.scaleEditing` 的实时缩放预览语义会变）。

### P3 i18n 与文案
`OK` / `Cancel` 是硬编码英文，四语言框架里未走 `i18n.T`。
新增 key 要同时改 src/i18n.cpp 内嵌表与 assets/languages/*.json——
tests/i18n_test.cpp:128-220 会断言「内嵌表 == 随包语言包」键集合完全一致（缺键/多键/空值都失败）。

### P4 flags 被忽略
widgets.cpp:70-71 / widgets.h:44-46 / sdk/pbzfm.h:94-97 都写着「其余位接受并忽略」。
但 stock 恰恰用这两位控制本特性：`ImGuiSliderFlags_NoInput`（关闭键入）、
`ImGuiSliderFlags_ClampOnInput/AlwaysClamp`（键入是否夹取）。

### P5 「自由输入」的边界要显式决定
现实现无条件 `std::clamp(s_edit.f, mn, mx)`（widgets.cpp:201-202），stock 默认不夹。
若真要放开越界：schema.cpp:171-181 的夹取函数在 Load 与运行时 setter 都用，
越界值写盘后**重启会被静默夹回**；ui_scale/font_size 这类越界会直接撑坏面板。
建议：默认夹取（安全），把「自由输入」理解为「精确键入试图」而不是「突破量程」。

### P6 手柄
手柄虚拟光标没有 Ctrl 键，且手柄路径已按用户要求搁置（README.md:77，src/gamepad.cpp 未编译）。本次不做。

## 5. 方案 A（推荐）：stock 同款原地临时输入框

复用 imgui_internal.h 的 `TempInputIsActive` / `TempInputScalar`，在**轨道矩形原位**接管编辑，
不再开弹窗。骨架（插在 widgets.cpp 的 `InvisibleButton` 之后、拖动/绘制之前）：

```cpp
const bool temp_allowed = (flags & ImGuiSliderFlags_NoInput) == 0;
bool temp_active = temp_allowed && ImGui::TempInputIsActive(id);
if (!temp_active) {
    const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool make_active = clicked || ImGui::GetCurrentContext()->NavActivateId == id;
    if (make_active && temp_allowed && clicked && ImGui::GetIO().KeyCtrl)
        temp_active = true;
}
if (temp_active) {
    // 夹取策略：默认夹（游戏安全）；想跟随 stock 语义就按 flags 的 ClampOnInput 位决定
    const bool clamp_on_input = true;                     // 或 (flags & ImGuiSliderFlags_AlwaysClamp) != 0
    ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (isFloat)
        return ImGui::TempInputScalar(ImRect(a, b), id, label, ImGuiDataType_Float,
                                      fv, fmt ? fmt : "%.3f",
                                      clamp_on_input ? &mn : NULL, clamp_on_input ? &mx : NULL);
    const char* ifmt = "%d";
    return ImGui::TempInputScalar(ImRect(a, b), id, label, ImGuiDataType_S32,
                                  iv, ifmt, clamp_on_input ? &mn : NULL, clamp_on_input ? &mx : NULL);
}
```

要点：
1. `id` 必须与 `InvisibleButton("##track")` 同一个（现在就是这样：widgets.cpp:105-106）。
2. **必须 early-return**：否则 `active && !KeyCtrl` 的拖动分支会同时按鼠标 X 改值。
3. `TempInputText` 用 `ImGuiInputTextFlags_MergedItem` 内部跳过 ItemAdd，不要再自己 ItemAdd。
4. 值改变时 InputText 自己 `MarkItemEdited` → 调用方 `IsItemDeactivatedAfterEdit()` 恢复正常，P2 消失。
5. 焦点、Enter/Esc/Tab/点击外部、光标变 I 形都由内部实现负责，P1 消失；不再有 P0。
6. 想支持 Tab 键导航到滑条：可选 `g.LastItemData.ItemFlags |= ImGuiItemFlags_Inputable;`（文件已 include imgui_internal.h）。
7. `NoInput` / `ClampOnInput` 顺带实现（P4）；sdk/pbzfm.h 增加对应 `PBZFM_SLIDER_NO_INPUT` 等宏并补文档。

## 6. 方案 B（止血，半天内可上）

保留弹窗，最小修复：
1. `if (isFloat) s_edit.f = *fv; else s_edit.i = *iv;`（P0，一行）
2. `if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();`
3. Cancel/Esc 都 `CloseCurrentPopup()`
4. OK/Cancel 走 i18n（新增 2 个 key × 4 语言 + 内嵌表）
5. 提交后由 widgets 返回额外标志（或调用方补一次 change 通知）以恢复 P2

代价：交互与 stock 不一致（先弹窗、多点一次、IsItemActive 语义不同），属于长期技术债。

## 7. 可发现性（两方案都要做）

- 悬停轨道且 Ctrl 按住时给一点提示（tooltip / 光标变化），文案要带「松开 Ctrl 再输入」。
- 新增 i18n key：`slider_edit_hint`、`ok`、`cancel`（注意 i18n_test 的键集合断言）。
- 底栏提示（i18n.cpp 的 `footer_hints`，现为「Esc 关闭 · Ctrl+S 保存」）可加一句。

## 8. 验收清单

| 项 | 手段 |
|---|---|
| Ctrl+点击进入编辑、可键入、回车提交、Esc 取消、点外部取消 | host 回归（需新增按键注入钩子，见下） |
| 键入值正确落盘且 on_change 触发 | host：设 FOV/ui_scale → 键入 → 断言读回值 + change 回调计数 |
| 拖动与键入互不干扰（键入期间鼠标移动不改值） | host：Ctrl+点击后移动鼠标再断言值不变 |
| 四语言键集合一致 | `ctest`（tests/i18n_test.cpp:128-220） |
| 越界策略 | 键入 mn-10 → 断言是否夹取，与选定策略一致 |
| 实机复核 | Ctrl+点击/松开 Ctrl 打字/输入法状态下/4K 缩放；更新 docs/VERIFIED.md:112 |

**测试基建缺口**：现有 test hooks 只有鼠标注入（src/pbzfm.cpp:431-439 `PBZFM_TestInjectMove/InjectButton`；host/main.cpp:172-194 `SendClickAt`），
没有键注入。建议在 `PBZFM_TEST_HOOKS` 下新增 `PBZFM_TestInjectKey(unsigned vk, bool down)`，
host 侧用「Ctrl down → 点轨道 → Ctrl up → 键数字 → Enter」驱动一次完整回归。

## 9. 需要拍板的两个决策

1. **夹取**：键入越界 → 夹到 mn/mx（推荐，游戏安全；同时避免 schema.cpp:171-181 重启回夹的坑）
   还是跟随 stock 允许越界（需同步放宽 schema 夹取，风险大）？
2. **形态**：原地编辑（方案 A，推荐）还是修好现有弹窗（方案 B）？

---

## 10. 落地记录（2026-11-12）

用户拍板：**方案 A + 键入值夹取到 mn/mx**。已改：

- `src/widgets.cpp`：删掉 `SliderEdit`/弹窗实现，改为 stock 同款的 `TempInputIsActive` + `TempInputScalar`
  （label 传 `"##track"` 复用 InvisibleButton 的 id，PushID 作用域内 id 一致）；拖动/键盘分支前 early-return；
  `ImGuiItemFlags_Inputable` + `NavActivateId`/`PreferInput` 让 Tab 也能进输入态；
  `ImGuiSliderFlags_NoInput` 关闭输入框；夹取恒开。P0（空指针）/P1（焦点、Cancel 不关）/P2（提交语义）随之消失。
- `src/widgets.h`、`sdk/pbzfm.h`：文档同步，新增 `PBZFM_SLIDER_NO_INPUT`（0x80）。
- `docs/MOD_AUTHORS.md`、`docs/ARCHITECTURE.md`、`docs/VERIFIED.md`：描述与台账同步（未跑的复核仍标待办）。

**验证（2026-11-12）**：`tests/framework_test.cpp` 新增 `slider Ctrl+click input`（device-free：裸 ImGui 上下文 + ImGuiIO 事件驱动），
覆盖 Ctrl+点击不改值 / 键入 120 精确落值 / 999 夹取到 mx / 回车提交标记（`IsItemDeactivatedAfterEdit`）/ Esc 还原激活值 /
普通点击仍拖动 / `NoInput` 关闭输入框 / 编辑期间下方行不位移。`ctest` 2/2 全绿。

实现时踩到两个必须记录的坑（均已写进 src/widgets.cpp 的注释）：

1. **`InvisibleButton` 会在松手帧杀掉输入框**：文本域与轨道共用同一个 item id，`ButtonBehavior` 在鼠标松开时
   `ClearActiveID()`，编辑器开出一帧就死（实测 `ActiveId=0` 而 `TempInputId==id`）。因此进入编辑态后该帧
   **只用 `ItemAdd` 提交 item**（`ItemAdd` 负责 `KeepAliveID`，见 imgui.cpp:5405-5411），不再调 `InvisibleButton`。
2. **行高的 `ItemSize` 只能有一次**：`TempInputText` 走 `ImGuiInputTextFlags_MergedItem`，但 `InputTextEx` 仍会
   `ItemSize`（imgui_widgets.cpp:4587）。若轨道自己也 `ItemSize`，编辑期间行高翻倍、下方所有行下移
   （stock 滑条有此现象，本实现规避）。

待办：实机复核（Ctrl+点击 → 松开 Ctrl 输入 → 回车；输入法开启时；4K 缩放）；若要 host 端到端回归，按 §8 补 `PBZFM_TestInjectKey`。

