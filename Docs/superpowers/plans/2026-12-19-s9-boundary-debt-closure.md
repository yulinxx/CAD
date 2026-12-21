# 后续任务：客户侧 S9 边界债务收口（3 条）

- 日期：2026-12-19
- 状态：✅ 已实施并验证（2026-12-20；执行结果见 `2026-12-19-s9-boundary-debt-closure-plan.md`）
- 关联：`Tools/ui_boundary_allowlist.txt`；`Docs/01-当前架构/UiShell框架迁移-M7-M10设计.md` §4.2；
  设计文档 `Docs/superpowers/specs/2026-12-19-s9-boundary-debt-closure-design.md`

## 1. 现状（2026-12-19 审计确认）

客户层仅剩 3 条已登记债务（`UiBoundaryCheck` 输出中其余已登记违规均在共享层）：

| 文件 | 规则 | 说明 |
|---|---|---|
| `UiShell/customers/April/CustomerModule.cpp` | `drop_event_filter` | 拖放导入暂以应用级事件过滤器兜底 |
| `UiShell/customers/AprilX/ports/CadCommandPort.cpp` | `direct_dialog` | 导入路径无 filePath 时直连 `QFileDialog`（与 April `OperationCommandSink` 同源实现） |
| `UiShell/customers/AprilX/ports/CadCommandPort.cpp` | `active_window` | 对话框父窗口取 `QApplication::activeWindow()`，应由 shell 传入 |

## 2. 收口方向

- 对话框改接 UiShell 对话框/文件端口（shell 对话框注册表），父窗口由宿主注入，不再直连 `QFileDialog`。
- 拖放改走 shell 的事件/端口路径，撤掉客户模块级的 `installAppEventFilter` 兜底。
- 参考 `UiCad/src/Composition/` 中同源实现的收口方式（该处同名债务登记为 S9）。

## 3. 验收标准

- 从 `Tools/ui_boundary_allowlist.txt` 删除这 3 行后，`python3 Tools/check_ui_boundaries.py --strict` 仍 OK（`--strict` 会对 stale 条目失败，因此删条目本身就是验收的一部分）。
- April / AprilX ctest 全绿；UiE2E 导入冒烟不受影响。
