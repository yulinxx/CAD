# AprilX 文件持久化设计（草案）

- 日期：2026-12-22
- 状态：设计草案（待实施会话）
- 范围：`UiShell/customers/AprilX`（命令 sink、DocumentManager/Session、CustomerModule 接线）、`UiShell/dialogs`（保存对话框）

## 意图与原因

AprilX 目前明确拒绝持久化命令（`file.new/open/save/save_as/open_recent`），
`DocumentSession` 已有 `filePath` 字段但没有任何读写路径。用户新建/编辑的文档无法保存或重新打开。
`UiCad::IMultiDocumentHost` 已提供 `importFile(documentId, path, error)` 与
`exportFile(documentId, {filePath, format}, completion)`，逐文档导入/导出已被测试覆盖，
缺的是命令层编排与对话框。

## 目标

1. `file.open`：文件对话框 → 按扩展名维度建新文档（2D/3D）→ 导入 → 记录 `filePath` → 标题显示文件名。
2. `file.save`：有 `filePath` 时直接导出；无路径时转 `file.save_as`。
3. `file.save_as`：保存对话框（新 dialog id）→ 导出 → 更新 `filePath`。
4. `file.open_recent`：最近文件列表 → 同 `file.open`。
5. 保存成功后清 dirty；失败保留 dirty 并给出状态消息。

## 非目标

- 崩溃恢复/自动保存（Existing RecoveryController 属 April 侧，另行评估）。
- 按工作台做格式过滤的完整矩阵（先用扩展名映射）。
- 3D 专用保存格式的完整往返（先按现有导出器支持的格式）。

## 约束

- `AprilXCommandSink` 目前只有 `DocumentManager*` 与 `IShellRuntime*`，**没有** `CadUi::Services`；
  需要在 `CustomerModule` 里注入（构造时 `cadRuntime->services()` 可用）。
- 文件打开对话框已有：`AA::filedialog::kFileOpenDlgId = "dialog.file.open"`；
  保存对话框需新增工厂（`dialog.file.save`）或复用 `QFileDialog` 包装。
- 导出是异步的：`exportFile(..., completion)` 回调在主线程；dirty 只在成功回调里清。
- 扩展名 → `DocumentExportRequest::format` 的映射必须集中一处（"dxf"/"svg"/"pdf"/"obj"/"stp"/"step"/"apr" 等）。

## 待定（实施会话的先决决策）

1. 保存对话框：新增 `dialog.file.save` 工厂（与 open 对称）还是复用 `FileDialogService`？
2. 打开文件时维度判定：扩展名（`.apr3d`/3D 网格 → 3D）还是固定 2D 再自动切工作台？
3. `file.open_recent` 的数据源：`PersistenceService` 的 recentlyOpened 列表如何进入 AprilX 客户层。
4. 保存后是否自动改文档标题/标签文本（`DocumentSession` 的通知链路）。
5. 单元测试面：`DocumentManager`/sink 层用假的 import/export 回调验证编排；真实导入导出由现有场景域测试覆盖。
