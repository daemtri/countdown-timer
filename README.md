# 倒计时助手 · Countdown Timer

<p align="center">
  <img src="assets/app-icon.png" width="128" alt="倒计时助手图标">
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-2F6FED.svg" alt="MIT License"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0B0F17.svg" alt="Platform: Windows 10/11 x64">
  <img src="https://img.shields.io/badge/language-Blood%200.0.23-4C8DFF.svg" alt="Language: Blood">
  <img src="https://img.shields.io/badge/UI-native%20GPU-121824.svg" alt="Native GPU UI">
</p>

<p align="center">使用 <a href="https://blood-lang.org">Blood</a> 语言与原生 GPU 界面实现的 Windows 桌面倒计时工具：<br>时间一到，关机、关闭指定的可见窗口进程，或者锁屏。</p>

![倒计时助手界面预览](docs/screenshot.png)

## 功能特性

- **灵活倒计时**：支持时 / 分 / 秒输入（默认 00:10:00，上限 99:59:59）、暂停 / 继续 / 取消、实时进度条和输入校验；运行与暂停期间自动锁定配置，避免误改。
- **到点关机**：归零后请求关闭计算机并切断电源，界面明确提示未保存工作的风险。
- **到点关闭指定进程**：
  - 自动列出当前所有拥有可见窗口的进程（进程名、窗口标题、PID），支持滚动、点选与刷新。
  - 支持 **鼠标选窗口**：点击“鼠标选窗口”进入全屏选窗模式，悬停高亮目标窗口，左键选定、右键或 Esc 取消，无需在列表中翻找。
  - 结束时先结束所选进程的子进程，再结束目标进程；支持关闭浏览器、编辑器以及任意有窗口的程序。
- **关闭进程专属锁屏与顺序**：“同时锁屏”只在“关闭进程”模式下出现；勾选后可选择“先关进程，再锁屏”或“先锁屏，再关进程”。关机模式不显示锁屏选项。
- **原生体验**：基于 Blood `ui` / `ui.app` 的 GPU 原生窗口，无 Electron / WebView；自定义沙漏图标已嵌入 exe；单个可执行文件即可运行。
- **清晰反馈**：底部状态条实时显示就绪、倒计时中、已暂停、校验错误、执行成功或失败（附带 Win32 错误码）。

## 快速开始

仓库不提交构建产物，请先按下方[构建](#构建)步骤生成 `countdown-timer.exe`，然后双击或运行：

```powershell
.\countdown-timer.exe
```

> **安全提示**：倒计时归零后不会再次弹窗确认，“关机”和“关闭进程”均不可撤销。开始前请确认配置并保存工作；倒计时归零前可随时点击“取消”。

## 使用说明

1. **设置倒计时**
   - 在左侧“小时 / 分钟 / 秒”输入框填写时长（留空按 0 计算），点击“开始倒计时”。
   - 计时中可“暂停 / 继续 / 取消”；完成一次后，修改任意配置会自动回到待机状态，“重新开始”使用当前配置再次计时。
2. **选择结束动作**
   - **关机**：显示不可撤销提示，归零后请求关机。
   - **关闭进程**：列表展示当前可见窗口进程；点击行即可选中，超过 3 项时可用鼠标滚轮滚动，点击“刷新”重新扫描。
   - **鼠标选窗口**：本程序会暂时隐藏并进入全屏选窗模式；移动鼠标时目标窗口显示蓝色边框，顶部提示条显示窗口标题。左键点击确认，右键或 Esc 取消。选择后程序自动恢复，并在列表中选中对应进程。只能选中鼠标位置最上层、实际可见的窗口；被完全遮挡的窗口请从列表中选择，或移开遮挡物后再选。
   - 本程序自身与桌面外壳窗口（任务栏、桌面等）不会出现在列表中。
3. **锁屏与顺序（仅关闭进程模式）**
   - 只有选择“关闭进程”时才会显示“同时锁屏”复选框；勾选后出现“执行顺序”选项。
   - 归零后按所选顺序依次尝试执行关闭进程与锁屏；任一步失败会在状态条给出结果与错误码。“关机”模式没有锁屏选项。
4. **校验提示**
   - 时长非法（非数字、超出 0–99 时 / 0–59 分秒、总时长为 0）或“关闭进程”模式未选择目标时，状态条会说明原因，不会开始计时。

## 构建

### 环境要求

- Windows 10 / 11 x64
- [Blood](https://blood-lang.org) `0.0.23`（`blood` 在 `PATH` 中）
- LLVM / Clang（`clang` 在 `PATH` 中）
- Windows SDK / MSVC 运行库

### 一键构建

```powershell
git clone https://github.com/daemtri/countdown-timer.git
cd countdown-timer
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

`build.ps1` 会：

1. 编译 `tools/blood-cc.c` 为兼容包装器，把 `ui` 包请求的 `-std=c23` 改写为 `-std=c2x`（兼容只识别 `c2x` 的 Clang 17；Clang 18+ 同样可用）。
2. 设置 `BLOOD_CC` 并执行 `blood build` 生成 `countdown_timer.exe`。
3. 编译并运行 `tools/embed_icon.c`，把 `assets/app.ico`（16 / 24 / 32 / 48 / 64 / 128 / 256 多尺寸图标）写入 exe；程序运行时也会把该图标应用到窗口标题栏和任务栏。
4. 复制生成 `countdown-timer.exe` 到项目根目录。

如需同时运行检查与单元测试：

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Check -Test
```

### 使用 Blood 原生命令

如果本机 Clang 已支持 `-std=c23`（Clang 18+），也可直接使用 Blood 命令（图标嵌入仍由 `build.ps1` 完成）：

```powershell
blood check
blood lint
blood test
blood build
```

## 项目结构

```text
package.blood             Blood 包声明、ui/ui.app 依赖与 FFI 链接配置
package.lock              依赖锁定文件
src/main.blood            程序入口，提供 ui.WindowHost + NativeSys
src/model.blood           状态、消息、阶段与配置类型
src/logic.blood           纯逻辑：时长校验、格式化、计时阶段、进程解析、执行计划、结果文案
src/app.blood             界面绘制（draw）与事件 / 计时 / 执行逻辑（handle）
src/sys.blood             NativeSys 外部服务声明、进程加载与执行计划调度
src/sys_win.c             Win32 FFI 实现（枚举窗口、全屏鼠标选窗、结束进程树、锁屏、关机、窗口图标）
src/logic_tests.blood     纯逻辑单元测试（校验、格式化、进度、解析、计划、文案、截断）
src/timer_tests.blood     计时阶段与过期 tick 丢弃测试
assets/app-icon.png       应用图标母版（1024×1024，透明背景）
assets/app.ico            Windows 多尺寸图标（嵌入 exe）
docs/screenshot.png       README 界面截图
docs/superpowers/         设计说明与实现计划
tools/blood-cc.c          Clang 17 兼容包装器源码
tools/embed_icon.c        PE 图标资源写入工具
build.ps1                 构建 / 检查 / 测试脚本
```

## 实现细节

- **计时**：倒计时基于系统单调时钟的绝对截止时间，每 100ms 刷新；暂停、继续、取消都会递增代次，丢弃过期 tick，确保动作只执行一次。
- **动作计划**：纯函数 `plan_steps` / `action_summary` / `execution_notice` 统一决定执行内容、顺序与提示文案；关机模式忽略锁屏，关闭进程模式按配置顺序执行。
- **进程枚举**：`EnumWindows` 枚举可见、有标题、未 cloaked 的顶层窗口，按 PID 去重；包含最小化窗口、拥有 owner 的窗口，以及位于主屏左侧 / 上方副屏的窗口；排除本进程与桌面外壳窗口。
- **鼠标选窗口**：Win32 桥接创建一个全屏顶层覆盖层（轻微压暗屏幕、悬停蓝框、顶部目标标题提示），左键确认并返回 PID 与标题，右键或 Esc 取消；选窗为模态操作，期间不进行倒计时。
- **关闭进程**：使用 Toolhelp 快照构建进程树，先结束子进程，再结束目标进程。
- **关机**：先为当前进程启用 `SE_SHUTDOWN_NAME` 特权，再调用 `ExitWindowsEx(EWX_POWEROFF | EWX_FORCEIFHUNG, ...)`。
- **锁屏**：仅在“关闭进程”模式勾选时调用 `LockWorkStation()`。
- **权限**：若目标进程以管理员权限运行而本程序不是管理员，关闭会返回错误码 5（拒绝访问），请以相同权限运行；若系统策略禁止关机或当前账户无权限，状态条会显示对应错误码（如 1314 / 1300）。

## 开发与验证

项目包含 23 个纯逻辑单元测试，覆盖时长校验、格式化、计时阶段与过期 tick 丢弃、进程列表解析、目标选择刷新、执行计划与顺序、结果文案、标题截断与编辑状态恢复等。

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Check -Test
# ok: check
# ok: 0 lint findings
# ok: listed=0 picked=23 executed=23 passed=23 failed=0 skipped=0 refused=0
```

此外，关闭进程与鼠标选窗路径已用带子进程的测试窗口做过端到端验证（父子进程均被结束，取消选窗不改变目标）；关机与锁屏副作用未在自动验证中真实触发，以避免影响开发机器。

## 已知限制

- 仅支持 Windows x64，不处理非 Windows 平台。
- 不保存上次配置；关闭本程序会取消正在进行的倒计时。
- “关闭进程”为强制结束进程树，不会给目标程序保存提示（浏览器通常会在下次启动恢复会话）。
- 仅列出拥有可见顶层窗口的进程；后台无窗口进程和无标题窗口不会显示。鼠标选窗口只能选中鼠标位置最上层、实际可见的窗口。
- 进程列表只在启动、点击“刷新”、切换到“关闭进程”时列表为空、或执行关闭动作后更新，不会自动监视进程变化。
- 关闭进程 / 关机后不会自动重试；若目标进程在倒计时期间退出，关闭动作按已不在运行处理。

## 开源协议

本项目基于 [MIT License](LICENSE) 开源，Copyright (c) 2026 daemtri。
