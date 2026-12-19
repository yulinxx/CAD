# 后续任务：AprilX S3 别名转发层最终移除

- 日期：2026-12-19
- 状态：待排期（设计决策已选定 façade 收口方向；等任务 B 完成后开工，详见 `specs/2026-12-19-s9-boundary-debt-closure-design.md` §7 的接口约定）
- 关联：`2026-12-18-p1-wp3-multidoc-migration-design.md` S3/S4；`2026-12-17-p1-remove-composition-ports-backdoor.md` WP3

## 1. 背景：2026-12-19 已完成的部分

- 删除 3 个空壳转发源：`AprilX/ports/DocumentSceneStore.cpp`、`DocumentExportBinding.cpp`、`DocumentOperationBindings.cpp`（实现早已迁入 UiCad，只剩一行注释）。
- 别名用法改直：`CustomerModule.cpp` / `CadComposition.cpp` / `tstAprilXLogic.cpp` 中的 `AprX::` 别名与未限定名改为直接写 `CadUi::`，测试改为直接包含 UiCad 真实头。
- 因此 `AprilX/ports/.DS_Store` 等本地垃圾一并清除，预设改名 `April`/`AprilX` 大写开头。

## 2. 为什么 5 个别名转发头现在还不能删

- 它们是 `UiShell/cmake/CheckLayers.cmake` 的 `_customer_uicad_internal_caps` 配额点（各 cap=1，总配额 14）：客户生产代码直接 include `UiCad/(src|ports|commands)/` 会被门禁拦，且该门禁「只减不增」。
- UiCad 公共头（`MultiDocument.h` / `MultiDocWiring.h`）只导出 façade（`IMultiDocumentHost` / `ISceneBinding` / `DocumentOperationServices` / `multiDocumentStoreOpaque`），**不导出** `DocumentSceneStore` / `DocumentSceneContext` / `DocumentSharedServices` / `DocumentLifecycle` 等具体类型；而 `CadDocumentViewportFactory` 按值持有 `DocumentSceneStore`、`CadComposition` 直接组装 `DocumentSharedServices`，测试也直接构造这些类型。

## 3. 剩余工作（分批）

1. **公共接口决策**（前置）：二选一——
   - (a) 在 UiCad 公共头导出 MultiDoc 具体类型（改动小，但扩大公共面）；或
   - (b) 客户组合/端口全部改走 façade（`IMultiDocumentHost` / `ISceneBinding` + `DocumentOperationServices`），WP3 的既定方向。
2. 消费方切换后删除 5 个别名头：`ports/DocumentSceneStore.h`、`ports/DocumentExportBinding.h`、`ports/DocumentOperationBindings.h`、`model/DocumentLifecycle.h`、`model/IDocumentIdentitySource.h`。
3. `CadCommandPort` / `CadLaserProcessPort` 的 `setSceneStore` 收口：先扩 `IMultiDocumentHost` 窄接口，再重构两个依赖栈上 store 的激光单测（WP3 文档已记录该前置条件）。
4. 配额下调：`CheckLayers.cmake` 删 5 条 cap，`_customer_uicad_internal_total_cap` 14→9（或按实际再核）；`AprilX/CMakeLists.txt` private include cap=3 随 `Main/Src/Stubs` 依赖清零一并下调（WP3 S3 待续项）。

## 4. 验收标准

- `customers/AprilX` 下无 `using CadUi::` 转发头；生产代码 `grep "UiCad/src"` 为零。
- `UiLayerCheck` 通过且内部头总配额较 14 净下降。
- `AprilXLogic` / `AprilXSceneDomain` ctest 2/2；边界/profile 门禁 OK。
