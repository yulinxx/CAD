# P3：公共头做成真接口，收紧门禁与去客户特例

- 日期：2026-12-17
- 状态：实施中（2026-12-21：WP4 激光去 Engine 化（B1d）已完成，公共头 `Eg::` cap 清零；其余 WP 待执行）
- 范围：`UiCad/include/UiCad/**`、`UiCad/src/**` 公共实现边界、`UiCad/cmake/CheckPublicHeaders.cmake`、`UiShell/cmake/CheckLayers.cmake`、`UiCad/CMakeLists.txt`、客户 CMake、`Tools/check_ui_boundaries.py`、文档
- 关联：
  - P0 协调约束（统计口径/基线/权威接口/构建基线，**开工前必读**）：`Docs/superpowers/plans/2026-12-17-p0-coordination-and-baseline.md`
  - P1：`Docs/superpowers/plans/2026-12-17-p1-remove-composition-ports-backdoor.md`
  - P2：`Docs/superpowers/plans/2026-12-17-p2-standard-cad-client-layer.md`
  - 设计依据：`Docs/superpowers/specs/2026-12-14-uicad-shared-ui-layer-design.md` §2 目标 5/6/7、§6.5
- 前置：WP1 无前置；WP2–WP5 依赖 P1（新服务接口、`Algorithms.h`、`ArrayAlgorithm.h`、`CommandIds.h`、`MultiDocument.h`）与 P2（客户不再引用内部头）。

## 1. 目标与完成定义（DoD）

1. `UiCad/include/UiCad/**` 中 `#include "../` 数量为 **0**（基线 23 个文件 / 27 行）；公共头不得出现 `UiCad/src`、`UiCad/ports`、`UiCad/commands`、`Main/Src` 路径。
2. 公共头不泄露实现类型：
   - `Eg::` 在公共头出现数为 **0**（**门禁口径 = 去注释后匹配**，基线 2 个文件 / 5 处 = `Ports/LaserProcess.h=2` + `Ports/CompositionPorts.h=3`，后者 P1 已删；`CheckPublicHeaders.cmake` 的 `_eg_allow_caps` 清空）。裸文本另剩 4 行注释（`Document.h:13` 1 行、`Ports/EntityId.h:9,10,14` 3 行），不强制但 WP4 顺手改中性表述，使裸文本 grep 也为 0；
   - 不出现 `ApplicationCompositionRoot`、`IUndoRedoManager`、`IPersistenceService`、`SceneDocument2D`、`SceneManager*`、`OperationBus*`、`LayerManager*`、`FileDialogService`、`EmergencyStopController` 等具体实现/引擎类型；
   - `Services.h` 不再 include `UI/Algorithm/AlgorithmApplicationService.h`、`../../src/UI/Services/FileDialogService.h`。
3. 公共头分类清晰并写入文档/门禁（按 P0 §6 三层分类，**含 P1 新增头**）：
   - 领域契约 `UiCad/*.h`：纯接口 + 值类型 + Qt + `UiShell/Contract/*` + 经批准的 UICommon 公共接口（白名单，只减不增）；包括 P1 新增的 `Layers.h`、`Algorithms.h`、`ArrayAlgorithm.h`、`CommandIds.h`、`MultiDocument.h`（`IMultiDocumentHost` + `ISceneBinding`）、`Laser.h`；
   - Kit `UiCad/Kit/*.h`：受支持的控件/模型公开头，允许 include UICommon 公共头（`UI/...` 来自 `UI/Common/Include`，不是内部路径），不得 include `UiCad/src` 相对路径；
   - Client `UiCad/Client/*.h`（P2 产出：`StandardClient.h`、`PanelServices.h`、`SceneTree.h`、`FileDrop.h`、`CommandBridge.h`、`Safety.h`、`MultiDocument.h`（`MultiDocumentCadClient`）、`Laser.h`）：纯契约，规则同领域契约；
   - 内部实现 `UiCad/src/**`、`UiCad/ports/**`、`UiCad/commands/**` 永不出现在客户 include 路径。
4. 共享层无客户特例：
   - `BareOperationPolicy` 不再出现在任何公共头（仅内部实现或删除）；
   - 激光作业能力从通用 `Services` 拆为可选能力，`ILaserJobService` 签名不再出现 `Eg::SceneManager`/`LayerManager`（改为按 `documentId` 操作，由 `IMultiDocumentHost` 解析场景）；**按 P0 §3.4 走过渡期**：新重载先落地、旧签名 `[[deprecated]]` 保留一个提交周期，旧调用点清零后删除旧重载与 `Eg::` 前向声明；
   - `Runtime` 不再依赖 `ApplicationCompositionRoot::instance()` 做“第二个组合根”判定；`UiCad` 生产代码对 `instance()` 的调用清零（基线 **1 处调用** `UiCad/src/Runtime.cpp:40` + 1 处定义 `UiCad/src/Composition/ApplicationCompositionRoot.cpp:541`，无其他生产调用点；若仍需 `src/Composition` 内部兜底则登记）；
   - 共享层不含 `April`/`AprilX` 运行期分支与字符串（保留 `EmergencyStopController` 的旧 QSettings 迁移键，门禁例外注明历史原因）。
5. 门禁升级并全绿：
   - `CheckPublicHeaders.cmake`：禁 `../`（基线 23 文件 / 27 行）；禁内部目录；`Eg::` 上限 0（门禁口径，去注释）；UICommon `UI/` include 只减不增（**按真实值重设基线 7 文件 / 14 行**，见 §2）；**每个**公共头生成单头自包含探针（不再只探 8 个）；
   - `CheckLayers.cmake`：客户零 Engine（P1 已做）；客户不得 include `UiCad/src|ports|commands`；客户 `CMakeLists.txt` 不得把 `UiCad/src|ports|commands`、`Main/Src`、`UI/3D/Src`、`Stubs` 加进 `target_include_directories`；`UiCad` 生产代码不得调用 `ApplicationCompositionRoot::instance()`（仅 `src/Composition/**` 允许并登记）；`_template` 视为真实客户目录，同样受规则约束（P0 §5）；
   - `UiCad/CMakeLists.txt`：PUBLIC include 只有 `UiCad/include`；删除 `UiShell/customers/_compat` 等失效私有路径；内部目录只 PRIVATE。
6. 双客户构建、门禁、现有测试全绿；公共头清单、允许的 UICommon 依赖清单、客户 CMake 规则写入文档。

## 2. 现状基线（2026-12-17 实测，口径见 P0 §1）

- `UiCad/include/UiCad` 共 **38** 个公共头，其中 **23 个文件 / 27 行**使用 `../` 相对 include 转发内部实现（`src/`、`ports/`、`commands/`）。注意：`grep` 行数口径是 **27 行**（不是 23），文件数是 23。
- `UI/` 转发（**去注释后**匹配 `#include "UI/`，与 `CheckPublicHeaders.cmake` 同口径）：真实值 **7 个文件 / 14 行**：
  `Commands.h=3`、`Properties.h=1`、`Selection.h=1`、`Services.h=1`、`View.h=1`、`Kit/Properties.h=3`、`Kit/Widgets.h=4`。
  但 `CheckPublicHeaders.cmake` 的 `_ui_forward_caps` 仍是 2026-12-15 的 **11 个文件 / 26 行**（含 `Document.h`、`Safety.h`、`Kit/SceneTree.h`、`Kit/Render.h` 等陈旧条目，且 `Services.h=3` 大于实际 1）——**WP1 必须以真实 7 文件 / 14 行重设基线**，否则棘轮是松的。
- `CheckPublicHeaders.cmake` 当前只查 4 个禁用词与 `Eg::` 两个文件（`Ports/LaserProcess.h=2`、`Ports/CompositionPorts.h=3`），不禁止 `../`，不检查相对路径转发。
- `Eg::`：门禁口径（去注释）**2 个文件 / 5 处**；裸文本另有 4 行注释（`Document.h:13` 1 行、`Ports/EntityId.h:9,10,14` 3 行）。
- `ApplicationCompositionRoot::instance()` 生产调用：**1 处调用**（`UiCad/src/Runtime.cpp:40`）+ **1 处定义**（`UiCad/src/Composition/ApplicationCompositionRoot.cpp:541`）；`Runtime.cpp:39` 为注释。**不是“3 处调用”。**
- `UiCad` 公共头里 `UI/...` include 均指向 `UI/Common/Include/UI/...`（UICommon 的 PUBLIC 公共头），不是 `UiCad/src` 内部实现；真正的问题是 `../` 转发与 `Services.h` 等对实现头的直接 include。
- 客户侧现状（P1/P2 完成后应清零）：`Ports/CompositionPorts.h`、`Ports/DocumentOperations.h`、`Ports/DefaultViewportFactory.h`、`Ports/ApplyingAlgorithmService.h`、`Composition/*.h`、`CadCommandExecution.h`、`Kit/Render.h` 等仍被客户或客户测试引用；客户 CMake 仍自行添加 `UiCad/ports`、`UiCad/commands`、`UiCad/src`、`Main/Src`、`UI/3D/Include`、`UI/3D/Src`、`Main/Src/Stubs` 等私有 include。
- 计数会随 P1 变动：P1 新增 `UiCad/Layers.h`、`Algorithms.h`、`ArrayAlgorithm.h`、`CommandIds.h`、`MultiDocument.h`，删除 `Ports/CompositionPorts.h`、`Ports/DocumentOperations.h`；P2 新增 `UiCad/Client/*.h`。**WP0 在 P1 合入后重跑一次基线并更新本节数字**，不沿用旧总数。

### 2.1 23 个相对转发头的逐头处置

| 公共头 | 现状（相对转发） | P3 处置 |
|---|---|---|
| `CadCommandExecution.h` | `../../commands/CadCommandExecution.h` | P1 已拆出 `UiCad/CommandIds.h`（纯函数与值枚举，实现留 `UiCad/commands/CommandIds.cpp`，编入 `UiCadCommandIds`）+ 执行走 `ICommandExecutor`；本批删除公共转发头 |
| `Services.h` | `../../src/UI/Services/FileDialogService.h`；另 `UI/Algorithm/AlgorithmApplicationService.h` | 重写为纯聚合头，只 include 各领域公共头；两个实现头删除；`ILaserJobService` 拆到 `UiCad/Laser.h`（见 4.2） |
| `Document.h` | `../../src/UI/Documents/SceneDocument2D.h` | 删除该 include；`IDocumentService/IDocumentChangeStream` 保持纯接口；`SceneDocument2D` 内部化 |
| `Selection.h` | `../../src/UI/Services/SelectionService.h` | 删除该 include；保留 UICommon `ISelectionService`（白名单）；`SelectionService` 内部化 |
| `Safety.h` | `../../src/UI/Safety/EmergencyStopController.h`、`EmergencyStopFeature.h` | 删除两行；`ISafetyService` 保留纯接口；控制器/浮层实现移 `UiCad/src/UI/Safety` 内部 |
| `View.h` | `../../src/UI/Services/ViewportActionHub.h`；`UI/Service/ViewCaptureService.h` | 删除相对转发；`IViewService` 只留接口；`ViewportActionHub` 内部化 |
| `Properties.h` | 仅 `UI/Dlg/PropertyModel.h`（UICommon 公共） | 保留 UICommon 白名单；确保自包含 |
| `Commands.h` | 仅 UICommon 公共头（`UI/Command/*`） | 保留白名单；新增 `ICommandExecutor` 后做自包含探针 |
| `Kit/Properties.h` | 仅 UICommon 公共头 | 保留 Kit 白名单 |
| `Kit/Widgets.h` | 仅 UICommon 公共头（`UI/IconHelper.h` 等） | 保留 Kit 白名单 |
| `Kit/SceneTree.h` | 4 行 `../../../src/UI/Documents/SceneTree*.h` | 把客户/面板需要的值类型（`SceneTreeModel2D/3D`、`SceneTreeRow2D`、`SceneTreeRowMeta2D` 等）提升到 `UiCad/include/UiCad/Kit/SceneTree.h`（或 `UiCad/Kit/SceneTreeTypes.h`）；builder 实现留内部；删除相对转发 |
| `Kit/Render.h` | `../../../src/UI/Render/SceneRefreshCoordinator.h` | 无生产客户引用（仅 AprilX 测试）；删除公共头，`SceneRefreshCoordinator` 留内部；测试改走标准客户端 |
| `Composition/AlgorithmOperationRegistry.h` | `../../../src/Composition/...` | P2 后无客户引用；删除公共头，实现留 `UiCad/src/Composition` |
| `Composition/EditOperationRegistry.h` | 同上 | 同上 |
| `Composition/ImportExportServiceSetup.h` | 同上 | 同上 |
| `Composition/OpRegistryTypes.h` | 同上 | 同上 |
| `Composition/ViewOperationRegistry.h` | 同上 | 同上 |
| `Ports/ApplyingAlgorithmService.h` | `../../../ports/ApplyingAlgorithmService.h` | P1 后仅 UiCad 内部/测试使用；删除公共头，实现留 `UiCad/ports`；`UiCad/ArrayAlgorithm.h` 等公共头只暴露前向声明/值类型 |
| `Ports/DefaultViewportFactory.h` | `../../../ports/DefaultViewportFactory.h` | 客户只经 `IViewService::viewportFactory()` 返回 `CadPorts::IViewportFactory&`；`DefaultViewportFactory` 内部化，删除公共头（多文档每文档视口由 `IMultiDocumentHost` 内部配置） |
| `Ports/RenderViewport2DAdapter.h` | `../../../ports/...` | 内部化；客户只拿 `CadPorts::ICadViewport` |
| `Ports/Viewport3DAdapter.h` | `../../../ports/...` | 内部化 |
| `Ports/Viewport3DServices.h` | `../../../ports/...` | 内部化（AprilX 测试改走 `MultiDocumentCadClient`） |
| `Ports/ViewDisplayState3D.h` | `../../../ports/...` | 内部化 |
| `Ports/DeleteSelected3DResultApplier.h` | `../../../ports/...` | 内部化 |
| `Ports/DrawnEntity2DResultApplier.h` | `../../../ports/...` | 内部化 |
| `Ports/SceneCommand3DResultApplier.h` | `../../../ports/...` | 内部化 |
| `Ports/ICadViewport.h` | `../../../ports/ICadViewport.h` | 保留为公共纯接口头：把 `ICadViewport.h` 实体移入 `UiCad/include/UiCad/Ports/ICadViewport.h`（或 `UiCad/Viewport.h`），删除转发 |
| `Ports/EntityId.h`、`Ports/Image.h` | 已是干净实现 | 保留，纳入全量自包含探针 |
| `Ports/LaserProcess.h` | 干净但含 `Eg::SceneManager`/`LayerManager`（门禁口径 2 处） | 按 4.2 重写，去除 Engine 类型；过渡期见 P0 §3.4 |
| `Ports/CompositionPorts.h`、`Ports/DocumentOperations.h` | 过渡头 | P1 已删除 |

> 新增公共头（P1/P2，不在本表内、也不进入转发表）：`Layers.h`、`Algorithms.h`、`ArrayAlgorithm.h`、`CommandIds.h`、`MultiDocument.h`（`IMultiDocumentHost` + `ISceneBinding`）、`Client/StandardClient.h`、`Client/PanelServices.h`、`Client/SceneTree.h`、`Client/FileDrop.h`、`Client/CommandBridge.h`、`Client/Safety.h`、`Client/MultiDocument.h`（`MultiDocumentCadClient`）、`Client/Laser.h`（`ILaserJobController`）。这些头从落地起即须满足 §3.1 全部门禁规则并纳入全量单头探针；`ArrayAlgorithm.h` 不依赖 `ApplyingAlgorithmService`（P1 §3.8）。

## 3. 门禁改造规格

### 3.1 `UiCad/cmake/CheckPublicHeaders.cmake`

新增/收紧：
- 对每个 `UiCad/include/UiCad/**/*.h`（去掉注释后）匹配 `#include[ \t]*"\.\./` → 直接违规（0 容忍）。
- 匹配 `#include[ \t]*"(UiCad/src|UiCad/ports|UiCad/commands|Main/|UiShell/src)` → 违规。
- `_forbidden` 扩充：`Engine::|Engine2D|Engine3D|IUndoRedoManager|IPersistenceService|ApplicationCompositionRoot|SceneDocument2D|SceneManager|OperationBus|LayerManager|QtLayerManagerBridge|FileDialogService|EmergencyStopController`（注意排除注释；`SceneManager` 等按完整词匹配，避免误伤 `ISceneManager` 之外的接口名——实施时先跑一遍确认白名单外无存量）。
- `Eg::` 上限设为 0：`_eg_allow_caps` 清空（依赖 4.2 完成）。
- `UI/` include 白名单按真实值重写：WP1 先把 `_ui_forward_caps` 从陈旧 11 文件 / 26 行重设为 **7 文件 / 14 行**（`Commands.h=3`、`Properties.h=1`、`Selection.h=1`、`Services.h=1`、`View.h=1`、`Kit/Properties.h=3`、`Kit/Widgets.h=4`），删除 `Document.h`、`Safety.h`、`Kit/SceneTree.h`、`Kit/Render.h` 等不实条目；之后只减不增。`Services.h` 清理后其条目按实际值下调。
- 自包含探针：`UiCad/CMakeLists.txt` 中 `UiCadPublicHeaderProbes` 改为遍历 `include/UiCad/**/*.h` 全部生成单 TU 探针（`#include "UiCad/<rel>"`），不再手写 8 个头。
- 输出统计：`Checked N public headers ... (0 relative, X frozen UICommon forwards, 0 Eg::)`。

### 3.2 `UiShell/cmake/CheckLayers.cmake`

在现有三条规则基础上追加：
- 客户目录（`customers/*`，**仅排除 `tests/`；`_template` 同样适用，不排除**，见 P0 §5）：
  - `#include "UiCad/src/|UiCad/ports/|UiCad/commands/"` → 违规；
  - 读 `customers/*/CMakeLists.txt`，禁止 `target_include_directories` 出现 `UiCad/ports`、`UiCad/commands`、`UiCad/src`、`Main/Src`、`UI/3D/Include`、`UI/3D/Src`、`Main/Src/Stubs`（允许 `UiCad/include`，虽然正常也不需要写，因为 `UiCad` PUBLIC 已传播）；
  - Engine 规则保持 P1 后的零容忍。
- `UiCad` 生产代码（`include/src/ports/commands`，排除 `Test`）：
  - 禁止 `ApplicationCompositionRoot::instance\s*\(`（仅 `src/Composition/**` 例外并登记原因）；
  - 禁止字符串字面量 `April`/`AprilX`（保留现有 `EmergencyStopController.cpp` 旧 QSettings 迁移两行例外）。
- `UiCad/CMakeLists.txt` 静态检查（可选但推荐）：在 configure 阶段断言 `UiCad` 的 `INTERFACE_INCLUDE_DIRECTORIES` 只含 `UiCad/include`；删除失效的 `UiShell/customers/_compat` 私有路径并确认 `Main/Src` 是否仍必要。

### 3.3 `Tools/check_ui_boundaries.py`

- allowlist 随 P1/P2 迁移更新，删除 stale 条目；
- 新增规则（如实现成本低）：`customers/*` 不得出现 `UiCad/src|ports|commands` include；与 `CheckLayers` 重复但保留脚本侧独立校验；
- `--strict` 绿。

## 4. 共享层去客户特例

### 4.1 `BareOperationPolicy` 退出公共 API

- 现状：`UiCad/commands/CadCommandExecution.h` 定义 `enum class BareOperationPolicy { RunMissingThroughBus, RequireHandler }`，注释写明分别是 April/AprilX 旧路径；该头通过 `UiCad/CadCommandExecution.h` 暴露给客户。
- 动作：
  1. 把 `CadCommandExecution.{h,cpp}` 移入内部（`UiCad/src/Commands/` 或保留 `UiCad/commands/` 但不再公共转发）。
  2. 公开执行入口只有 `ICommandExecutor::execute2D/execute3D`；策略内部固定为“检查 handler 存在再运行；缺失时记录 warning 并返回 `handlerPresent=false`”。
  3. 用 `UiTstCadCommandExecution`（C01–C12、A01–A05、X01–X05）与 `tstCommandExecutor` 对照，确认差异只在日志/缺失 handler 的返回值语义；如有行为差异，先在测试中显式固定再删枚举。
  4. 公共头只保留 `UiCad/CommandIds.h` 的纯映射函数。

### 4.2 激光作业从通用 Services 拆为可选能力

- 现状：`Services::laserJobs()` 返回 `ILaserJobService&`，接口在 `UiCad/Ports/LaserProcess.h`，`startJob(const Eg::SceneManager&, const LayerManager*, ...)` 带 Engine 类型（`Eg::` 2 处）。
- 目标：
  ```cpp
  // UiCad/Laser.h（干净公共头）
  namespace CadUi
  {
  struct LaserJobRequest { QString documentId; LaserJobSpec spec; };
  class ILaserJobService
  {
  public:
      virtual ~ILaserJobService() = default;
      virtual bool isAvailable() const = 0;
      virtual bool startJob(const LaserJobRequest& request, QString& error) = 0;
      virtual bool pauseJob(QString& error) = 0;
      virtual bool resumeJob(QString& error) = 0;
      virtual bool abortJob(QString& error) = 0;
      virtual bool isRunning() const = 0;
      virtual bool isPaused() const = 0;
      virtual void requestEmergencyStop() = 0;
  };
  // 预览：按文档 id 取场景，不再暴露 Engine 类型。
  bool compileLaserPreview(const QString& documentId, const LaserJobSpec& spec, QString& error);
  }
  ```
- `Services` 中改为可选能力：`virtual ILaserJobService* laserJobs() = 0;`（未接线返回 `nullptr`），或移到 `Services::capabilities()`；`NullServices` 返回 `nullptr`。
- 实现：`LaserJobService` 通过 `IMultiDocumentHost` 解析 `documentId` 对应的 `SceneManager/LayerManager` 后调用 `ProcessingJobService::startJob`；`requestEmergencyStop` 走 `ISafetyService::triggerEmergencyStop()`。
- 影响：`Ports/LaserProcess.h` 删除或只保留值类型 `LaserJobSpec`；`CheckPublicHeaders` 的 `Eg::` cap 清零；AprilX `CadLaserProcessPort` 传 `documentId` 而非场景指针；P2 `UiCad/Client/Laser.h` 的 `ILaserJobController` 内部同步切换。
- **过渡期（P0 §3.4）**：
  1. 第一步：新增新签名 `startJob(const LaserJobRequest&, QString&)` 与 `compileLaserPreview(const QString& documentId, const LaserJobSpec&, QString&)`，旧签名保留并标 `[[deprecated]]` **一个提交周期**；同步更新 `Services`/`NullServices`/`LaserJobService`/AprilX `CadLaserProcessPort`、`CadLaserJobTransport`/`UiCad/Test`/P2 客户端封装。
  2. 第二步：旧签名调用点清零后，删除旧重载与 `Ports/LaserProcess.h` 中 `Eg::` 前向声明，`CheckPublicHeaders` 的 `Eg::` cap 才置 0。
  3. 过渡期内 `Services::laserJobs()` 的返回类型变更（引用 → 指针）与 `NullServices` 同步完成；`ILaserJobController` 遇空指针时 `isAvailable()` 返回 false。

### 4.3 去掉 `Runtime` 对进程级单例的依赖

- 现状：`UiCad/src/Runtime.cpp` 用 `ApplicationCompositionRoot::instance() != nullptr` 拒绝第二个组合根；`ApplicationCompositionRoot::getSettingsService()` 也有进程级兜底。实测生产调用仅 **1 处**（`Runtime.cpp:40`）+ 定义 1 处（`ApplicationCompositionRoot.cpp:541`），`Runtime.cpp:39` 为注释，无其他生产调用点。
- 动作：
  - 审计 `ApplicationCompositionRoot::instance()` 全部调用点（`grep -rn 'ApplicationCompositionRoot::instance' UiCad Main UI`），生产路径逐一切到 `Runtime` 持有的 root 或显式注入；
  - `Runtime::build()` 的“第二个组合根”判定改为基于自身状态（`Runtime` 已是唯一 owner），删除对 `instance()` 的依赖；
  - 如仍有测试/极早启动兜底需要 `instance()`，只允许留在 `src/Composition/ApplicationCompositionRoot.cpp`，在 `CheckLayers` 登记为唯一例外，公共头与客户层零引用。

### 4.4 品牌/注释/过渡措辞清理

- `UiCad/ports/*` 与 `UiCad/src/*` 中“April 默认……”“AprilUi”“AprilCore”等注释改为中性描述（不改变行为）。
- `EmergencyStopController.cpp` 旧 QSettings 迁移键保留，注释说明历史原因；`CheckLayers` 例外保持两行精确匹配。
- 删除 `UiCad/CMakeLists.txt` 中指向不存在目录的 `UiShell/customers/_compat` include。

## 5. 工作包与任务清单

### WP0 基线（约 0.5 天）

- [ ] 按 P0 §4 固定构建基线：`build/`（April）、`build-aprilx/`（AprilX）、`build-aprilx-off/`（仅改 AprilX CMake/OFF 路径时）；`git status --short` 中既有未提交改动先提交到独立分支或 stash。
- [ ] 记录公共头基线（P1 合入前）并保存到 `Docs/superpowers/plans/2026-12-17-p3-baseline.txt`：
  ```bash
  find UiCad/include/UiCad -name '*.h' | wc -l                              # 38
  grep -rln '#include "\.\./' UiCad/include/UiCad | wc -l                   # 23 个文件
  grep -rn '#include "\.\./' UiCad/include/UiCad | wc -l                    # 27 行（期望值）
  grep -rn 'Eg::' UiCad/include/UiCad | grep -v '^\s*//' | wc -l            # 门禁口径 5（2 文件）
  grep -rn 'ApplicationCompositionRoot::instance' UiCad Main UI             # 1 调用 + 1 定义
  ```
- [ ] 用去注释口径复核 `UI/` 转发真实值 **7 文件 / 14 行**（`Commands.h=3`、`Properties.h=1`、`Selection.h=1`、`Services.h=1`、`View.h=1`、`Kit/Properties.h=3`、`Kit/Widgets.h=4`），与 `CheckPublicHeaders.cmake` 现有 11 文件 / 26 行 cap 对照，记录差异供 WP1 重设。
- [ ] 跑现有门禁（双目录各一次）：`ctest --test-dir build -R '^(UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders)$' --output-on-failure`；`build-aprilx` 同命令。
- [ ] P1 合入后、WP2/WP3 开工前重跑上述基线命令并更新 §2 数字（P1 新增/删除公共头会改变总数与 `Eg::` 计数）。

### WP1 门禁先收紧（棘轮，不改变代码，约 0.5 天，可与 P1/P2 并行）

- [ ] 修改 `UiCad/cmake/CheckPublicHeaders.cmake`：加入 `../` 检测、内部目录检测、扩充禁用词；先把当前 **23 个文件 / 27 行**相对转发登记为 `_relative_forward_caps`（文件数与行数双 cap，只减不增），使门禁在基线上为绿，后续每清理一个删一个。
- [ ] 同步把 `_ui_forward_caps` 从陈旧 11 文件 / 26 行重设为真实 **7 文件 / 14 行**（见 §2），删掉不实条目。
- [ ] 修改 `UiCad/CMakeLists.txt`：`UiCadPublicHeaderProbes` 改为全量遍历公共头生成探针（当前若失败的头先登记为豁免清单，只减不增）；P1/P2 新增公共头（`Layers.h`、`Algorithms.h`、`ArrayAlgorithm.h`、`CommandIds.h`、`MultiDocument.h`、`Client/*.h`）自动纳入。
- [ ] 修改 `UiShell/cmake/CheckLayers.cmake`：加入客户内部路径 include 检查、客户 CMake include dir 检查、`ApplicationCompositionRoot::instance` 检查；对现有命中先以只减不增白名单冻结，并写明每条 owner/迁移任务；`_template` 不排除。
- [ ] 确认 `UiCad` 的 `INTERFACE_INCLUDE_DIRECTORIES` 只含 `UiCad/include`（configure 断言）。
- [ ] 双客户 configure + 门禁绿。

### WP2 公共头清理第一波：领域契约（约 1.5 天）

- [ ] `Services.h`：删除 `UI/Algorithm/AlgorithmApplicationService.h` 与 `../../src/UI/Services/FileDialogService.h`；按域 include 公共头（`Commands.h`、`Document.h`、`Edit.h`、`Files.h`、`Layers.h`、`Properties.h`、`Safety.h`、`Selection.h`、`View.h`、`Laser.h`、`Client/*.h` 中需要的契约）；`Services::laserJobs()` 改指针。
- [ ] `Document.h`：删除 `SceneDocument2D.h` 转发；确认仅剩 `IDocumentService/IDocumentChangeStream` 与值类型。
- [ ] `Selection.h`：删除 `SelectionService.h` 转发；保留 UICommon `ISelectionService` 与 `ISelectionEvents`。
- [ ] `Safety.h`：删除两个 Safety 实现转发；`ISafetyService` 自包含。
- [ ] `View.h`：删除 `ViewportActionHub.h` 与 `ViewCaptureService.h`（如仍需后者，确认它是 UICommon 公共头并纳入白名单）；补 `QPoint` 前向/包含，保证自包含。
- [ ] `Commands.h`：只保留 UICommon 公共头与 `ICommandExecutor` 声明；`CadCommandExecution.h` 转发删除，新增 `UiCad/CommandIds.h` 纯映射头。
- [ ] `Kit/SceneTree.h`：把面板需要的模型/行元数据类型移到 `UiCad/include/UiCad/Kit/`（值类型 + 必要的前向声明），builder 实现留 `UiCad/src/UI/Documents`；删除 4 行相对转发。
- [ ] `Kit/Render.h`：删除（仅测试引用）；测试改用 `StandardCadClient`/`IMultiDocumentHost` 或 `UiCad/src/UI/Render` 内部测试 include。
- [ ] 全量公共头探针通过；更新 `CheckPublicHeaders` 的 `_ui_forward_caps`（只减不增）。

### WP3 公共头清理第二波：内部转发头下线（约 1.5 天，依赖 P2）

- [ ] `Composition/*.h` 5 个头：删除公共转发，实现保留 `UiCad/src/Composition/`；确认 `grep -rn 'UiCad/Composition/' UiShell/customers UiCad/src` 仅剩内部 include。
- [ ] `Ports/` 下 9 个实现转发头（`ApplyingAlgorithmService`、`DefaultViewportFactory`、`RenderViewport2DAdapter`、`Viewport3DAdapter`、`Viewport3DServices`、`ViewDisplayState3D`、`DeleteSelected3DResultApplier`、`DrawnEntity2DResultApplier`、`SceneCommand3DResultApplier`）：删除公共头，文件移到 `UiCad/src/Ports/`（或保留 `UiCad/ports/` 作为内部目录，从公共 include 路径移除）；更新内部 include 路径。
- [ ] `Ports/ICadViewport.h`：把实体头移入公共路径（或合并到 `UiCad/View.h`/`UiCad/Viewport.h`），删除 `../../../ports/` 转发；`ICadViewport/IViewportFactory` 保持纯接口。
- [ ] 删除 `UiCad/include/UiCad/Ports/CompositionPorts.h` 的残留引用（P1 已删文件，本步确认 `CheckPublicHeaders` 的 `_eg_allow_caps` 中对应项移除）。
- [ ] `CheckPublicHeaders`：`_relative_forward_caps` 清空；`_ui_forward_caps` 收敛到 Kit + 领域白名单实际值；`Eg::` cap 置 0。
- [ ] 双客户构建 + 全量公共头探针通过。

### WP4 去客户特例（约 1.5 天）

- [ ] `BareOperationPolicy`：`CadCommandExecution.h` 移入 `UiCad/src/Commands/`；`ICommandExecutor` 实现固定单策略；更新 `UiCad/Test` 与 `UiTstCadCommandExecution` 期望；`grep -rn 'BareOperationPolicy' UiCad/include UiShell/customers` 为空。
- [x] 激光（按 P0 §3.4 过渡期，分两次提交）：
  - [x] 第一步：新增 `UiCad/Laser.h`；加新签名 `startJob(const LaserJobRequest&, QString&)` 与 `compileLaserPreview(const QString& documentId, const LaserJobSpec&, QString&)`，旧签名保留并标 `[[deprecated]]`；`Services::laserJobs()` 改返回指针（同步 `NullServices`）；`LaserJobService` 内部经 `IMultiDocumentHost` 解析场景；AprilX `CadLaserProcessPort`/`CadLaserJobTransport`、P2 `UiCad/Client/Laser.h`、`UiCad/Test` 同步切换；本步 `Eg::` cap 暂不置 0。
  - [x] 第二步（一个提交周期后）：确认旧签名调用点清零，删除旧重载与 `Ports/LaserProcess.h` 中 Engine 前向声明；`CheckPublicHeaders` 的 `Eg::` cap 置 0。
  - 执行记录（2026-12-21）：按用户决定一次提交到 cap→0（无 `[[deprecated]]` 过渡期）；公共头 `UiCad/Laser.h`，`UiCad/Ports/LaserProcess.h` 已删除；`MultiDocService` 按 documentId 解析场景/图层（B2 的 `void*` 类型擦除代价同步消除）；`CheckPublicHeaders` 的 `Ports/LaserProcess.h` 内部类型 cap 与 `Eg::` cap 一并删除。
- [ ] `Runtime` 去单例：审计并替换 `ApplicationCompositionRoot::instance()` 调用；删除 `Runtime.cpp` 的 foreign-root 判定；`CheckLayers` 加规则并只留 `src/Composition/ApplicationCompositionRoot.cpp` 例外（若仍需）。
- [ ] 清理注释/失效 include 路径（`_compat`）；`UiCad/ports/*`、`UiCad/src/*` 中“April 默认……”等措辞改中性；`Document.h:13`、`Ports/EntityId.h:9,10,14` 4 行 `Eg::` 注释顺手改中性（使裸文本 grep 也为 0）；`CheckLayers` 的 April 字符串规则复扫，确认只剩旧 QSettings 迁移两行。
- [ ] 门禁全绿；`UiCad` 单测与 `UiTst*`、`AprilX*` 通过。

### WP5 客户 CMake 与边界收口（约 0.5 天）

- [ ] 核对 `April/CMakeLists.txt`、`AprilX/CMakeLists.txt`、`AprilXSceneDomainTests`、`UiAprilTestSupport`：删除所有 `UiCad/ports`、`UiCad/commands`、`UiCad/src`、`Main/Src`、`UI/3D/Include`、`UI/3D/Src`、`Main/Src/Stubs` 的 `target_include_directories`；确认客户只靠 `UiCad` 的 PUBLIC include（`UiCad/include`）与 Qt/UI2D/UICommon 公共头编译；AprilX `APRILX_WITH_CAD_APPLICATION=OFF` 分支只链接 `UiCadCommandIds`，不再编译 `UiCad/commands/CadCommandExecution.cpp`（见 P0 §3.3）。
- [ ] 客户测试若需要 UiCad 内部头，改为链接 `UiCad` 公共 API；确实无法避免的测试改为 UiCad 内部测试目标（放 `UiCad/Test`），不放客户目录。
- [ ] 更新 `Tools/ui_boundary_allowlist.txt`，`python3 Tools/check_ui_boundaries.py --strict` 绿。
- [ ] 复核 `UiCad/CMakeLists.txt` PRIVATE include 清单：删除 `_compat`；确认 `Main/Src` 仅用于 CadApplication 公共头或删除改由 `CadApplication` PUBLIC 传播。

### WP6 文档与最终验收（约 0.5 天）

- [ ] 更新 `Docs/架构/UI算法分离与客户定制指南.md`、`UiShell/MIGRATION.md`、`UiCad/README.md`：公共头三层分类（领域契约/Kit/Client）、新增客户步骤、允许的 UICommon 依赖清单、门禁规则说明。
- [ ] 输出前后指标到 `Docs/superpowers/plans/2026-12-17-p3-result.md`：
  - 公共头 `../`：**23 文件 / 27 行 → 0**；`Eg::`：门禁口径 2 文件 5 处 → 0（裸文本 4 行注释一并清零）；`UI/` 白名单：7 文件 / 14 行 → 清理后实际值（只减不增）；
  - 客户 CMake 内部 include 目录：全部移除；
  - `BareOperationPolicy` 公共引用：0；`ApplicationCompositionRoot::instance` 生产引用：1 处调用 → 0（或仅登记例外）。
- [ ] 最终验证（固定 P0 §4 构建目录）：
  ```bash
  # 双客户门禁 + 测试
  ctest --test-dir build -R '^(UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders|UiTst|UiCad_)' --output-on-failure
  ctest --test-dir build-aprilx -R '^(UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders|UiCad_|AprilX(Logic|SceneDomain))' --output-on-failure
  # 模板客户（若 P2 已落地）
  bash Tools/check-new-customer.sh
  # 结构断言
  test -z "$(grep -rn '#include "\.\./' UiCad/include/UiCad)"
  test -z "$(grep -rn 'Eg::' UiCad/include/UiCad)"          # WP4 已清理 4 行注释；否则以 CheckPublicHeaders 门禁口径为准
  test -z "$(grep -rn 'BareOperationPolicy' UiCad/include UiShell/customers)"
  test -z "$(grep -rn 'UiCad/\(src\|ports\|commands\)' UiShell/customers --include='*.h' --include='*.cpp' --include='CMakeLists.txt')"
  python3 Tools/check_ui_boundaries.py --strict
  ```

## 6. 风险与回滚

| 风险 | 缓解 |
|---|---|
| 公共头拆分导致客户/测试大量 include 失败 | WP1 先建立只减不增的棘轮基线；WP2/WP3 每删一个转发头立即双客户构建；客户测试需要内部头时移入 `UiCad/Test` |
| `Kit/SceneTree.h` 类型提升改变面板 ABI/命名空间 | 只移动值类型并保留原名/命名空间（或 using 别名）；Widgets 面板代码尽量零改动，先编译 April 面板目标验证 |
| 激光接口去 Engine 化影响 AprilX 作业/预览 | 按 P0 §3.4 两步走：先加 `LaserJobRequest` 重载与 `compileLaserPreview(documentId, ...)`，旧签名标 `[[deprecated]]` 保留一个提交周期；同步 AprilX 端口/测试/P2 客户端后删旧签名，再置 `Eg::` cap 0 |
| 去 `instance()` 影响早期启动/设置兜底 | 审计所有调用点；极早启动场景（如许可/设置）改用 `Runtime` 注入或显式传入 root；测试路径保留显式构造 |
| 门禁新规则误报存量代码（`SceneManager` 等词出现在注释/接口名） | 只对去注释后的 include/标识符做完整词匹配；先以只减不增白名单跑通，再逐项清理并删除白名单 |
| 一次提交过大 | WP 分提交：WP1 门禁 → WP2 领域头 → WP3 内部转发头 → WP4 去特例 → WP5 客户 CMake；每个 WP 双客户构建通过 |

回滚：各 WP 独立 commit；WP1 的棘轮规则可先合入（只冻结不收紧），清理类 WP 回滚不影响已合入的门禁基线。
