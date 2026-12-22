# UiCad 公共接口清单与处置（Interface Inventory）

- 日期：2026-12-18
- 状态：治理基线（随公共接口增删同步更新）
- 规则（2026-12-18 采纳）：

  > 公共接口必须至少满足一条：跨模块边界、有 ≥2 个真实实现、或有测试替身；否则做成具体类或放内部头。没有生产调用方的接口不进公共头，不“为未来预留”。

- 机械门禁：`UiCad/cmake/CheckPublicHeaders.cmake`
  - 公共头中去注释后，任何带 `virtual` 的 `class`/`struct` 都计入接口面；接口必须登记在 `_interface_allowlist`，否则失败。
  - 接口总量只减不增：当前 **20 个接口**（19 个含纯虚方法 + `ISelectionSubscription`，0 纯虚）、**131 个纯虚方法**、`Services` **18 个访问器**。删除接口时同步删除 allowlist 条目并下调 cap 与清单。
  - `UiCad/ports/ICadViewport.h` 的 3 个 `CadPorts` 视口接口当前经 `UiCad/include/UiCad/Ports/ICadViewport.h` 转发，尚未计入上述 20 个；P3 WP3 移入公共路径时只保留 `ICadViewport`/`IViewportFactory` 并加入 allowlist，`ICadViewportProvider` 删除/测试本地化（见 §2）。
- 判据口径：
  - “跨模块边界”指接口是模块之间真实注入、替换或依赖倒置的契约（例如客户实现、UiCad 消费，或 UiShell/UICommon 外部宿主契约），不是“放在公共头里”就自动满足；仅被客户消费、且 UiCad 只有唯一实现的生命周期/路由/客户端封装落成**具体类**（本批 P2：`StandardCadClient`、`MultiDocumentCadClient`、`StandardCommandRouter`、`StandardLaserJobController`）。
  - “≥2 个真实实现”计入 `CadServices`/具体适配器与 `NullServices` 的空实现；测试替身（`FakeServices`、客户测试 fake）另行满足“有测试替身”。
  - 没有生产调用方（仅测试调用、或仅“为未来预留”）的公共接口不得保留；清理/降级按本清单“处置”列执行。
- 当前实测（2026-12-18）：44 个公共头；相对转发 20 个文件 / 24 行；`UI/` 转发 7 个文件 / 15 行（`Commands.h=4`、`Properties.h=1`、`Selection.h=1`、`Services.h=1`、`View.h=1`、`Kit/Properties.h=3`、`Kit/Widgets.h=4`）；接口 20 / 纯虚 131 / `Services` 访问器 18；`CheckPublicHeaders.cmake` 绿。
- 关联：P0 §6（公共头分类）、P3 §3.1（门禁）、P1/P2（客户迁移与 P2 Client 层）。

## 1. UiCad 公共接口（进入门禁棘轮的 20 个）

| 文件 | 接口 | 实现/现状 | 调用方（生产 / 测试） | 处置 | Owner / 目标阶段 |
|---|---|---|---|---|---|
| `UiCad/include/UiCad/Algorithms.h` | `IAlgorithmHost` | 实现：`CadServices::AlgorithmHost` + `NullServices::NullAlgorithmHost`；无客户生产直调，P1 WP2 `ArrayAlgorithm` 才接入 | `Services::algorithms()`；测试 `tstDocumentOperations`/`tstRuntime`（`FakeServices` 委托 `NullServices`） | **保留**（域服务契约，≥2 实现 + 测试替身）；P1 WP2 必须由 `ArrayAlgorithm` 提供真实生产调用方；P3 复查是否继续把 `AA::` 类型暴露在公共接口上 | UiCad / P1 WP2–P3 |
| `UiCad/include/UiCad/ArrayAlgorithm.h` | `ArrayAlgorithmRegistration` | **无实现**：当前树未找到 `createArrayAlgorithm()` 定义或实现类，只有公共声明；无生产/测试调用方 | 计划：P2 `_template`/April `CustomerModule` 调用 `createArrayAlgorithm()->attach(...)`；P1 WP2 迁入 April `ArrayAlgorithm` | **不得以纯接口形态保留**：P1 WP2 必须实现 `createArrayAlgorithm()` 并由 April 真实调用；实现时按规则落成**具体类**（去掉纯虚/`unique_ptr<具体类型>`），或删除该公共头；无生产调用方前不进入公共头 | UiCad / P1 WP2（P2 前收口） |
| `UiCad/include/UiCad/Commands.h` | `ICommandExecutor` | 实现：`CommandExecutor` + `NullServices::NullCommandExecutor`；过渡期 April 仍走 `OperationBus`，无客户生产直调 | `Services::commandExecutor()`；测试 `tstCommandExecutor`/`tstDocumentOperations`；P1 WP2 `OperationCommandSink`、P2 `StandardCommandRouter` 将调用 | **保留**（域服务契约，≥2 实现 + 测试替身）；P1 WP2 接生产调用方，P2 由具体 `StandardCommandRouter` 委托；P3 合并候选：`setActiveToolHandler` 等 wiring setter 移出服务接口 | UiCad / P1 WP2、P2 WP1、P3 |
| `UiCad/include/UiCad/Document.h` | `IDocumentChangeStream` | 实现：`CadServices::ChangeStream`；`NullServices` 的 `changeStream()` 返回 `nullptr`（无独立空实现） | 生产：April `ports/SceneTreeDataSource.cpp`（`services.documents().changeStream()`）；P1 WP2 随场景树迁入 `UiCad/src/Client/SceneTree`；测试 `tstDocumentOperations` | **保留**（跨模块文档增量读取契约，有真实生产调用方；迁移后仍由内部场景树使用） | UiCad / P1 WP2 |
| `UiCad/include/UiCad/Document.h` | `IDocumentService` | 实现：`CadServices::DocumentService` + `NullServices::NullDocumentService`；无客户生产直调 | 过渡期客户经 `CompositionPorts` 取场景；测试 `tstDocumentOperations`；P1 WP2 `SceneTree`/`FileDrop` 将调用 `services.documents()` | **保留**（域服务契约，≥2 实现 + 测试替身）；P1 WP2 必须落生产调用方 | UiCad / P1 WP2 |
| `UiCad/include/UiCad/Edit.h` | `IEditHistory` | 实现：`EditHistory` + `NullServices::NullEditHistory`；已有客户生产调用 | 生产：April `CompositionRoot.cpp`（`services.history().canUndo()/canRedo()`）；测试 `tstViewportContract`、UiCad `tstEditHistory`/`tstServices`/`tstRuntime` | **保留**（真实生产调用方 + ≥2 实现；P3 复核只读状态与写操作边界） | UiCad / 保持（P3 观察） |
| `UiCad/include/UiCad/Files.h` | `IImportExport` | 实现：`FilesAdapter` + `NullServices::NullImportExport`；无客户生产直调（过渡期仍走 `CompositionPorts`/旧 `ImportService`） | 测试 `tstImportExportService`/`tstDocumentOperations`；P1 WP2 `OperationCommandSink`/`FileDrop` 将调用 `services.files()` | **保留**（域服务契约，≥2 实现 + 测试替身）；P1 WP2 接真实调用方；P3 合并候选：名称与职责不符（当前无 export 方法），评估改名或拆分为导入/导出两契约 | UiCad / P1 WP2、P3 |
| `UiCad/include/UiCad/Layers.h` | `ILayerService` | 实现：`LayerService` + `NullServices::NullLayerService`；无客户生产直调（Kit 色条尚未完全切到公开工厂） | 测试 `tstLayerService`/`tstDocumentOperations`；P1 WP2 `Kit/Layers.cpp`、P2 April 面板/图层色条使用 `services.layers()` | **保留**（域服务契约，≥2 实现 + 测试替身）；P2 面板直接经 `Services::layers()` + `UiCad/Kit/Layers.h::createLayerColorBar` 使用，不新增 `ILayerPanel` | UiCad / P1 WP2、P2 WP3 |
| `UiCad/include/UiCad/MultiDocument.h` | `IMultiDocumentHost` | 实现：`MultiDocumentHost` + `NullServices::NullMultiDocumentHost`；AprilX 过渡期仍用 `DocumentSceneStore`/`CadComposition`，无客户生产直调 | 测试 `tstDocumentOperations`；P1 WP3 薄适配、P2 `MultiDocumentCadClient`/AprilX 使用 | **保留**（跨模块多文档生命周期/执行契约，≥2 实现 + 测试替身）；P2 具体类 `MultiDocumentCadClient::documents()` 返回同一实例；P3 合并候选：与 `Services`/`IImportExport` 的命令、导入导出方法有重复面 | UiCad / P1 WP3、P2 WP2/WP4、P3 |
| `UiCad/include/UiCad/MultiDocument.h` | `ISceneBinding` | 实现：`SceneBindingService` + `NullServices::NullSceneBinding`；AprilX 的 `CadSceneBindingPort` 仍走客户本地 `ISceneBindingPort`，无公共契约生产直调 | 测试 `tstDocumentOperations`；P2 AprilX QML 桥经 `MultiDocumentCadClient::sceneBinding()` 使用 | **保留**（跨模块场景读写契约，≥2 实现 + 测试替身）；P2 具体类客户端返回同一实例；P3 合并候选：与属性/选择/图层契约重叠，评估收敛或只保留 QML 所需面 | UiCad / P1 WP3、P2 WP2/WP4、P3 |
| `UiCad/include/UiCad/Ports/CompositionPorts.h` | `CompositionPorts` | 过渡后门；实现：`CadServices`（继承，20 方法）、测试 `FakeServices`（继承）；无 `NullServices` 实现 | 客户 16 个文件 / 34 处引用 / 11 处 `dynamic_cast`：April `CompositionRoot.*`/`CustomerModule.cpp`/`ports/*`，AprilX `CustomerModule.cpp`/`composition/CadComposition.*`/`ports/CadSceneBindingPort.cpp`；UiCad 内部 `src/Services/CompositionPorts.h`/`ports/DocumentOperations.cpp` | **删除**：P1 WP2/WP3 迁走客户调用方，P1 WP4 删除公共头与 `src/Services/CompositionPorts.h`、移除 `CadServices` 继承；同步删除 allowlist 条目并下调 cap（接口 20→19）；禁止新增引用 | UiCad（协调 April/AprilX）/ P1 WP2–WP4 |
| `UiCad/include/UiCad/Ports/LaserProcess.h` | `ILaserJobService` | 实现：`CadServices::LaserJobService` + `NullServices::NullLaserJobService`；旧签名仍含 `Eg::SceneManager`/`LayerManager` | 生产：AprilX `ports/CadLaserProcessPort.{h,cpp}`；测试 `tstDocumentOperations`/`tstRuntime`；P2 具体激光客户端将调用 | **保留**（域服务契约，≥2 实现 + 真实调用方）；按 P0 §3.4 / P3 WP4 迁移到 `UiCad/Laser.h` 的 `LaserJobRequest{documentId}` 签名并清零 `Eg::`；P2 客户端封装为具体类，不再增加 `ILaserJobController` 接口 | UiCad / P2 WP2、P3 WP4 |
| `UiCad/include/UiCad/Properties.h` | `IPropertyTarget` | 实现：`CadServices::PropertyTarget` + `NullServices::NullPropertyTarget`；已有客户生产调用 | 生产：April `ports/CompositionRootAdapter.cpp`（经 `services.properties()`）；测试 `tstDocumentOperations`；P2 April 属性面板直接使用 | **保留**（域服务契约，≥2 实现 + 真实调用方）；P2 面板直接用此契约取代 `IPropertyPanel` | UiCad / P1 WP2、P2 WP3 |
| `UiCad/include/UiCad/Runtime.h` | `Runtime` | 唯一实现 `RuntimeImpl`（`src/Runtime.cpp`）+ `createRuntime/destroyRuntime`；无第二实现/测试替身；仍依赖 `ApplicationCompositionRoot::instance()`（P3 WP4 去单例） | 生产：April `CompositionRoot.*`/`CustomerModule.cpp`；AprilX `CustomerModule.cpp`/`composition/CadComposition.*`/`ports/CadLaserProcessPort.*`/`CadSceneBindingPort.*`；UiCad `Services/ProductInfoStore.h`/`ProductStartup.cpp`/`UI/Render/RenderViewport2D.cpp`/`RenderWidget3DAdapter.cpp`；测试 `tstRuntime`/`tstPublicHeaders`/`tstViewportContract`/AprilX 集成测试 | **保留或降级待定（keep-or-demote candidate）**：P2 由具体 `StandardCadClient`/`MultiDocumentCadClient` 包装 `Runtime`；P2 完成后按规则评估——仍作为跨模块启动边界则保留，否则降为具体类/内部头并同步删 allowlist 与 cap（不在 P2 前提前改） | UiCad / P2 WP1–WP2 后决策（P3 收口） |
| `UiCad/include/UiCad/Safety.h` | `ISafetyService` | 实现：`SafetyAdapter` + `NullServices::NullSafetyService`；已有客户生产调用 | 生产：AprilX `ports/CadLaserProcessPort.cpp`（`safety().triggerEmergencyStop()`）；测试 `tstDocumentOperations`/`tstServices`/`tstRuntime`；P2 急停浮层绑定使用 | **保留**（域服务契约，≥2 实现 + 真实调用方）；P2 `EmergencyStopShellBinding` 只依赖此接口 | UiCad / P1 WP2、P2 WP1 |
| `UiCad/include/UiCad/Selection.h` | `ISelectionSubscription` | 唯一实现 `SelectionEvents::Subscription`；0 纯虚（仅虚析构 token）；`Apr::ISelectionSubscription` 是客户本地同名端口，不是本接口实现 | 由 `SelectionEvents::subscribeSelectionChanged` 返回；测试 `tstCommandStateBridge` 的 fake 实现的是 `Apr::ISelectionSubscription` | **合并候选 / P1 WP2 前保留**：P1 WP2 把客户迁到 `Services::selectionEvents()` 后，评估改成 RAII/不透明 token 并删除该公共接口；当前不新增实现 | UiCad / P1 WP2、P3 |
| `UiCad/include/UiCad/Selection.h` | `ISelectionEvents` | 实现：`SelectionEvents` + `NullServices::NullSelectionEvents`；无客户生产直调（April 仍用本地 `ISelectionServices`） | 测试 `tstSelectionEvents`/`tstDocumentOperations`；P2 面板直接使用 `services.selectionEvents()` + UICommon `ISelectionService` | **保留**（域服务契约，≥2 实现 + 测试替身）；P1 WP2 接生产调用方；P3 合并候选：`notifySelectionChanged`（生产者）与订阅（消费者）混合，评估分离 | UiCad / P1 WP2、P2 WP3、P3 |
| `UiCad/include/UiCad/Services.h` | `IKitFactory` | 实现：`KitAdapter` + `NullServices::NullKitFactory`；**仅测试调用**（`tstRuntime`/`tstDocumentOperations`），无客户生产调用方 | `Services::kit()`；测试 `tstRuntime`（`kit().isAvailable()`）、`tstDocumentOperations` FakeServices 委托 | **P3 清理候选：删除公共接口与 `Services::kit()`**（按“没有生产调用方不进公共头”）；如后续确有需求再按规则重评审；删除时接口 20→19、纯虚 131→130、`Services` 访问器 18→17 | UiCad / P3 WP2/WP4 |
| `UiCad/include/UiCad/Services.h` | `Services` | 实现：`CadServices`、`NullServices`、测试 `FakeServices`（≥2 实现 + 测试替身）；**18 个访问器**，过宽 | 生产：April `CompositionRootAdapter`→`selection()/properties()`、`SceneTreeDataSource`→`documents()`、`CompositionRoot`→`history()`；AprilX `CadLaserProcessPort`→`safety()/laserJobs()`；P2 客户端/面板使用；UiCad 内部及 `tstServices`/`tstDocumentOperations` 等测试 | **保留**（跨模块服务聚合入口，≥2 实现 + 测试替身），但 **P2/P3 收窄**：P2 由具体客户端暴露服务，面板只用所需领域契约；P3 删除无生产访问器（先 `kit()`；`files()`/`view()` 等在 P1 WP2 接生产调用后复核）；合并候选：18 个访问器过宽，只减不增 | UiCad / P1–P3 |
| `UiCad/include/UiCad/View.h` | `IViewService` | 实现：`ViewAdapter` + `NullServices::NullViewService`；未发现客户生产直调/`services.view()` 调用，只有测试 | `Services::view()`；测试 `tstDocumentOperations`；P1 WP2 `CompositionRoot`/`OperationCommandSink` 将调用 `viewportFactory()`/`isToggleEnabled()`/`handleAction()`；P2 `StandardCadClient::viewportFactory()` 转发 | **保留**（域服务契约，≥2 实现 + 测试替身）；P1 WP2 必须落生产调用方；P3 合并候选：`setContextMenuHandler2D/3D`、`setWorkbenchIdProvider` 等 wiring setter 移出服务接口，评估与 `ICadViewport`/工厂的关系 | UiCad / P1 WP2、P2 WP1、P3 |

## 2. 经转发的 CadPorts 视口接口（当前未计入 20 个，P3 WP3 移入公共路径时处置）

文件当前为 `UiCad/ports/ICadViewport.h`，经 `UiCad/include/UiCad/Ports/ICadViewport.h` 的 `#include "../../../ports/ICadViewport.h"` 暴露（该转发在 `CheckPublicHeaders.cmake` 的相对转发基线内）。

| 文件 | 接口 | 实现/现状 | 调用方（生产 / 测试） | 处置 | Owner / 目标阶段 |
|---|---|---|---|---|---|
| `UiCad/ports/ICadViewport.h`（经 `Ports/ICadViewport.h` 转发） | `CadPorts::ICadViewport` | 实现：`RenderViewport2DAdapter`、`Viewport3DAdapter`（2 个真实实现）+ 测试 fake（`UiShell/tests/unit/Customers/tstViewportContract.cpp`） | 生产：April `CustomerModule.cpp`、`panels/AprilWorkbench.{h,cpp}`、`ports/DrawToolSwitchRegistry.cpp`；AprilX `CustomerModule.cpp`、`ports/CadDocumentViewportFactory.{h,cpp}`；UiCad `MultiDocumentHost`/`DefaultViewportFactory`/`NullServices`；测试 `tstViewportContract`/e2e 等 | **保留**（跨模块视口契约，2 实现 + 测试替身）；P3 WP3 将实体移入公共路径（`UiCad/include/UiCad/Ports/ICadViewport.h` 或 `UiCad/Viewport.h`），删除相对转发；随后加入 `_interface_allowlist` 并调整 cap | UiCad / P3 WP3 |
| `UiCad/ports/ICadViewport.h`（同上） | `CadPorts::ICadViewportProvider` | 生产实现：`April/panels/AprilWorkbench.h`；无其他实现/测试替身 | 仅 `UiShell/tests/e2e/tstE2E.cpp`（`dynamic_cast` 取中心视图视口）；未发现生产调用方 | **删除/测试本地**：无生产调用方，不进公共头；P3 WP3 移入公共路径时删除（或仅作为 UiShell e2e 测试本地 helper），`AprilWorkbench` 无需继承公共接口；若最终确认生产需要，须补生产调用方、测试替身与清单条目 | UiCad + UiShell / P3 WP3 |
| `UiCad/ports/ICadViewport.h`（同上） | `CadPorts::IViewportFactory` | 实现：`DefaultViewportFactory` + `NullServices::NullViewportFactory` + 测试 fake `FakeViewportFactory`（`tstViewportContract.cpp`） | 生产：April `CompositionRoot.cpp`、`panels/AprilWorkbench.{h,cpp}`、`ports/CompositionRootAdapter.h`；UiCad `ViewAdapter`/`DefaultViewportFactory`；P2 `StandardCadClient::viewportFactory()` | **保留**（跨模块视口创建边界，≥2 实现 + 测试替身）；P3 WP3 移入公共路径并加入 allowlist | UiCad / P3 WP3 |

## 3. P2 计划中的 Client API（尚未落地）

| 文件（计划） | 类型（计划） | 形态决定 / 现状 | 计划调用方 | 处置 | Owner / 目标阶段 |
|---|---|---|---|---|---|
| `UiCad/include/UiCad/Client/StandardClient.h` | `StandardCadClient` | **具体类**：无纯虚 API 层；`create()` 返回具体类（内部 PIMPL/唯一实现）；原设计中的属性/图层/选择适配方法删除 | April `CustomerModule.cpp`、`_template/CustomerModule.cpp`、`UiCad/Test/tstStandardClient.cpp` | 新建具体类（P2 WP1）；暴露 `services()`/`viewportFactory()`/`commandRouter()`/`sceneTree()`/`fileDrop()`/`commandStateBridge()`/`safetyOverlay()`；面板直接用领域契约，不进入接口 allowlist（无 virtual） | UiCad / P2 WP1 |
| `UiCad/include/UiCad/Client/CommandBridge.h` | `StandardCommandRouter` | **具体类**：原 `ICommandRouter` 删除，不再建纯接口；通用命令经 `ICommandExecutor`/`IViewService`/`IImportExport` + 产品 hooks | April `Commands`/`CustomerModule.cpp`、`_template`、`tstStandardClient` | 新建具体类（P2 WP1/WP3）；不进入接口 allowlist（无 virtual） | UiCad / P2 WP1、WP3 |
| `UiCad/include/UiCad/Client/CommandBridge.h`（原设计） | `ICommandRouter` | **删除**：不创建 | — | 由具体 `StandardCommandRouter` 取代；P2 不再有 `ICommandRouter` | UiCad / P2 WP1 |
| `UiCad/include/UiCad/Client/PanelServices.h`（原设计） | `IPropertyPanel` / `ILayerPanel` / `ISelectionPanel`（及该头） | **删除**：不创建；三者分别与现有契约重复 | — | 面板直接使用 `Services::properties()`（`IPropertyTarget`）、`Services::layers()`（`ILayerService`）、`Services::selection()`（UICommon `ISelectionService`）、`Services::selectionEvents()`（`ISelectionEvents`）与 `UiCad/Kit/Layers.h::createLayerColorBar` | UiCad（协调 April）/ P2 WP3 |
| `UiCad/include/UiCad/Client/MultiDocument.h` | `MultiDocumentCadClient` | **具体类**：无纯虚 API 层；`create()` 返回具体类；`documents()`/`sceneBinding()` 直接返回 P1 `IMultiDocumentHost&`/`ISceneBinding&` 同一实例 | AprilX `CustomerModule.cpp`、`UiCad/Test/tstMultiDocumentClient.cpp`、`AprilXSceneDomain` | 新建具体类（P2 WP2）；不进入接口 allowlist（无 virtual） | UiCad / P2 WP2 |
| `UiCad/include/UiCad/Client/Laser.h` | `StandardLaserJobController`（原 `ILaserJobController`） | **具体类**：唯一实现、无测试替身，按规则由纯接口降为具体类；内部走 `ILaserJobService`/`ISafetyService`，按 `documentId` 操作；P3 WP4 同步激光签名过渡 | P2 AprilX `CustomerModule`/`CadLaserProcessPort` 薄适配、`tstMultiDocumentClient` | 新建具体类（P2 WP2）；不再创建 `ILaserJobController` 公共接口；不进入接口 allowlist（无 virtual） | UiCad / P2 WP2、P3 WP4 |
| `UiCad/include/UiCad/Client/Laser.h`（原设计） | `ILaserJobController` | **删除**：不创建 | — | 由具体 `StandardLaserJobController` 取代 | UiCad / P2 WP2 |

> 其余 P2 Client 头（`SceneTree.h` 的 `SceneTreeBinding`、`FileDrop.h` 的 `FileDropController`、`CommandBridge.h` 的 `CommandStateBridge`、`Safety.h` 的 `EmergencyStopShellBinding` 及回调/值类型）均按具体类或值类型设计，无纯虚接口，不进入接口 allowlist；若实施中确需接口，按规则补本清单与 allowlist。

## 4. April 客户本地端口（过渡期，随 P1/P2 删除）

| 文件 | 接口 | 实现/现状 | 调用方（生产 / 测试） | 处置 | Owner / 目标阶段 |
|---|---|---|---|---|---|
| `UiShell/customers/April/ports/IPropertyPanelServices.h` | `Apr::IPropertyPanelServices` | 实现：`CompositionRootAdapter`；无测试 fake | 生产：`panels/PanelFactory.{h,cpp}`；`CompositionRootAdapter` | **删除**：P1 WP2/P2 WP3 面板直接使用 `CadUi::IPropertyTarget`（`services.properties()`），不保留本地重复接口 | April（UiCad 协调）/ P1 WP2、P2 WP3 |
| `UiShell/customers/April/ports/ILayerPanelServices.h` | `Apr::ILayerPanelServices` | 实现：`CompositionRootAdapter`；当前暴露 `LayerManager*`/`QtLayerManagerBridge*` | 生产：`panels/PanelFactory.{h,cpp}` | **删除**：面板改用 `ILayerService` + `UiCad/Kit/Layers.h::createLayerColorBar`；不改造成新接口 | April / P1 WP2、P2 WP3 |
| `UiShell/customers/April/ports/ISelectionServices.h` | `Apr::ISelectionServices` | 实现：`CompositionRootAdapter`；测试 fake `FakeSelectionServices`（`UiShell/tests/unit/Customers/tstCommandStateBridge.cpp`） | 生产：`panels/PanelFactory.{h,cpp}`、`ports/CommandStateBridge.{h,cpp}`；测试 `tstCommandStateBridge`/`tstViewportContract` | **删除**：P1 WP2 改用 UICommon `ISelectionService`（选择读写）+ `CadUi::ISelectionEvents`（通知）；P2 面板直接用 `Services::selection()/selectionEvents()` | April / P1 WP2、P2 WP3 |
| `UiShell/customers/April/ports/ISelectionServices.h` | `Apr::ISelectionSubscription` | 实现：`CompositionRootAdapter::SelectionSubscription`；测试 fake 嵌套于 `tstCommandStateBridge.cpp` | 生产：`PanelFactory`、`CommandStateBridge` | **删除**：随 `Apr::ISelectionServices` 一并删除，改用 `CadUi::ISelectionSubscription`（P3 合并候选见 §6） | April / P1 WP2 |
| `UiShell/customers/April/ports/IViewportServices.h` | `Apr::IViewportServices` | 实现：`CompositionRootAdapter`；仅被 `CompositionRootAdapter.h` 继承/包含 | **无生产/测试调用方** | **删除**：P1 WP2 删除头与 `CompositionRootAdapter` 继承，不迁入 UiCad | April / P1 WP2 |
| `UiShell/customers/April/commands/OperationCommandSink.h` | `Apr::ICommandSink` | 实现：`OperationCommandSink`；测试 fake `RecordingSink`（`UiShell/tests/unit/Customers/tstArrayCommandInterceptor.cpp`） | 生产：`Commands.{h,cpp}`、`CompositionRoot.{h,cpp}`；测试 `tstArrayCommandInterceptor` | **删除**：P2 WP3 删除 `OperationCommandSink`，`Commands` 改用具体 `StandardCommandRouter`/`ICommandExecutor`；不再保留重复 sink 接口 | April / P2 WP3 |
| `UiShell/customers/April/ports/IAlgorithmService.h` | `Apr::IAlgorithmService`（转发头） | 仅转发 `UiShell/Contract/IAlgorithmService.h`，无独立实现 | 过渡期 April 面板/算法代码 include 该旧路径 | **删除**：P1/P2 客户直接 include `UiShell/Contract/IAlgorithmService.h`；不属于 UiCad 公共接口 | April / P1 WP2 |
| `UiShell/customers/April/ports/SceneTreeDataSource.h` | `Apr::SceneTreeDataSource`（抽象类） | 实现：`Source2D`/`Source3D`（`ports/SceneTreeDataSource.cpp`，含 Engine 类型） | 生产：`ports/SceneTreeBinding.{h,cpp}` | **迁入内部并删除客户版**：P1 WP2 迁入 `UiCad/src/Client/SceneTree/`（内部实现，不建公共头），去掉 Engine include；P2 由标准客户端 `SceneTreeBinding` 内部使用 | April / P1 WP2 |

## 5. AprilX 客户本地端口（过渡期，P1/P2 迁入或收薄）

| 文件 | 接口 | 实现/现状 | 调用方（生产 / 测试） | 处置 | Owner / 目标阶段 |
|---|---|---|---|---|---|
| `UiShell/customers/AprilX/ports/ICadCommandPort.h` | `AprX::ICadCommandPort` | 实现：`CadCommandPort`、`NullCadCommandPort` | 生产：`commands/AprilXCommandSink.{h,cpp}`、`bridge/AprilXBridge.{h,cpp}`、`ports/CadCommandPort.*` | **改薄后删除**：P1 WP3 `CadCommandPort` 改薄适配转发 `IMultiDocumentHost::executeCommand`/import/export（或删除）；P2 WP4 删除客户端口，`AprilXCommandSink` 对接具体 `MultiDocumentCadClient`/`IMultiDocumentHost` | AprilX / P1 WP3、P2 WP4 |
| `UiShell/customers/AprilX/ports/ICommandSink.h` | `AprX::ICommandSink` | 实现：`AprilXCommandSink`；测试 fake `FakeSink`（`tstAprilXLogic.cpp`） | 生产：`commands/Commands.{h,cpp}`；测试 `tstAprilXLogic` | **保留为客户内部端口**（有真实实现 + 测试替身）；P2 WP4 若只剩 `AprilXCommandSink` 一个实现，可降为具体类；若命令统一走 `StandardCommandRouter` 则删除；不进入公共头 | AprilX / P2 WP4 |
| `UiShell/customers/AprilX/ports/IDocumentViewportFactory.h` | `AprX::IDocumentViewportFactory` | 实现：`CadDocumentViewportFactory`、`PlaceholderViewportFactory`（2 实现）；无独立测试 fake | 生产：`panels/MultiDocCenterView.{h,cpp}`、`ports/CadDocumentViewportFactory.*`、`ports/PlaceholderViewportFactory.*` | **迁入内部后删除**：P1 WP3 将核心迁入 `UiCad/src/MultiDoc/DocumentViewportFactory`；P2 WP4 删除客户端口，视口创建改由 `MultiDocumentCadClient`/`IMultiDocumentHost` 提供 | AprilX / P1 WP3、P2 WP4 |
| `UiShell/customers/AprilX/ports/ILaserProcessPort.h` | `AprX::ILaserProcessPort` | 实现：`CadLaserProcessPort`、`NullLaserProcessPort`；测试 fake `FakeLaserPort`（`tstAprilXLogic.cpp`） | 生产：`laser/LaserJobController.{h,cpp}`、`ports/CadLaserProcessPort.*`；测试 `tstAprilXLogic`/`tstSceneDomainIntegration` | **保留为薄客户端口（≤60 行）**（2 实现 + 测试替身，连接 AprilX 状态机与 UiCad 激光客户端）；P2 WP4 收薄到转发 `MultiDocumentCadClient`/具体 `StandardLaserJobController`；P3 WP4 同步移除旧 Engine 签名 | AprilX / P2 WP4、P3 WP4 |
| `UiShell/customers/AprilX/ports/ISceneBindingPort.h` | `AprX::ISceneBindingPort` | 实现：`CadSceneBindingPort`、`NullSceneBindingPort`；测试 fake `FakeScenePort`（`tstAprilXLogic.cpp`） | 生产：`bridge/AprilXBridge.{h,cpp}`、`ports/CadSceneBindingPort.*`、`ports/NullSceneBindingPort.*`；测试 `tstAprilXLogic` | **改薄后删除**：P1 WP3 `CadSceneBindingPort` 改薄转发 `ISceneBinding`；P2 WP4 删除端口，`AprilXBridge` 直接消费 `MultiDocumentCadClient::sceneBinding()`；若 QML 仍需本地抽象则保留 ≤60 行薄适配 | AprilX / P1 WP3、P2 WP4 |
| `UiShell/customers/AprilX/ports/DocumentSceneStore.h` | `AprX::IDocumentExportBinding` | 实现：`DocumentExportBinding`（`ports/DocumentExportBinding.*`） | 生产：`DocumentSceneStore`/`DocumentSceneContext::exportBinding`、`DocumentOperationBindings` | **删除**：P1 WP3 随 `DocumentSceneStore` 核心迁入 `UiCad/src/MultiDoc/`，导出绑定由 `MultiDocumentHost`/`IImportExport` 内部承接；不保留客户接口 | AprilX / P1 WP3 |
| `UiShell/customers/AprilX/ports/DocumentSceneStore.h` | `AprX::IDocumentOperationBindings` | 实现：`Bindings`（`ports/DocumentOperationBindings.cpp`）+ 接口内默认实现；无测试 fake | 生产：`DocumentSceneStore`、`DocumentSharedServices.createOperationBindings`、`composition/CadComposition.cpp` | **删除**：P1 WP3 迁入 `UiCad/src/MultiDoc/OperationBindings`，删除客户版与 `DocumentSharedServices` 暴露 | AprilX / P1 WP3 |
| `UiShell/customers/AprilX/ports/CadLaserProcessPort.h` | `AprX::ILaserJobTransport` | 实现：`CadLaserJobTransport`；测试 fake `RecordingLaserTransport`（`tstSceneDomainIntegration.cpp`） | 生产：`ports/CadLaserProcessPort.*`、`CustomerModule.cpp`；测试 `tstSceneDomainIntegration` | **删除/迁入 UiCad 内部**：P2 WP2 激光交互收进 `UiCad/Client` 的具体 `StandardLaserJobController`，P2 WP4 删除客户 transport；P3 WP4 同步去掉 Engine 参数 | AprilX（UiCad 协调）/ P2 WP2、WP4、P3 WP4 |
| `UiShell/customers/AprilX/model/IDocumentIdentitySource.h` | `AprX::IDocumentIdentitySource` | 实现：`DocumentManager`；测试 `TestIdentity`（`tstSceneDomainIntegration.cpp`） | 生产：`DocumentSceneStore`、`AprilXBridge`、`DocumentLifecycle`；测试 `tstSceneDomainIntegration` | **保留客户内部或改回调**：有真实实现 + 测试替身；P1 WP3 `DocumentSceneStore` 迁入 UiCad 后不得反向依赖客户头，改为回调/内部注入；若仍由客户提供则仅留在 `model/` 内部 | AprilX / P1 WP3、P2 WP4 |
| `UiShell/customers/AprilX/model/IDocumentIdentitySource.h` | `AprX::IDocumentCloseGuard` | 实现：`DocumentLifecycleHost`；测试 fake `FakeCloseGuard`（`tstAprilXLogic.cpp`） | 生产：`AprilXBridge`（`setCloseGuard`）；测试 `tstAprilXLogic` | **保留客户内部**：有真实实现 + 测试替身，关闭守卫与产品流程强绑定；P2 WP4 若改由 `IMultiDocumentHost` 回调驱动则收薄为内部实现 | AprilX / P2 WP4 |

## 6. 外部依赖（非 UiCad 所有，不计入 UiCad 接口 allowlist）

| 文件/所属 | 接口 | 当前使用 | 处置 | Owner / 目标阶段 |
|---|---|---|---|---|
| `UI/Common/Include/UI/Services/ISelectionService.h`（UICommon） | `::ISelectionService` | UiCad `Services::selection()` 返回它；`SelectionService` 提供实现；April 面板/`CompositionRootAdapter` 当前使用；P2 面板直接经 `Services::selection()` 使用（POD API：`visitSelectedIds`/`select`/`selectMultiple`/`deselect`/`clear` 等） | 外部公共依赖，保持；UiCad 经 `Selection.h` 白名单转发，只减不增；P2 面板直接使用，不新增包装接口 | UICommon；UiCad 白名单 owner（P3 WP2） |
| `UI/Common/Include/UI/Dlg/IPropertyEditTarget.h`（UICommon） | `::IPropertyEditTarget` | `IPropertyTarget::createEditTarget()` 返回 `std::shared_ptr<IPropertyEditTarget>`；`Kit/Properties.h` 白名单转发；属性面板消费 | 外部公共依赖，保持；不属于 UiCad 接口棘轮；P2 属性面板继续使用 | UICommon；UiCad 白名单 owner（P3 WP2） |
| `UiShell/include/UiShell/Contract/*`（UiShell） | `AA::ICommandCatalog`/`ICommandInvoker`/`ICommandState`/`ICommandProfileRegistrar`、`AA::IAlgorithmService`、`AA::IShellRuntime`、`AA::IWidgetFactory` 等 | UiCad `Services` 返回命令三件套；P2 `StandardCommandRouter` 委托；客户实现 `IWidgetFactory`/命令目录 | 外部宿主契约，保持；不纳入 UiCad 接口 allowlist，P3 WP1 只保留经白名单的公共依赖 | UiShell / P0–P3 |

## 7. 合并/删除候选汇总（不阻塞 P1/P2 迁移）

| 候选 | 问题 | 处置建议 | Owner / 目标阶段 |
|---|---|---|---|
| `IKitFactory` | 仅测试调用，无生产调用方 | 删除公共接口与 `Services::kit()`；如需查询改内部/具体 Kit；同步降 cap 与访问器 | UiCad / P3 WP2/WP4 |
| `ISelectionSubscription` | 仅生命周期 token，形状与 April 本地端口重复 | P1 WP2 客户迁移后评估改成 RAII/不透明 token 或并入 `ISelectionEvents`；不预留 | UiCad / P1 WP2、P3 |
| `ISelectionEvents` | 生产者 `notifySelectionChanged` 与消费者订阅混在一个接口 | 评估拆成内部上报入口 + 公共订阅面，或只在 P2/P3 按需收敛 | UiCad / P3 |
| `IAlgorithmHost` | 仍暴露 `AA::` 算法类型；无生产调用方直至 `ArrayAlgorithm` 迁移 | P1 WP2 接入真实调用后复核；若只为 `ArrayAlgorithm` 服务可降内部/具体类 | UiCad / P1 WP2、P3 |
| `ISceneBinding` | 与属性/选择/图层契约重叠 | P1/P2 先保持为多文档场景绑定契约；P3 评估拆分/收敛到 QML 实际所需面 | UiCad / P3 |
| `ICommandExecutor`/`IViewService`/`IImportExport` 的 wiring setter | 把装配回调写入服务接口（`setActiveToolHandler`、`setContextMenuHandler2D/3D`、`setWorkbenchIdProvider`、`setPostImportCallbacks`） | P2 标准客户端持有装配；P3 评估移到具体客户端/内部组合根，接口只留运行期操作 | UiCad / P2–P3 |
| `IImportExport` | 名称含 export 但当前无导出方法 | P1 WP2 接入真实调用后，P3 评估改名或拆为导入/导出契约 | UiCad / P3 |
| `IMultiDocumentHost` | 与 `Services` 的命令/导入导出面重复 | P2 保留为多文档权威契约；P3 复核客户端薄封装是否可委托 `Services` 减少重复方法 | UiCad / P3 |
| `Services` | 18 个访问器过宽，含无生产调用项 | P2 客户端/面板收窄使用面；P3 删除 `kit()` 等无生产访问器，只减不增（cap 18） | UiCad / P2–P3 |
| `Runtime` | 单实现、无测试替身；P2 客户端把它包在内部 | P2 完成后决定保留为跨模块启动边界或降为具体类/内部头；决策前保持现状 | UiCad / P2 WP1–WP2、P3 |
| `ArrayAlgorithmRegistration` | 无实现、无调用方，计划为纯接口 | P1 WP2 必须实现并落具体类 + April 调用方，否则删公共头 | UiCad / P1 WP2 |
| `CadPorts::ICadViewportProvider` | 无生产调用方，仅 UiShell e2e 测试 `dynamic_cast` | P3 WP3 移入公共路径时删除或测试本地化，不加入公共 allowlist | UiCad + UiShell / P3 WP3 |
| P2 原设计的 `IPropertyPanel`/`ILayerPanel`/`ISelectionPanel`/`ICommandRouter`/`PanelServices.h` | 与现有契约重复或唯一实现 facade | 不创建；面板直接用 `IPropertyTarget`/`ILayerService`/`ISelectionService`+`ISelectionEvents`/Kit `createLayerColorBar`，命令用具体 `StandardCommandRouter` | UiCad（协调 April）/ P2 WP1/WP3 |

## 8. 维护规则

1. 新增公共接口必须在 `UiCad/include/UiCad/**` 门禁 allowlist 中增加 `file:Interface`，并在本清单补全「文件 / 接口 / 实现状态 / 调用方 / 处置 / Owner / 目标阶段」；同时满足规则至少一条、有真实生产调用方（或同批 WP 内落地），并说明测试替身或 ≥2 实现的来源。
2. 删除接口（或降为具体类/内部头）时，同一提交内：删除 allowlist 条目、下调 `_interface_total_cap`/`_pure_virtual_total_cap`/`_services_accessor_cap`（如涉及）、更新本清单行及门禁注释中的实测基线。
3. 单实现的生命周期/路由/客户端封装默认做成具体类（P2 的 `StandardCadClient`/`MultiDocumentCadClient`/`StandardCommandRouter`/`StandardLaserJobController` 是范例）；不为“未来可能需要”预留接口。
4. 每次接口增删后运行 `UiCadPublicHeaders`（或 `cmake -DSRC_DIR="<repo>/UiCad/include/UiCad" -P UiCad/cmake/CheckPublicHeaders.cmake`），确认统计行与本节实测一致且门禁绿。
