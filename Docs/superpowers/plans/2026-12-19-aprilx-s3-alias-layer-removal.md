# 后续任务：AprilX S3 别名转发层最终移除

- 日期：2026-12-19（2026-12-20 更新）
- 状态：**✅ 全部完成（2026-12-20）**——②③（store 依赖收口）与 ①④⑤（别名头清零 + 配额下调）
  两批均已落地；方向 (a) 窄接口/façade 全程贯彻。验收见 §4。
- 关联：`2026-12-18-p1-wp3-multidoc-migration-design.md` S3/S4；`2026-12-17-p1-remove-composition-ports-backdoor.md` WP3；
  `2026-12-19-b2-store-readpoint-closure-plan.md`（B2 实际走的第三条路：`IActiveSceneAccess` 窄接口）

## 1. 背景：2026-12-19 已完成的部分

- 删除 3 个空壳转发源：`AprilX/ports/DocumentSceneStore.cpp`、`DocumentExportBinding.cpp`、`DocumentOperationBindings.cpp`（实现早已迁入 UiCad，只剩一行注释）。
- 别名用法改直：`CustomerModule.cpp` / `CadComposition.cpp` / `tstAprilXLogic.cpp` 中的 `AprX::` 别名与未限定名改为直接写 `CadUi::`，测试改为直接包含 UiCad 真实头。
- 因此 `AprilX/ports/.DS_Store` 等本地垃圾一并清除，预设改名 `April`/`AprilX` 大写开头。

## 2. 为什么 5 个别名转发头现在还不能删

- 它们是 `UiShell/cmake/CheckLayers.cmake` 的 `_customer_uicad_internal_caps` 配额点（各 cap=1，总配额 14）：客户生产代码直接 include `UiCad/(src|ports|commands)/` 会被门禁拦，且该门禁「只减不增」。
- UiCad 公共头（`MultiDocument.h` / `MultiDocWiring.h`）只导出 façade（`IMultiDocumentHost` / `ISceneBinding` / `DocumentOperationServices` / `multiDocumentStoreOpaque`），**不导出** `DocumentSceneStore` / `DocumentSceneContext` / `DocumentSharedServices` / `DocumentLifecycle` 等具体类型；而 `CadDocumentViewportFactory` 按值持有 `DocumentSceneStore`、`CadComposition` 直接组装 `DocumentSharedServices`，测试也直接构造这些类型。

## 3. 剩余工作（分批；2026-12-20 按已落锤方向重排）

1. ~~公共接口决策~~ **已落锤（2026-12-20）**：走窄接口/façade 方向（与 B2 实际路径一致）——
   端口/组合层的具体类型需求逐个转成 `UiCad` 公共窄接口（参照 `IActiveSceneAccess` +
   `ActiveSceneHandle{void*}` 不透明句柄先例），**不**把 `DocumentSceneStore` 等具体类型导出
   公共头（公共头纯净性门禁约束）；个别点确实绕不过时局部放行并记债。
2. ~~**② 视口工厂去 store 持有**~~ **✅ 完成（2026-12-20）**：`CadDocumentViewportFactory` 不再持有
   `DocumentSceneStore m_ownedStore`/`sceneStore()`（工厂 4 个 store 调用清零：`setIdentitySource`
   由 `bindMultiDocumentIdentity` 公共接线承担、`ensure2D/3D` 由 `MultiDocService::createViewport`
   内部 resolveContext 承担、`markViewportDetached` 死路径随 fallback 收敛删除）。
3. ~~**③ CustomerModule 回调迁移**~~ **✅ 完成（2026-12-20）**：6 处直挂 store 的回调/查询全部走公共面——
   `DocumentLifecycleCallbacks` 补 `documentDirtyChanged`/`shutdownCompleted` 两字段（经
   `setLifecycleCallbacks` 注册，MultiDocService 内部观察者自持，客户不再手动链式包 previous*）；
   `closeBlockReason`/`rebindActiveFillGeometry`/`unbindFillGeometry`/`beginShutdown` 入
   `IActiveSceneAccess` 窄接口（默认空实现，Null 兼容）；`closeDocument` 走 `IMultiDocumentHost` 既有方法。
   CadComposition 的 `DocumentSharedServices` 手工组装整体删除：组装收进
   `MultiDocService::ensureSharedServices`（含 `activateTool` 默认实现经自身视口映射），
   workbenchIdProvider 改查 `multiDocument().activeDocumentId()/isThreeD()`。
4. **✅ ① 删 5 个别名转发头（2026-12-20 完成）**：`ports/DocumentSceneStore.h`、
   `ports/DocumentExportBinding.h`、`ports/DocumentOperationBindings.h`、
   `model/DocumentLifecycle.h`、`model/IDocumentIdentitySource.h` 全部删除。
   测试读者改直真实 UiCad 头并机械限定 `CadUi::`（121 处，`DocumentExportRequest` 别名
   正名为 `DocumentExportRequestInternal`）；`IDocumentIdentitySource`/`IDocumentCloseGuard`
   按 (a) 方向提升为公共头 `UiCad/include/UiCad/DocumentIdentity.h`（自包含，探针自动纳入），
   `DocumentManager` 继承改公共头引用，`AprilXBridge` 的死 include 删除。
5. **✅ ④⑤ 配额下调（2026-12-20 完成）**：`CheckLayers.cmake` 删 5 条别名 cap，
   `_customer_uicad_internal_total_cap` 14→8；`AprilX/CMakeLists.txt` 私有 include
   cap 3→1（库本身已零私有根依赖——授权闸门头改根相对拼写、Stubs 块对 AprilX 是死配置
   已删；仅场景域测试保留 Main/Src 根，因引擎服务头 Export/Import 仍在该根下）。

## 4. 验收标准（2026-12-20 全部达成）

- ✅ `customers/AprilX` 下无 `using CadUi::` 转发头；生产代码 `grep "UiCad/src"` 为零
  （5 个别名头全删；`IDocumentIdentitySource` 走公共头 `UiCad/DocumentIdentity.h`）。
- ✅ `UiLayerCheck` 通过且内部头总配额净下降：14→8；CMake 私有 include 配额 7→5
  （AprilX 3→1）。
- ✅ `AprilXLogic` / `AprilXSceneDomain` ctest 通过；AprilX 全量 106/106、April 116/116；
  boundary `--strict` / profile 门禁 OK。

## 5. 现状快照（2026-12-20，已完成的部分）

- `setSceneStore` / `setConnected` / `m_sceneStore` 全删，端口改持 `IActiveSceneAccess*`
  （`setActiveSceneAccess`，关闭流程置空走同入口）。
- 公共头新增 `UiCad/include/UiCad/ActiveSceneAccess.h`（`IActiveSceneAccess` + 不透明句柄），
  `MultiDocService` 实现并经 `CadServices::activeSceneAccess()` 暴露。
- 轻量激光/导入单测改 `TestActiveSceneAccess` 注入（不启 runtime）。
- 注意：B2 的 `void*` 句柄是类型擦除权衡（公共头纯净性门禁禁 `Eg::`），B2 计划已记录
  "留待 P3 消除"——与 §3-1 的方向一致，不要在 ②③ 中回退成具体类型导出。
