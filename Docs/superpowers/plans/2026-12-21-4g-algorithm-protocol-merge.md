# 4g 算法协议合并实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 删除旧 `UI::AlgorithmApplicationService`/`IAlgorithmTaskHandler` 协议，全部算法走 `AA::IAlgorithmService`（纯计算 + applier 落库），UI 职责归命令层。

**Architecture:** 根级 `AlgorithmHost` 单例；applier 与修订号来源按 `ApplyContext.documentId` 解析到目标文档；参数对话框/进度/界面禁用由命令层承载；逐算法迁移后删除旧协议。

**Tech Stack:** C++ / Qt（Widgets、QThreadPool）、CMake/Ninja、QtTest。

**Spec:** `Docs/superpowers/specs/2026-12-21-4g-algorithm-protocol-merge-design.md`

## Global Constraints

- 公共头纯净：`UiCad` 公共头不出现 `Eg::`/引擎类型、不 include `UI/` 具体算法头（`UiCadPublicHeaders` 门禁）。
- 多文档：结果只能落目标文档；每文档场景/撤销独立。
- 每批独立构建 + 测试全绿才进下一批；两树（`build-April`、`build-AprilX`）都要过。
- `UI` 子模块的既有未提交改动不得回退；`UI`/`UiShell`/`UiCad`/`Main` 协同提交 + gitlink。
- 迁移后撤销语义不得变差：一次用户操作一条撤销记录（除既有 `useSingleUndoStep=false` 的 ReliefEngraving3D 语义由命令层保留）。

## Review Scope

- **进度/取消行为**：迁移后用户仍能看到进度并取消；取消后绝不落库（新服务 `Cancelled` + `discard` 已保证，迁移不得绕过）。
- **多文档落库**：A 文档提交结果不得落到 B（按 `documentId` 解析 applier/revision）。
- **撤销边界**：prepare 阶段注入的 undo scope 迁到 applier/命令层后，一次操作仍只有一条撤销记录。
- **对话框生命周期**：模态对话框从服务移入命令层后，父窗口/嵌套事件循环不得引发悬挂（旧路径 `QPointer<ProgressDialog>` 的守卫须等价保留）。
- **同步退化路径**：不支持后台的 handler（TestGenerate、ReliefEngraving）迁移后仍可用，不得因线程池模型改变交互语义。

---

## 批 0（协议层）

### Task 1: ApplyingAlgorithmService 支持按文档解析 applier/修订号来源

**Files:**
- Modify: `UiCad/include/UiCad/Ports/ApplyingAlgorithmService.h`
- Modify: `UiCad/ports/ApplyingAlgorithmService.cpp`
- Test: `UiShell/tests/unit/Customers/tstApplyingAlgorithmService.cpp`

**Interfaces:**
- Produces:
  - `using DocumentApplierResolver = std::function<AA::IResultApplier*(const QString& documentId)>;`
  - `using DocumentRevisionResolver = std::function<quint64(const QString& documentId)>;`
  - `void setDocumentApplierResolver(DocumentApplierResolver resolver);`
  - `void setDocumentRevisionResolver(DocumentRevisionResolver resolver);`
- 解析优先级（两处一致）：按 algorithmId 注册 > 按 documentId 解析 > 全局设置。

- [ ] **Step 1: 写失败测试**（`tstApplyingAlgorithmService.cpp`）：注册一个算法，设 document 解析器返回不同 applier/revision（两个 documentId），提交两个请求，断言各自命中自己的 applier，且 revision 不匹配时得到 Stale。
- [ ] **Step 2: 跑测试确认失败**。
- [ ] **Step 3: 实现**：`applyPending` 内先查 algorithmId 表，再 `m_documentApplierResolver(context.documentId)`，再 `m_applier`；revision 同序。
- [ ] **Step 4: 跑测试确认通过**。

### Task 2：ArrayRevisionSource 退役，改由文档解析提供修订号

**Files:**
- Delete: `UiCad/src/Algorithms/Array/ArrayRevisionSource.h`
- Modify: `UiCad/src/Algorithms/Array/ArrayAlgorithmImpl.cpp`
- Test: `UiShell/tests/unit/Customers/tstArrayAlgorithmSlice.cpp`（如涉及）

- [ ] **Step 1: 接线**：Array 装配处改为 `service.setDocumentRevisionResolver([](const QString& id){ return <DocumentSceneStore 按 id 的 2D 场景修订号>; })`（由 `MultiDocService`/`DocumentSceneStore` 提供解析函数）。
- [ ] **Step 2: 删除** `ArrayRevisionSource.h` 与其使用。
- [ ] **Step 3: 验证**：Array 单测通过；两个文档下 Stale 判定仍正确（加断言）。

### Task 3：命令层进度宿主（从旧服务抽出）

**Files:**
- Create: `UiCad/src/Algorithms/AlgorithmProgressHost.h`
- Create: `UiCad/src/Algorithms/AlgorithmProgressHost.cpp`
- Modify: `UiCad/src/Algorithms/Array/ArrayCommandController.cpp`（接入）

**Interfaces:**
- Produces:
  - `class AlgorithmProgressHost { public: static std::shared_ptr<AA::IAlgorithmTask> submit(AA::IAlgorithmService& service, const AA::AlgorithmRequest& request, const QString& title, QWidget* parent, std::function<void(const AA::AlgorithmResult&)> onFinished); };`
- 行为：拥有 `ProgressDialog`（复用 `UI/Dlg/ProgressDialog.h`）与 `UiInteractionGate::GateLock`；用 `QPointer` 守卫；取消 → `task->cancel()`；对话框销毁不得悬挂。

- [ ] **Step 1: 写失败测试**（`UiShell/tests/unit/...` 新用例或并入现有）：submit 后出现进度对话框、取消即 `cancel`、完成后对话框关闭且 onFinished 恰好一次。
- [ ] **Step 2: 跑测试确认失败**。
- [ ] **Step 3: 从 `UI/Common/Src/Algorithm/AlgorithmApplicationService.cpp:289-330` 抽取等价逻辑到新类**（不改旧服务，先并存）。
- [ ] **Step 4: Array 命令接入宿主**。
- [ ] **Step 5: 跑测试确认通过**。

### Task 4：元数据审计（descriptor）

**Files:**
- Modify: `UiShell/include/UiShell/Contract/AlgorithmSchema.h`（仅当有字段被保留）
- Audit: `AlgorithmTaskCapabilities` 各字段的消费者（`supportsBackground/usesUndoScope/longRunning/needsUiHost/requiresScene/stability`）。

- [ ] **Step 1: 审计**：对每个字段 grep 生产消费者并记录结论（保留/丢弃）。
- [ ] **Step 2: 若保留**，在 `AlgorithmDescriptor` 增加对应可选字段并在消费者处接线；若无消费者，记录「全部丢弃」结论到设计文档。
- [ ] **Step 3: Commit**。

### Task 5：批 0 验证

- [ ] `cd build-April && ninja && ctest`；`cd build-AprilX && ninja && ctest`；`python3 Tools/check_ui_boundaries.py --strict`；`ctest -R "UiLayerCheck|UiBoundaryCheck|UiProfile|UiCadPublicHeaders"` 两树。
- [ ] Commit 并推送。

---

## 批 1–6（逐算法迁移，每批开批时细化到步骤）

每批统一流程：写失败测试 → 迁移该算法的对话框/场景快照到命令层 → 计算留在 handler 改写为 Compute → 落库迁到 applier → 删该算法的旧注册 → 两树验证 → 提交。

- **批 1**：`TestGenerate2D`（最简单，同步 run）。
- **批 2**：`Boolean2D`。
- **批 3**：`Offset2D`。
- **批 4**：`Fill2D` / `FillColor2D`（两个 id）。
- **批 5**：`Nesting2D`。
- **批 6**：3D `NestingFromMesh3D`、`ReliefEngraving3D`（命令化）。

## 批 7（收口）

- [ ] 删除 `UI::AlgorithmApplicationService`、`IAlgorithmTaskHandler`、`BackgroundAlgorithmTaskHandler`、`AlgorithmRunner`/`AlgorithmRunner3D` 的旧服务依赖、`UiInteractionGate`（若仅旧服务使用）、`ProgressDialog`（若已迁）。
- [ ] 删除 `taskCompleted`、Stubs 头、`AlgorithmProcessor`、`AlgorithmService.h`、`ServicePack3D` 死字段。
- [ ] 迁移 5 个测试文件 + `tstSceneDomainIntegration` 的 algorithmService 槽。
- [ ] 更新 MIGRATION、P2/P3 文档与 `ApplyingAlgorithmService.h` 的 4f/4g 注释。
- [ ] 两树全量 + 门禁 + 推送。

## 执行记录

- **批 1（2026-12-21，TestGenerate2D）**：完成。`UiCad/src/Algorithms/TestGenerate/` 纯值生成；`Entity2DBatchPayload` 经 outputPayload 传递；按文档 applier（`DocumentSceneContext::entity2DApplier`）经解析器落到目标文档；操作绑定经 `AlgorithmProgressHost` 提交。UI 子模块删除旧 handler/生成器。
- **批 2（2026-12-21，Boolean2D）**：完成。
  - 决策（实施者判断）：**复用 `DrawnEntity2DResultApplier`**，`Entity2DBatchPayload` 扩展 `removeEntityIds`，在同一 `DocumentTransaction` 内先删源后增新，一次撤销；不新建 applier 类。
  - 参数对话框直接复用公共 `AlgorithmTaskUiHost2D::collectBoolean`（UI/2D 公共头），无需在 UiCad 再建 hook。
  - 快照助手 `UiCad/src/Algorithms/AlgorithmSnapshot2D`（等价 UI 侧 `captureComputeSnapshot`，供后续算法复用）。
  - 顺带修复：`FileDialogService` 在 `AA_DontUseNativeDialogs` 下改走 widget 对话框（静态辅助函数在 macOS 不可靠）；E2E 前置 `APR_DISABLE_DOCUMENT_RECOVERY`，避免崩溃残留恢复文件弹出模态框挂死。
- **批 3（2026-12-21，Offset2D）**：完成。命令层经 `AlgorithmTaskUiHost2D::collectOffset` 收参；compute 复用偏移内核并把 `cancelRequested/reportProgress` 透传为 `GeometryContext` 的取消/进度钩子；落库同批 2（`removeEntityIds`，keepOriginal 时保留源）。`UiEngineAccessRatchet` 登记 Offset 两个引擎头依赖。
- **批 4（2026-12-21，Fill2D/FillColor2D）**：完成。命令层经 `AlgorithmTaskUiHost2D::collectFill` 收参（FillColor 入口传入 forcedStyle）；`FillOutputPayload` 携带四个内核的全部输出（扫描线/区域/同心环层/窄条兜底/螺旋路径与统计）；新增 `FillResultApplier` 忠实移植旧 apply 语义（锁定层拒绝、色块目标层创建与填充属性、单条整场景撤销记录），按 documentId 解析目标文档服务、空 id 回退根场景。`AlgorithmOperationRegistry` 重写为统一的 `registerMigrated` 结构。UI 子模块 `db2a21ca`：删除 `FillTaskHandler2D` 与注册。
- **批 5（2026-12-21，Nesting2D）**：完成。方案由 B 调整为 **A**（B 不可行：UI 不依赖 UiShell 契约，无法用 AA 类型声明注册入口）；`NestingProcessor`/`NestingPreviewConfirmer` 头提升到 `2D/Include` 公共面（前者加 `UI2D_API`）。UiCad 切片：命令层收参 + prepare（零件抽取/深拷贝），compute 在工作线程求解，完成回调在主线程做预览确认并 `apply` 落库（预览需用户交互，不放 applier）。`runNestingOperation` 提供 `preCollectedParams` 编程式入口，AprilXSceneDomain 新增 prepare→compute→预览→apply 全链路测试。顺带修正：按文档 applier 解析器增加 `algorithmId` 形参，只有纯值批次写入类算法使用 2D 实体 applier（此前会误接套料等自行落库的算法）。UI 子模块 `0460ac4c`。
- **批 6（2026-12-22，3D）**：部分完成。
  - ✅ `ReliefEngraving3D` 命令化：`AlgorithmOperations3D` 直接调 `ReliefEngravingService3D::showDialog`（纯 UI 工作流，不经算法服务），删除 `ReliefEngraving3DTaskHandler` 与注册。
  - ⏸ `NestingFromMesh3D` 暂缓：3D 操作总线在 April 由 `MainWindow3D`（`Viewport3DServices`）注册，UiCad 侧再从逐文档绑定注册会造成同一总线重复注册；需先决定 3D 算法入口的归属（UI 主窗口 vs 逐文档宿主）再迁移。当前保留旧路径。

## 归属决定：NestingFromMesh3D（2026-12-22）

- **归属：逐文档 3D 宿主（UiCad `DocumentSceneContext.services3D` 的 `OperationBus3D`）**。
  3D 场景、场景编辑与撤销栈都属于文档；`DocumentSceneStore.cpp:230` 既有注释已明确
  「3D 算法服务和总线均属于本文档；不得使用 MainWindow3D/root runner」。
- **澄清**：UI 的 `MainWindow3D` 持有的是 UI 自有的 `MainWindow3DServices` 总线，
  与 `CadPorts::Viewport3DServices` 不是同一条总线，两边注册互不冲突。
- **现状**：April 的 3D 算法入口仍在 `MainWindow3D`（UI 总线，走旧 runner）；
  AprilX 的 3D 入口在逐文档总线。迁移顺序：先把 AprilX 侧注册到文档总线（新服务），
  April 的 `MainWindow3D` 路径再经 UI 侧提交钩子迁移（未做）。
- **批 7 阻塞项**（不止 NestingFromMesh3D）：
  1. `Algo_Array` / `Edit_Array` 操作路径仍是旧 runner（阵列命令拦截器只覆盖另一条入口）；
  2. April 的 `MainWindow3D` 3D 算法入口；
  3. 两者迁完后才能删除 `UI::AlgorithmApplicationService`。
- **NestingFromMesh3D 续（2026-12-22）**：AprilX 侧已在逐文档 3D 操作总线注册（UiCad 切片，compute + 主线程落库），April 的 MainWindow3D 入口暂保持旧路径。验证 April 121/121、AprilX 112/112。
- **April 3D 钩子（2026-12-22）**：UI3D 新增 `AlgorithmOperations3DHook`（提交钩子，UI 不依赖 UiCad）；UiCad 在 CadServices 装配时注入并复用同一 3D 套料提交入口，MainWindow3D 路径优先走新服务、未注入时回退旧 runner。修订号解析器增加 `workbenchId` 并按文档维度取场景修订号（3D 文档/单文档 3D 回退取 3D 场景），修复 3D 算法 Stale 误判。验证 April 121/121、AprilX 112/112。

## 批 7 执行记录（2026-12-22）

- 删除旧协议：`UI::AlgorithmApplicationService`、`IAlgorithmTaskHandler`、`BackgroundAlgorithmTaskHandler`、2D/3D `AlgorithmRunner`、`AlgorithmTaskRegistration2D/3D` 及其测试（UI 子模块 `2c3f2d56`）。
- UiCad 侧拆除：组合根的根算法服务/runner、逐文档算法服务与生命周期回调、注册器的旧 Runner 回退（无宿主时告警跳过）、`EditOperationRegistry` 的 runner 依赖、`AlgorithmOperationRegistry` 的 Array 旧路径。
- `MainWindow3D`/`ServicePack3D` 移除旧 runner 字段；`Main/Src/Stubs` 旧协议前向头删除；`UiEngineAccessRatchet` 相应条目收缩。
- 遗留说明：旧 runner 承担的「算法期间文档忙标记」（`DocumentLifecycle::beginAlgorithmTask`）随协议删除；文档关闭仍受关闭闸门/关停编排保护，如需按任务粒度阻断应在新服务侧另行接线（后续项）。
- 验证：April 119/119、AprilX 110/110（并行下个别快速测试瞬态失败，单跑均通过）；boundary 门禁待跑。
- **忙标记回归修复（2026-12-22）**：`ApplyingAlgorithmService` 新增 `setDocumentTaskTracker`（begin/end）——任务开始计入 `DocumentLifecycle` 算法计数、收尾恰好一次结束；文档关闭中 begin 失败即以 `document_closing` 拒绝。`MultiDocService` 暴露 begin/end，`CadServices` 接线。关闭文档重新等待运行中的算法（延迟释放语义恢复），无需旧 runner。测试：UiTstApplyingAlgorithmService 22/22。
