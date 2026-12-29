# 倒计时助手设计说明

日期：2026-12-29
目录：`D:\Workspace\countdown-timer`
包名：`countdown_timer`

## 目标

用 Blood 语言实现一个 Windows 原生桌面程序：配置倒计时；倒计时归零后执行“关机”或“关闭指定可见窗口进程”；在“关闭进程”模式下可同时勾选“锁屏”，并选择关闭进程与锁屏的执行先后顺序。锁屏选项只在“关闭进程”模式下出现，关机模式不执行锁屏。

当前目录 `D:\Workspace\rsbot` 保持不变。

## 技术方案

- 界面：Blood 0.0.23 + 官方 `ui` / `ui.app` 原生 GPU 窗口，中文深色界面。
- 系统操作：`src/sys_win.c` 提供最小 Win32 FFI 桥接；Blood 通过 `extern service NativeSys` 调用。
  - `ct_list_windows`：`EnumWindows` 枚举可见、有标题、未 cloaked 的顶层窗口，排除本进程与桌面外壳窗口，按 PID 去重，输出 UTF-8 的 `pid\tname\ttitle\n` 行。
  - `ct_close_process_tree`：用 Toolhelp 快照建立父子关系，先子后父结束所选 PID 进程树。
  - `ct_lock_workstation`：`LockWorkStation`。
  - `ct_shutdown`：启用 `SE_SHUTDOWN_NAME` 后调用 `ExitWindowsEx(EWX_POWEROFF | EWX_FORCEIFHUNG, ...)`。
  - 返回 0 表示成功，否则为 Win32 错误码。
- 构建：本机 Clang 17 不支持 `ui` 包要求的 `-std=c23`；提供 `tools/blood-cc.c` 兼容包装器（将 `-std=c23` 替换为 `-std=c2x`）与 `build.ps1`，编译包装器、设置 `BLOOD_CC`、执行 `blood build`，产物为 `countdown-timer.exe`。

## 界面

单窗口，逻辑尺寸 760×700，深色卡片式布局。

1. 顶部：标题“倒计时助手”与简短说明。
2. 左侧“倒计时”卡片：
   - 标题与状态文字（待机 / 运行中 / 已暂停 / 已完成）。
   - 大号 `HH:MM:SS` 剩余时间与进度条。
   - 时、分、秒三个输入框，默认 00:10:00，上限 99:59:59。
   - 按钮：待机/已完成时显示“开始倒计时 / 重新开始”；运行中显示“暂停 / 取消”；暂停时显示“继续 / 取消”。
3. 右侧“结束动作”卡片：
   - 分段选择“关机 / 关闭进程”。
   - “关闭进程”模式：可滚动的可见窗口进程列表（进程名、PID、窗口标题，单选高亮），右上“鼠标选窗口”和“刷新”按钮；无进程时显示空状态提示。点击“鼠标选窗口”进入全屏选窗覆盖层：程序暂时隐藏，悬停窗口显示蓝框和标题提示，左键选定、右键或 Esc 取消，之后恢复窗口并在列表中选中对应进程。
   - “关机”模式：显示不可撤销提示。
   - （仅“关闭进程”模式）“同时锁屏”复选框；勾选后显示“执行顺序”分段选择：“先动作，再锁屏” / “先锁屏，再动作”。“关机”模式下不显示这两项。
4. 底部状态条：显示就绪、运行中、已暂停、校验错误、执行结果与错误信息；最底部显示简短提示。

## 状态与逻辑

- 阶段：`Idle`、`Running { deadline_ns, total_ns, gen }`、`Paused { remaining_ns, total_ns, gen }`、`Finished`。
- 使用 `std.perf.now_ns()` 的绝对截止时间计算剩余时间；每 100ms 通过 `cmds.after` 发送带代次 `gen` 的 `Tick`，暂停/继续/取消递增 `gen` 以丢弃过期 tick。
- 运行与暂停期间锁定所有配置与刷新；待机或已完成时可编辑。
- 开始前校验：时 0–99、分 0–59、秒 0–59，总时长 > 0；关闭进程模式必须已选目标。
- 归零后恰好执行一次：关机模式仅执行关机；关闭进程模式按配置顺序执行关闭进程与可选锁屏，两步都会尝试并收集各自结果；任一步失败则在状态条显示错误码/消息。
- 刷新进程列表时保留仍存在的已选 PID，否则清空选择。

## 文件结构

- `package.blood` / `package.lock`：Blood 包与 FFI 声明。
- `src/main.blood`：入口，提供 `ui.WindowHost` 与 `NativeSys`，组织内联回调。
- `src/logic.blood`：纯逻辑（时长校验、格式化、进度、进程列表解析、动作计划与结果文案）。
- `src/model.blood`：状态、消息、阶段、配置等数据类型。
- `src/app.blood`：`draw` 与 `handle`（含计时器与执行动作）。
- `src/sys.blood`：`NativeSys` 外部服务声明与进程列表加载辅助。
- `src/sys_win.c`：Win32 FFI 实现。
- `src/logic_tests.blood`：纯逻辑单元测试。
- `tools/blood-cc.c`、`build.ps1`：本地 Clang 17 兼容构建脚本。
- `README.md`：功能、构建、运行与已知限制。

## 验证

- `blood check`、`blood lint`、`blood test` 全部通过。
- `build.ps1` 生成可运行 exe。
- 启动程序并截图检查中文界面、布局、进程列表与各模式切换。
- 打开记事本作为目标，真实测试“关闭进程”路径结束目标进程树（不测试真实关机/锁屏副作用，避免影响系统）。

## 非目标

- 不持久化上次配置；不提供系统托盘/后台常驻；不做多语言；不处理非 Windows 平台。
