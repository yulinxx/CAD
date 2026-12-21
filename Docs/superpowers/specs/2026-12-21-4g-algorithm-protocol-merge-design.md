# 4g 算法协议合并设计（全量迁移到 AA::IAlgorithmService）

- 日期：2026-12-21
- 状态：待批准
- 范围：`UI/2D`、`UI/3D`、`UI/Common`（旧协议与 handler）、`UiCad`（新服务与组合）、`Main/Src/Stubs`、`UiShell`（测试与文档）

## 意图与原因

两套算法协议并存：旧 `UI::AlgorithmApplicationService` + `UI::IAlgorithmTaskHandler`
（UI 子模块，自带进度对话框、Esc 取消、界面禁用、主线程 prepare）与新
`AA::IAlgorithmService`（UiCad `ApplyingAlgorithmService`，纯计算 + `IResultApplier` 落库）。
目标是**单一协议**：新服务成为唯一入口，旧服务与 handler 协议整体删除。

## 目标

1. 9 个 `registerHandler` 注册点全部迁移到新服务或随算法重构删除。
2. 参数对话框、场景快照、进度显示、界面禁用改由命令层/UI 宿主承载；服务零 UI 职责。
3. 根级单例服务；`IResultApplier` 与 `IDocumentRevisionSource` 按 `ApplyContext.documentId` 解析到目标文档。
4. 删除旧服务、`IAlgorithmTaskHandler` 协议、死代码与聚合头；测试迁移到新语义。
5. `useSingleUndoStep` 等有消费者语义的元数据保留（进 `AlgorithmDescriptor`）。

## 非目标

- 不改 2D 交互绘制的直接提交路径（`ToolManager`/`RandomShapeSceneBuilder` 的 `addEntityFromPointer`）——那是绘制工具而非算法服务，另立项。
- 不改各算法本体（Fill/Nesting/Offset/Boolean 的引擎计算）。
- 不改 3D 渲染/场景机制。

## 反目标（即使技术可行也算失败）

- 迁移后某算法丢失撤销语义（一次操作多条撤销记录或不可撤销）。
- 进度/取消在迁移后变差（无进度、无法取消、取消后仍落库）。
- 多文档下结果落错文档。
- 为了复用旧 handler 而在新服务里重新引入 UI/场景依赖。

## 约束

- 公共头纯净：`UiCad` 公共头不 include UI 具体算法头、不出现引擎类型。
- 多文档：每文档场景/撤销独立，结果只能落目标文档。
- 每批独立构建 + 测试，全绿才进下一批。
- 协同提交：`UI`、`UiShell`（本仓库直接跟踪）、`UiCad`、`Main` + 超级项目 gitlink。
- 子模块 `UI` 的既有未提交改动（翻译行号刷新）不得回退。

## 方案

**A（已选）· 全量迁移**：命令层承载 UI 与场景快照，新服务纯计算，applier 落库，最后删除旧协议。

**B · 桥接**：新服务补 prepare 钩子并适配旧 handler。保留旧实现，未达成单一协议。

**C · 声明不合并**：写入文档，4g 以「已评估」关闭。

## 已定的做法（用户逐项确认）

1. **UI 职责归属**：参数对话框与场景取值 → 命令拦截器（`ArrayCommandInterceptor` 范式）；
   进度显示与界面禁用 → UI 宿主（命令层包住 `submit`）；服务保持零 UI 职责。
   需要主线程缓存的源图元由命令层在提交前快照进 `AlgorithmRequest::inputPayload`（只读、跨线程共享）。
2. **服务实例**：保留根级单例 `AlgorithmHost`；applier 与修订号来源注册时可按 algorithmId，
   运行时按 `ApplyContext.documentId` 解析目标文档（`DocumentSceneStore` 提供解析）。
   `ArrayRevisionSource` 忽略 documentId 的现状随本项修正。
3. **能力元数据**：有消费者语义的迁入 `AlgorithmDescriptor`（如 `useSingleUndoStep`）；
   `canRunInBackground` 在新异步模型下丢弃；`needsUiHost`/`requiresScene`/`stability` 无消费者则一并丢弃。
4. **`ReliefEngraving3DTaskHandler`**：重构为命令——对话框在命令层，计算与落库走新服务 + applier。
5. **删除清单**：`taskCompleted` 信号（无生产连接）、`Main/Src/Stubs/UI/Algorithm/AlgorithmApplicationService.h`、
   `AlgorithmProcessor`、`UI/Common/Include/UI/Algorithm/AlgorithmService.h`、
   `ServicePack3D::algorithmRunner/algorithmService`（未赋值）。
6. **分批顺序**：先协议，后算法（小到大），最后删除旧协议。

## 分批

- **批 0（协议层）**：`AlgorithmDescriptor` 元数据字段；`DocumentSceneStore` 提供按 documentId 的
  applier/修订号解析；命令层进度宿主（复用现有进度控件但归属命令层）；修正 `ArrayRevisionSource`。
- **批 1..6（算法）**：`TestGenerate2D` → `Boolean2D` → `Offset2D` → `Fill2D/FillColor2D` →
  `Nesting2D` → 3D（`NestingFromMesh3D`、`ReliefEngraving3D`）。
- **批 7（收口）**：删除旧服务/handler/死代码/Stubs 头；迁移 5 个测试文件与
  `tstSceneDomainIntegration` 的 algorithmService 槽；更新 MIGRATION 与 P2/P3 文档。

## 留给实施者

- 每个算法的 `inputPayload` 快照内容与 applier 的具体落库步骤（逐批设计）。
- 进度对话框替代形态的具体 UI（可复用现有 `ProgressDialog` 控件，由命令层拥有）。
- 每批的测试断言与验收样本。
- `ReliefEngraving3D` 命令化后的交互流程细节。

## 附：批 0 元数据审计结论（2026-12-21）

- `usesUndoScope`：唯一运行时消费者是旧 `BackgroundAlgorithmTaskHandler` 的撤销 scope 包裹；迁移后撤销边界由各 `IResultApplier` 的既有事务（DocumentTransaction 等）保证，`ReliefEngraving3D` 命令化后自行管理撤销，**不进 descriptor**。
- `supportsBackground` / `longRunning` / `needsUiHost` / `requiresScene` / `stability`：除注册处自述与旧服务判定外无运行时消费者，**全部丢弃**。
- 结论：`AlgorithmDescriptor` 本批不新增字段。
