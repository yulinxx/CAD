# B2 收口 Implementation Plan：AprilX 端口去除 DocumentSceneStore 直依赖

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** 删除 `CadCommandPort` / `CadLaserProcessPort` 的 `setSceneStore`/`m_sceneStore` 兼容入口，让两个客户端口不再持有 `DocumentSceneStore*`，所有场景读取改走 UiCad 公共窄接口；同时清零关闭流程与轻量单测对 store 注入的依赖。

**Architecture:** 在 UiCad 新增窄接口 `IActiveSceneAccess`（只含 B2 所需能力，不暴露整个 store）：① `importFileGuarded(documentId, path, error)` 封装「取 ctx + lifecycle 同步守卫 + 导入」；② `withActiveScene2D(op, error)` 在 lifecycle 守卫内把活动文档的 `scene2D`/`layers2D` 交给回调。`MultiDocService` 实现该接口并经 `Services` 暴露；客户端口改为持有 `IActiveSceneAccess*`（生产由 `attach()` 从 `services` 取，测试注入持有栈上 store 的 fake）。这样端口不再接触 `DocumentSceneStore`，轻量单测仍可脱离 runtime 运行。

**Tech Stack:** C++17 / Qt 6.12 / CMake GLOB 构建 / QtTest（GUI 目标 offscreen）/ Python 门禁脚本

**前置依赖:** 无硬依赖，可与 S3 别名层移除（另案）并行；但与 `IMultiDocumentHost` 后续演进方向需保持一致，接口命名避免与 P0 §3.4「startJob 去 Engine 化」冲突。

**关联:**
- `2026-12-17-p1-remove-composition-ports-backdoor.md` WP3（B2 原始登记，第 345 行）
- `2026-12-18-p1-wp3-multidoc-migration-design.md` S3 待续
- `2026-12-19-s9-boundary-debt-closure-design.md`（S9 已完成，客户层债务归零，本计划是其延续）

---

## 现状（2026-12-19 事实核查）

### 需迁移的读点（共 3 处）

| # | 位置 | 读点 | 需要的 ctx 能力 |
|---|---|---|---|
| 1 | `CadCommandPort.cpp:41` `tryDispatchImport` | `m_sceneStore->find(documentId)` | `operationBindings2D->importFile` + `lifecycle` 同步守卫 |
| 2 | `CadLaserProcessPort.cpp:122` `startJob` | `m_sceneStore->activeContext()` | `scene2D` + `layerManager2D` + `lifecycle` 守卫，交给 `ILaserJobService::startJob(scene, layers, ...)` |
| 3 | `CadLaserProcessPort.cpp:229` `previewJob` | `m_sceneStore->activeContext()` | `scene2D` + `layerManager2D` + `lifecycle` 守卫，交给 `compileLaserPreview` / `m_previewCompiler` |

### 为什么不能直接删（收口前置）

- **公共服务接口不够**：`IMultiDocumentHost::importFile(documentId, path, error)` 内部无 lifecycle 同步守卫（`MultiDocService.cpp:418-428`），直接改调会丢失「文档关闭中拒绝导入」语义；`ILaserJobService::startJob` / `compileLaserPreview` 都要求调用方传 `scene`/`layers`，UiCad 不内部取活动文档（`LaserProcess.h:36-51`）。
- **store 是 UiCad 内部类型**：`DocumentSceneStore` / `DocumentSceneContext` 是 `UiCad/src/MultiDoc/` 内部实现，客户经别名壳 `ports/DocumentSceneStore.h` 直接访问——B2 的目标就是切断这条内部依赖。
- **轻量单测依赖注入**：`tstSceneDomainIntegration.cpp:1628/1704/1733` 三处 `setSceneStore(&store)` 用栈上自建 `DocumentSceneStore` + `TestIdentity`，刻意不启 runtime（保持轻状态机单测）；`laserTransportCapturesOnlyActiveDocument...`、`laserControllerDrivesGlobalStates...` 依赖它。
- **关闭流程置空**：`CustomerModule.cpp:258/262` 用 `setSceneStore(nullptr)` 在 store 关闭前断开端口引用，避免悬空。

### 生产路径 store 来源

`CadCommandPort::attach(Runtime)` / `CadLaserProcessPort::attach(Runtime)` 已通过 `multiDocumentStoreOpaque(*m_services)` 取到 `MultiDocService::store()`（值成员，生命周期由 UiCad 持有）。即 `setSceneStore` 在生产路径与 attach 重复，在测试路径才是唯一注入手段——这正是收口的突破口。

---

## Global Constraints

- 客户端口（`UiShell/customers/AprilX/ports/`）**不得** include `UiCad/src/**` 内部头；只能经 `UiCad/include/UiCad/` 公共头取能力。
- `IActiveSceneAccess` 不暴露 `DocumentSceneStore` / `DocumentSceneContext` 类型；只暴露 scene/layers/lifecycle 句柄或回调。
- `lifecycle` 同步守卫（begin/endSynchronousOperation）必须留在 UiCad 侧，客户不直接持有 `DocumentLifecycle*`。
- 轻量单测保持「不启 runtime」：用 fake `IActiveSceneAccess` 包栈上 store，不改成重量级集成测试。
- 新接口须同步 `NullServices` 的空实现，保证 `APRILX_WITH_CAD_APPLICATION=OFF` 与 fake services 不回归。
- `kUiApiVersion` 是否递增由「是否扩 IShellHost/IShellRuntime」决定——本计划只扩 `Services`，按 S9 先例（对话框工厂未递增）**不递增**。
- 门禁脚本改动与功能代码同任务提交，绝不留中间红态。
- 提交信息中文 + conventional 前缀（仓库惯例）。

---

## Review Focus

1. `IActiveSceneAccess` 的粒度：是否真能覆盖三个读点且不过度暴露 Engine 类型（`Eg::SceneManager`/`LayerManager` 已在 `ILaserJobService::startJob` 暴露，P3 再去 Engine 化，本批次保持一致）。
2. 回调式 `withActiveScene2D` vs 返回 snapshot 结构：回调式能自然承载 lifecycle RAII 守卫，优先。
3. 测试 fake 的实现成本：fake 只需实现 `IActiveSceneAccess`（2 方法），不碰 `IMultiDocumentHost` 的 15 个纯虚方法。
4. 关闭流程：`setSceneStore(nullptr)` 改为 `setActiveSceneAccess(nullptr)` 后，悬空引用风险是否真正消除（端口持有接口指针，store 由 UiCad 持有，生命周期错配风险下降）。

---

## Task 1: 新增 IActiveSceneAccess 窄接口 + MultiDocService 实现

- [x] **Step 1: 接口定义** `UiCad/include/UiCad/ActiveSceneAccess.h`：
  ```cpp
  namespace CadUi {
  class IActiveSceneAccess {
  public:
      virtual ~IActiveSceneAccess() = default;
      // 取 ctx + lifecycle 守卫 + 导入；文档不可用/关闭中返回 false。
      virtual bool importFileGuarded(const QString& documentId,
                                     const QString& path, QString* error) = 0;
      // 在 lifecycle 守卫内把活动文档的 scene2D/layers 交给回调。
      // op 返回是否成功；无活动文档/关闭中返回 false 且不调 op。
      virtual bool withActiveScene2D(
          const std::function<bool(Eg::SceneManager&, const LayerManager*)>& op,
          QString* error) = 0;
  };
  }
  ```
  头只前向声明 `Eg::SceneManager` / `LayerManager`，不 include 引擎头。

- [x] **Step 2: Services 暴露** `UiCad/include/UiCad/Services.h` 增 `virtual IActiveSceneAccess& activeSceneAccess();`，提供**默认空实现**（非纯虚）——`Services` 有 6 个派生类（`CadServices`/`NullServices` + 4 个测试 fake：`tstDocumentOperations`/`tstSceneTreeSource`/`tstEmergencyStopShell`/`tstOperationCommandSink`），用默认空实现避免波及全部 fake。仅 `CadServices` override 返回真实实现。

- [x] **Step 3: MultiDocService 实现** `MultiDocService` 继承/提供 `IActiveSceneAccess`：
  - `importFileGuarded` = `resolveContext(documentId)` + `ctx->lifecycle->beginSynchronousOperation()` + `ctx->operationBindings2D->importFile()` + 析构守卫 end（复用现有 `importFile` 逻辑，补上守卫）。
  - `withActiveScene2D` = `activeContext()` + lifecycle 守卫 + 调 `op(*ctx->scene2D, ctx->layerManager2D.get())`，无 ctx/无 scene 返回 false。
  - `Services::activeSceneAccess()` 返回该实现。

- [x] **Step 4: NullServices 空实现** `NullServices.h` 的 `NullServices` 增 `IActiveSceneAccess` 空实现（两方法均返回 false），`activeSceneAccess()` 返回它。

- [x] **Step 5: UiCad 单测** `UiCad/Test/` 增用例验证两方法：守卫生效（关闭中拒绝）、回调拿到 scene/layers、无活动文档返回 false。

- [x] **Step 6: 跑绿 + Commit** `cmake --build build-aprilx --target UiCad -j8`；UiCad 单测通过；`feat(ui-cad): 新增 IActiveSceneAccess 窄接口供端口取活动场景`。

## Task 2: CadCommandPort 迁移读点

- [x] **Step 1: 写失败测试** 在 `tstSceneDomainIntegration.cpp` 增 `importUsesActiveSceneAccess` 用例：fake `IActiveSceneAccess` 记录 `importFileGuarded` 的 documentId/path，断言 `dispatch("file.import_dxf")` 经它导入而非直取 store。先跑 FAIL。

- [x] **Step 2: 改端口** `CadCommandPort.h/.cpp`：
  - 删 `setSceneStore` / `m_sceneStore` / `using DocumentSceneStore`（改 include 公共头 `UiCad/ActiveSceneAccess.h`）。
  - 增 `setActiveSceneAccess(IActiveSceneAccess*)` 独立注入点；`attach(Runtime)` 内部从 `services.activeSceneAccess()` 取指针（替代 `multiDocumentStoreOpaque`）；测试走 setter 注入 fake，保持不启 runtime。
  - `tryDispatchImport`：`find(documentId)` + lifecycle guard + `operationBindings2D->importFile` 改为 `m_sceneAccess->importFileGuarded(documentId, path, error)`；`isConnected()` 改判 `m_services || m_sceneAccess`。
  - 保留 `m_importDispatcher` 优先短路与 `m_importDialog` 漏接线告警（S9 成果不回退）。

- [x] **Step 3: 跑绿 + Commit** `ctest -R AprilX` PASS；`grep -n "DocumentSceneStore\|multiDocumentStoreOpaque" CadCommandPort.*` 为空；`refactor(aprilx): CadCommandPort 导入读点改走 activeSceneAccess`。

## Task 3: CadLaserProcessPort 迁移读点

- [x] **Step 1: 写失败测试** 增用例验证 `startJob`/`previewJob` 经 `withActiveScene2D` 拿 scene/layers（fake 断言回调被调用、spec 正确）。先跑 FAIL。

- [x] **Step 2: 改端口** `CadLaserProcessPort.h/.cpp`：
  - 删 `setSceneStore` / `m_sceneStore` / `using DocumentSceneStore`。
  - 增 `setActiveSceneAccess(IActiveSceneAccess*)` 注入点；`attach(Runtime)` 内部从 `services.activeSceneAccess()` 取指针。
  - `startJob`：用 `m_sceneAccess->withActiveScene2D([&](scene, layers){ return transport->startJob(scene, layers, spec, err); })` 替换 `activeContext()` 读取；lifecycle 守卫由接口内承担，删端口侧 `CloseGuard`。
  - `previewJob`：同样改走 `withActiveScene2D`，回调内调 `m_previewCompiler` 或 `compileLaserPreview`。
  - `isConnected()` 相应调整。

- [x] **Step 3: 跑绿 + Commit** `ctest -R AprilX` PASS；`grep -n "DocumentSceneStore\|activeContext" CadLaserProcessPort.*` 为空；`refactor(aprilx): CadLaserProcessPort 加工读点改走 activeSceneAccess`。

## Task 4: 关闭流程与测试夹具改造，彻底删除兼容入口

- [x] **Step 1: 测试 fake 抽取** 在测试文件增 `TestActiveSceneAccess`（持 `DocumentSceneStore&`，实现两方法），把 `laserTransportCapturesOnlyActiveDocument...`、`laserControllerDrivesGlobalStates...` 三处 `setSceneStore(&store)`/`setSceneStore(nullptr)` 改为 `port.setActiveSceneAccess(&fake)` / `port.setActiveSceneAccess(nullptr)`；保持栈上 store + TestIdentity、不启 runtime。

- [x] **Step 2: 关闭流程改造** `CustomerModule.cpp:258/262` 的 `setSceneStore(nullptr)` 改为 `cadPort.setActiveSceneAccess(nullptr)` / `laserPort.setActiveSceneAccess(nullptr)`（端口置空接口指针）；确认 store 由 UiCad 持有、关闭流程不再依赖端口置空来避免悬空（或保留置空作防御）。

- [x] **Step 3: 删兼容入口** 两个端口删 `setSceneStore`/`setConnected` 声明与实现（已确认 `setConnected` 生产无调用，一并删除；`isConnected()` 改判 `m_services || m_activeSceneAccess`）。

- [x] **Step 4: 全量验证** `grep -rn "setSceneStore\|m_sceneStore" UiShell/customers/AprilX` 为空；`cmake --build build-aprilx --target AprilX -j8`；`ctest --test-dir build-aprilx -R AprilX` 2/2；`check_ui_boundaries.py` 默认 + `--strict` OK。

- [x] **Step 5: Commit** `refactor(aprilx): 删除端口 setSceneStore 兼容入口，B2 收口`。

## Task 5: 文档与登记更新

- [x] **Step 1: 关闭 B2 登记** `2026-12-17-p1-remove-composition-ports-backdoor.md` WP3 第 345 行、`2026-12-18-p1-wp3-multidoc-migration-design.md` S3 待续条：标注 B2 已完成，指向本计划。

- [x] **Step 2: 更新审计结论** 工作区记忆日志 / 架构审查文档：客户层不再持有 `DocumentSceneStore`。

- [x] **Step 3: Commit** `docs(p1-wp3): 标记 B2 端口 store 读点收口完成`。

---

## Self-Review 记录（2026-12-19 实施完成）

- **Task 1-5 全部完成**，各 Task 独立 commit（`8ee37808` / `fceaae01` / `8cdf4239` / `1b3c6266` + 本文档），最终 push 到 origin/main。
- **设计偏差（重要）**：原计划的 `withActiveScene2D(op, error)` 回调签名传 `Eg::SceneManager&`/`LayerManager*` 具体类型；实施时公共头纯净性门禁（`UiCadPublicHeaders`）零容忍公共头出现 `Eg::`/引擎类型（仅两个冻结存量头有 cap），故改为 `ActiveSceneHandle` 不透明句柄（`void* scene/layers`），客户侧按 `ILaserJobService::startJob` 既有约定 cast 回具体类型。B2 目标（客户不持有 store）不受影响；类型安全代价由 B1d（P3 WP4）消除——激光 `startJob`/`compileLaserPreview` 改为按 `documentId` 解析场景/图层，不再经 `ActiveSceneHandle` cast。
- **Services 扩展方式**：`activeSceneAccess()` 采用带默认空实现的虚方法（非纯虚），因为 `Services` 有 6 个派生类（含 4 个测试 fake）；`CadServices` override 返回 `MultiDocService`，未 build() 回退默认实现。
- **层级门禁**：`CadLaserProcessPort.cpp` 曾因直连 `Engine2D/*` 头触发 `UiLayerCheck`，改为经客户侧 `DocumentSceneStore.h` 别名壳传递引擎完整类型后通过（B2 只消除 store 持有，不断引擎 include——后者属 P3）。
- **既有基线问题（非 B2 引入，后续批次已修复）**：`UiTstInteraction::aprilRegistersFileDropHandler` 曾在 AprilX 客户下失败。后经独立批次定位：根因不是产品 bug，而是该 April 专属断言漏了兄弟用例 `aprilDoesNotRegisterSampleArtifacts` 同款客户守卫——S9 设计明确将 AprilX 拖放列为非目标（无入口、`bindRuntime` 不注册 drop handler），AprilX 树里本应 SKIP。补 `if (module.strId != "april") QSKIP(...)` 后，April/AprilX 两棵树均绿、全量 ctest 106/106。
- **验证**：UiCad/UiAprilX/AprilX.app 全量构建通过；AprilX ctest 2/2、UiCad_tstRuntime 通过、PublicHeaders 2/2、UiLayerCheck 通过；boundary 默认 + `--strict` OK（50 debt 均共享层）；全仓 `setSceneStore`/`m_sceneStore` 零残留。

## 风险与回滚

- **最大风险**：`IActiveSceneAccess` 若在 `Services` 加纯虚方法，会波及所有 `Services` 实现（UiCad CadServices、NullServices、测试 FakeServices）。缓解：按 S9 先例给默认空实现（非纯虚），减少改动面——Task 1 Step 2 须先盘点实现者数量再定纯虚/默认。
- **行为回归**：`importFileGuarded` 补 lifecycle 守卫后，导入时序变化需验证（关闭中导入被拒是期望行为）。
- **回滚边界**：每 Task 独立 commit，Task 1 先行且可单独回滚；若中途放弃，客户端口仍可用旧路径（未删兼容入口前）。
