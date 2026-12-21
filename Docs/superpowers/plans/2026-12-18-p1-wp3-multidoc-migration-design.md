# P1 WP3：AprilX 多文档引擎核心迁移设计（偏差修正）

- 日期：2026-12-18
- 状态：S1/S2 完成，S3 大部完成——端口读点与 `setSceneStore` 已收口（B2，`IActiveSceneAccess`），
  剩余 S3 收尾（别名转发头移除、CustomerModule store 回调迁移、caps 收紧）见
  `2026-12-19-aprilx-s3-alias-layer-removal.md`（方向已于 2026-12-20 落锤）；S4 的 caps 收紧未达成。
- 关联：`2026-12-17-p1-remove-composition-ports-backdoor.md` §3.7 / WP3；`2026-12-17-p1-baseline.txt`

## 1. 计划偏差（已核实）

P1 计划 WP3 写明“`UiCad/src/MultiDoc/` 已有内部实现，核心已迁入”。实际核实结果：

- `UiCad/src/MultiDoc/` **不存在**（`UiCad/src/` 仅有 `Algorithms/Client/Common/Composition/Runtime/Services/Startup/UI`）。
- `UiCad/src/Services/CadServices.cpp` 中 `MultiDocumentHost` / `SceneBinding` 为**空壳**（所有方法返回空/`false`/`Not implemented.`），仅满足 `IMultiDocumentHost`/`ISceneBinding` 接口形状。
- 真正的多文档引擎实现仍在 `UiShell/customers/AprilX/ports/`（约 2700 行）：
  - `DocumentSceneStore.{h,cpp}`（场景上下文/生命周期/填充几何/3D 按需创建/导入导出绑定装配）
  - `DocumentOperationBindings.{h,cpp}`（每文档 2D 命令注册与导入服务）
  - `DocumentExportBinding.{h,cpp}`（每文档导出绑定）
  - `CadDocumentViewportFactory.{h,cpp}`（每文档视口创建/激活/销毁）
  - `CadSceneBindingPort.{h,cpp}`（场景树/属性/选择绑定，当前依赖 `CadUi::CompositionPorts` 动态转换）
  - `CadCommandPort.{h,cpp}`（命令分发 + 导入导出分支）
- 因此 WP3 并非“把端口改成薄适配”这么简单，必须先把多文档引擎核心真实迁入 UiCad，再把 AprilX 端口降级为薄适配/删除。

## 2. 目标（与 P1 §3.7 一致）

- `UiCad/src/MultiDoc/` 承载多文档核心实现（生命周期/视口/命令/导入导出 + 场景/属性/选择绑定），实现 `UiCad/include/UiCad/MultiDocument.h` 定义的 `IMultiDocumentHost` / `ISceneBinding`。
- `CadServices` 持有真实实现（而非空壳），通过 `Services::multiDocument()` / `Services::sceneBinding()` 暴露。
- AprilX 客户侧端口不再直接持有 Engine/SceneManager/OperationBus 等类型；命令/场景绑定/视口工厂变为薄适配或被删除。
- AprilX 冻结债务（`_customer_engine_debt` 3 文件、`_customer_uicad_internal_caps` 中 AprilX 条目、CMake 私有 include）随迁移 shrink-to-zero。

## 3. 分批策略（每批可编译、可验证、可提交）

### S1（本批）：迁入引擎无关/底座类型 + `DocumentSceneStore` 核心
- 新建 `UiCad/src/MultiDoc/`：
  - `DocumentIdentity.h`：迁入 `AprX::IDocumentIdentitySource` / `IDocumentCloseGuard`（纯 Qt 接口，无 Engine 依赖），命名空间 `CadUi`（保持语义不变）。
  - `DocumentLifecycle.h/.cpp`（若需拆分）：迁入 `DocumentLifecycle` / `DocumentLifecycleHost`（纯 Qt/容器，无 Engine）。
  - `DocumentSceneStore.h/.cpp`：迁入 `DocumentSceneContext` / `DocumentSharedServices` / `DocumentSceneStore` / `IDocumentOperationBindings` / `IDocumentExportBinding`，命名空间 `CadUi`；Engine include 保留在 `.cpp`（与现有 UiCad/src 内部实现一致，Engine 头不进入 public include）。
  - `DocumentOperationBindings.h/.cpp`、`DocumentExportBinding.h/.cpp`：迁入并适配命名空间/包含路径。
- `UiCad/CMakeLists.txt`：新增 `src/MultiDoc` glob 并加入 `UiCad` target sources（私有）。
- AprilX 侧本批**不删除原文件**（先并存），仅确保 UiCad 新增代码可编译；后续批次再切换引用并删除。

### S2：视口工厂与 MultiDocumentHost/SceneBinding 真实实现（进行中）
- 迁入 `CadDocumentViewportFactory` 核心为 `UiCad/src/MultiDoc/DocumentViewportFactory.*`（去掉对 AprilX `DocumentManager/DocumentSession/AprilXBridge` 的直接依赖，改为回调/接口注入）。
- 在 `UiCad/src/MultiDoc/` 实现 `MultiDocumentHostService`（实现 `IMultiDocumentHost`）与 `SceneBindingService`（实现 `ISceneBinding`），内部持有 `DocumentSceneStore`。
- [x] 已落地 `MultiDocService`（同时实现 `IMultiDocumentHost` + `ISceneBinding`）并接入 `CadServices`；SceneBinding 查询/选择/可见锁定/重命名/属性已真实走 `DocumentSceneStore`。
- [x] `executeCommand` 已接入 `CadPorts::executeSingle2D/3D` + import/export 分支（S2b）。
- [x] S3（别名/薄壳批次；收尾中，2026-12-20 状态见文首）：AprilX `ports/DocumentSceneStore|DocumentOperationBindings|DocumentExportBinding` 改为 UiCad MultiDoc 别名/薄壳；`model/DocumentLifecycle|IDocumentIdentitySource` 别名到 UiCad；CustomerModule 注入 MultiDocService store + 身份同步；CheckLayers caps 收缩/归整。
- [x] `CadSceneBindingPort` 已薄适配到 `services.sceneBinding()/multiDocument()`；`MultiDocService` 补 2D scene 变更观察与通知；AprilXSceneDomain 两条 scene-binding 用例改为 `Runtime->build()` + `MultiDocWiring` store。`_customer_engine_debt` 清零。
- [x] 测试迁移+回退删除：AprilXSceneDomain 命令类用例迁到 `Runtime->build()`+attach/MultiDocService 路径；`CadCommandPort` 删除 store-only fallback/`tryDispatchExport`，保留 services 分发与导入对话框兼容；`MultiDocService` 补齐 3D `tool.select` 与菜单/对话框路由成功语义；`CadCommandPort.cpp` internal include cap `2->1`（total `19->18`）。
- [x] `CadDocumentViewportFactory` 薄适配：attach(runtime) 后委托 `IMultiDocumentHost::createViewport/viewportForDocument/activateDocument/destroyViewport`，仅保留 AprilX bridge 回调与占位降级；移除 DefaultViewportFactory/SelectionService/ViewportActionHub 内部 include，internal cap `2+1 -> 0+0`（total `18->15`）。
- [x] 视口真实接线修正：`CadDocumentViewportFactory::attach` 移到 `runtime.build()` 成功之后（此前绑定到 NullServices，真实 2D/3D 视口退化为占位面）；`CadComposition` 移除未使用的 root `DefaultViewportFactory` 装配并恢复 `activateTool`，`CadComposition.h` internal cap `1->0`（total `15->14`）；`MultiDocService` 保留组合层共享回调、`CadDocumentViewportFactory::activateDocument` 委托 `activateViewport`；CustomerModule store 回调改为链式保留内部观察者，并在模块析构前清空回调。
- [x] 3D 视口仍出 2D 修正：`MultiDocService::isThreeD` 改为读取 store 身份源实时维度（不再用滞后于 documentCreated/documentChanged 的 `m_threeDById` 缓存），CustomerModule 在 `documentChanged` 同步多文档状态并刷新填充几何/场景端口。
- [x] S3 待续（2026-12-20 已落实：AprilX 私有 include 配额 3→1，库本身零私有根依赖）：`AprilX/CMakeLists.txt` private include cap=3 仍为真实构建依赖（Main/Src/Stubs）。**注（2026-12-19）**：三个端口的 `setSceneStore` 已全部收口——`CadSceneBindingPort` 随残留清理批次 A 删除（死入口），`CadCommandPort`/`CadLaserProcessPort` 随 B2 批次删除并改走 `UiCad::IActiveSceneAccess`（`setConnected` 一并删除）；轻量激光单测改经 `TestActiveSceneAccess` 注入，保持不启 runtime。详见 `2026-12-19-b2-store-readpoint-closure-plan.md`。
- `CadServices` 用真实实现替换空壳（保持 `Services` 接口不变）。

### S3：AprilX 端口切薄/删除 + 组装收口
- `CadCommandPort` 改为薄适配（转发 `IMultiDocumentHost::executeCommand/importFile/exportFile`）或由 bridge 直连 host；删除 `m_sceneStore` 直持。
- `CadSceneBindingPort` 改为薄适配（转发 `ISceneBinding`）或删除。
- `CadDocumentViewportFactory`/`DocumentSceneStore`/`*Bindings*` 客户侧文件删除；`CadComposition`/`CustomerModule` 改走 `services.multiDocument()/sceneBinding()`。
- `AprilX/CMakeLists.txt` 私有 include（`Main/Src`、`UiCad/src`、`UiCad/commands`）按实际残留 shrink。

### S4：门禁与债务清零
- 清零 `_customer_engine_debt` 中 AprilX 条目（随 S3 文件删除/迁移自然归零）。
- 收紧 `_customer_uicad_internal_caps` / `_customer_cmake_private_include_caps` 中 AprilX 项。
- 全量构建 + 门禁 + AprilX 测试通过后提交推送。

### 回归审计补漏（2026-12-19）
- [x] April 图层色条/管理器：新增 `UiCad/include/UiCad/Kit/Layers.h::createLayerColorBar`（内部接线 `RightToolBar` + 图层端口），`ILayerPanel::createColorBar` 转发；`LayerService::openLayerManager` 改走既有 `OperationId::View_LayerManager`，April `PanelFactory` 不再直连 `RightToolBar`/图层管理器；`UiBoundaryCheck` 无新增 allowlist。
- [x] 场景树面板存活：`SceneTreeDataSource::refreshGuarded` + `SceneTreeBinding` 共享存活标记，`detach()` 后懒加载回调返回空元数据/空子项，修复 `e2e14PanelOutlivesBinding` SIGSEGV。
- [x] 命令快照与 3D 显示态：`CommandExecutor::snapshot2D` 补 `canUndo/canRedo`；`snapshot3D` 从跨视口 `ViewDisplayState3D` 填 `wireframe/grid/bbox/floor/toolpathXray`；新增 `CadPorts::ToolpathXrayControl3D` + `View_ToolpathXray` 注册（补齐 SE/SW/NE/NW 等轴测预设），April `CompositionRoot` 补 `toolpathXray` checkable 映射。
- [x] 混合选择几何归属：Engine `Eg::emitEntityGeometry` 在能力分发前恢复 `sink.setCurrentEntityId(entity.id)`。
- [x] 回归测试：`tstCommandExecutor`（2D 撤销态 / 3D 显示态 / ToolpathXray 操作）、`tstLayerService`（色条色块与切层 / 图层管理器经操作总线）、`tstSceneTreeSource`（存活守卫）、April `tstInteraction` 图层工厂接线。
- 验证：April 114/114、AprilX 104/104 全量 ctest 通过（AprilX `-j8` 亦通过）；April 门禁 19/19、AprilX 门禁 6/6。

## 4. 关键约束
- `UiCad/include/UiCad/MultiDocument.h` 是已落地的公共契约，本次迁移**不改签名**；若发现缺口，先更新 P1 §3.7 再改代码。
- Engine/Engine2D/Engine3D/FileIO/CAM/Hardware 头只允许出现在 `UiCad/src/**`（私有实现）与既有允许位置，不进入 `UiCad/include/**` 公共头。
- `DocumentManager/DocumentSession/DocumentUiState` 等 AprilX QML 模型层留在客户侧；UiCad 只依赖 `IDocumentIdentitySource` 这类窄接口。
- 每批：三目录构建（受影响时）+ 相关 ctest + boundary check；提交信息中文 + `Co-authored-by: Kimi K3 <noreply@moonshot.cn>`。
