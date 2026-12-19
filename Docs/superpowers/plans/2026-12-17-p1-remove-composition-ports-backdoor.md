# P1：拆掉 CompositionPorts 后门，客户 Engine 依赖归零

- 日期：2026-12-17
- 状态：待执行（建议先于 P2、P3 合入）
- 范围：`UiCad` 服务面与内部实现、`customers/April`、`customers/AprilX`、`UiShell/cmake/CheckLayers.cmake`、相关测试
- 关联：
  - `Docs/superpowers/plans/2026-12-17-p0-coordination-and-baseline.md`（口径、基线、权威接口、构建基线，先读）
  - `Docs/superpowers/specs/2026-12-14-uicad-shared-ui-layer-design.md` §6.1 规则 3/5、§8.1
  - `Docs/superpowers/plans/2026-12-17-p2-standard-cad-client-layer.md`
  - `Docs/superpowers/plans/2026-12-17-p3-public-contract-and-gates.md`
- 前置：无。工作区有未提交改动（`UiCad/src/UI/Render/SceneRefreshCoordinator.*` 等），开工前先提交或 stash，不要混入本批提交。验证基线固定用 `build/`（April）与 `build-aprilx/`（AprilX），见协调文档 §4。

## 1. 目标与完成定义（DoD）

1. `UiCad/include/UiCad/Ports/CompositionPorts.h` 删除；`UiCad/src/Services/CompositionPorts.h` 删除；`CadServices` 不再实现 `CompositionPorts`。
2. `UiShell/customers/**` 生产代码（不含 `tests/`）中 `#include "Engine.../Engine2D/Engine3D/FileIO/CAM/Hardware` 数量为 **0**。
3. `UiShell/cmake/CheckLayers.cmake` 中 `_customer_engine_debt` 与 `_customer_engine_debt_caps` 整段删除；客户目录 Engine 规则改为 `Engine|Engine2D|Engine3D|EngineCommon|FileIO|CAM|Hardware` 全部零容忍。
4. 两个客户都能构建；`UiLayerCheck`、`UiBoundaryCheck`、`UiProfileCheck`、`UiCadPublicHeaders` 全绿；`UiTst*`、`UiCad_tst*`、`AprilXLogic`、`AprilXSceneDomain` 现有用例通过。
5. 行为不变：2D/3D 命令路由、导入导出、拖放导入、场景树、属性/图层面板、急停浮层、阵列算法、AprilX 多文档视口与激光命令与迁移前一致。

## 2. 现状基线（2026-12-17 实测）

### 2.1 后门：CompositionPorts 20 个方法

位置：`UiCad/include/UiCad/Ports/CompositionPorts.h`，实现：`UiCad/src/Services/CadServices.{h,cpp}`。
客户侧：**16 个文件、34 处引用、11 处 `dynamic_cast<CadUi::CompositionPorts*>`**。

| 方法 | 主要调用点 | 目标替代 |
|---|---|---|
| `document2D()` | April `CompositionRoot.cpp:264`；AprilX `CadComposition.cpp:43` | 视口工厂由 UiCad 自己配置（见 3.2） |
| `operationBus2D()` | April `CompositionRoot.cpp:265,291,320`、`CustomerModule.cpp:128,169`；AprilX `CadComposition.cpp:45` | `ICommandExecutor` + UiCad 内部配置工厂 |
| `selectionService()` | April `CompositionRoot.cpp:266`、`CompositionRootAdapter.cpp:335`；AprilX `CadComposition.cpp:50` | 已有 `Services::selection()`（同一 `::ISelectionService` 接口） |
| `sceneManager2D()` | April `CustomerModule.cpp:130`、`FileDropHandler.cpp:219,280` | `IDocumentService` / `ICommandExecutor` / UiCad 拖放模块 |
| `sceneEditService2D()` | April `CompositionRoot.cpp:73`、`CustomerModule.cpp:372`、`CompositionRootAdapter.cpp:152,309`、`SceneTreeBinding.cpp:57,206`、`SceneTreeDataSource.cpp:280` | `IPropertyTarget`、`ISceneTreeService`、阵列算法模块 |
| `layerManager()` | April `CompositionRoot.cpp:75,267`、`FileDropHandler.cpp:281`、`SceneTreeDataSource.cpp:282`、`CompositionRootAdapter.cpp:315-334`、`SceneTreeBinding.cpp:61`；AprilX `CadComposition.cpp:51` | `ILayerService`（新） |
| `layerEditService()` | April `CompositionRootAdapter.cpp:351,357` | `ILayerService`（新） |
| `layerManagerBridge()` | April `CompositionRoot.cpp:268`、`CustomerModule.cpp:129`、`CompositionRootAdapter.cpp:320-360`；AprilX `CadComposition.cpp:52` | `ILayerService`（新） |
| `viewportActionHub()` | April `CompositionRoot.cpp:209,271`；AprilX `CadComposition.cpp:54,58`、`CadDocumentViewportFactory.cpp:113,145` | `IViewService::handleAction/isToggleEnabled` + UiCad 内部配置工厂 |
| `clipboard2D()` | April `CompositionRoot.cpp:64`；AprilX `CadComposition.cpp:57` | `ICommandExecutor::snapshot2D()` / `IClipboardService` |
| `importService()` | April `CompositionRoot.cpp:292-306`、`FileDropHandler.cpp:128,179,249` | `IImportExport`（扩展） |
| `emergencyStopController()` | April `CustomerModule.cpp:168`；AprilX `CadLaserProcessPort.cpp:206` | `ISafetyService`（扩展） |
| `sceneManager3D()` | April `CompositionRoot.cpp:273` | UiCad 内部配置工厂；3D 场景树由 UiCad 场景树模块持有 |
| `setImportWorkbenchSwitchCallback()` | April `CustomerModule.cpp:354` | `IImportExport::setPostImportCallbacks`（新） |
| `setImportViewportFitCallback()` | April `CustomerModule.cpp:362` | 同上 |
| `setWorkbenchIdProvider()` | April `CompositionRoot.cpp:349`、`CustomerModule.cpp:104`；AprilX `CadComposition.cpp:74`、`CustomerModule.cpp:149` | `IViewService::setWorkbenchIdProvider`（新） |
| `unitManager()` | AprilX `CadComposition.cpp:69` | 多文档宿主内部持有；`DocumentOperationBindings` 下沉 UiCad |
| `captureService()` | AprilX `CadComposition.cpp:70` | 同上 |
| `importDispatcher()` | AprilX `CadComposition.cpp:71` | 同上 |
| `exportDispatcher()` | AprilX `CadComposition.cpp:72` | 同上 |

`dynamic_cast` 11 处：April `CompositionRoot.cpp`(4)、`FileDropHandler.cpp`(1)、`SceneTreeDataSource.cpp`(1)、`CompositionRootAdapter.cpp`(1)、`SceneTreeBinding.cpp`(1)；AprilX `CadComposition.cpp`(1)、`CadSceneBindingPort.cpp`(1)、`CadLaserProcessPort.cpp`(1)。

### 2.2 客户 Engine2D/3D 直接 include：12 个文件 / 51 条

| 文件 | 条数 | 处置 |
|---|---:|---|
| `April/CompositionRoot.cpp` | 6 | 拆薄，Engine 部分进 UiCad（见 WP2） |
| `April/algorithm/ArrayAlgorithmSlice.cpp` | 4 | 整体迁入 `UiCad/src/Algorithms/Array/` |
| `April/algorithm/ArrayAlgorithmSlice.h` | 3 | 同上 |
| `April/algorithm/ArrayRevisionSource.h` | 1 | 同上 |
| `April/ports/CommandStateBridge.cpp` | 1 | 迁入 `UiCad/src/Client/CommandState/` |
| `April/ports/CompositionRootAdapter.cpp` | 6 | 迁入 `UiCad/src/Client/StandardPanelAdapters/` |
| `April/ports/FileDropHandler.cpp` | 4 | 迁入 `UiCad/src/Client/FileDrop/` |
| `April/ports/SceneTreeBinding.cpp` | 5 | 迁入 `UiCad/src/Client/SceneTree/` |
| `April/ports/SceneTreeDataSource.cpp` | 5 | 同上 |
| `AprilX/ports/CadSceneBindingPort.cpp` | 6 | 迁入 `UiCad/src/Client/SceneBinding/` |
| `AprilX/ports/DocumentOperationBindings.cpp` | 2 | 迁入 `UiCad/src/MultiDoc/` |
| `AprilX/ports/DocumentSceneStore.cpp` | 8 | 迁入 `UiCad/src/MultiDoc/` |

## 3. 目标服务面（全部为干净公共头：无 `../` 相对 include、无 Engine 类型）

新增/扩展的公共头都只依赖 Qt、`UiShell/Contract/*` 和 `UI/Common/Include/UI` 的窄接口；实现放 `UiCad/src/Services/`，允许内部 include Engine。

### 3.1 `UiCad/Commands.h` 追加 `ICommandExecutor`

```cpp
namespace CadUi
{
class ICommandExecutor
{
public:
    virtual ~ICommandExecutor() = default;

    // 2D/3D 命令统一入口：不再向客户暴露 OperationBus / OperationBus3D。
    virtual CadCommandResult execute2D(const QString& commandId, const QVariantMap& params) = 0;
    virtual bool has2DHandler(const QString& commandId) const = 0;
    virtual bool isKnownCommand(const QString& commandId) const = 0;
    virtual CommandUiSnapshotBase snapshot2D() const = 0;

#if BUILD_UI3D
    virtual CadCommandResult execute3D(const QString& commandId, const QVariantMap& params) = 0;
    virtual bool has3DHandler(const QString& commandId) const = 0;
    virtual CommandUiSnapshot3D snapshot3D() const = 0;
#endif

    // 工具栏工具命令落到当前视口；客户只需注入“怎么激活工具”这一个回调。
    using ActiveToolHandler = std::function<bool(const QString& toolName)>;
    virtual void setActiveToolHandler(ActiveToolHandler handler) = 0;
};
}
```

`Services` 增加 `virtual ICommandExecutor& commandExecutor() = 0;`。
`BareOperationPolicy` 不再出现在公共签名里：执行器内部统一为“先检查 handler，缺失记录 warning 且不调用 bus”，保留原 April/AprilX 的可观测行为（用 `UiTstCadCommandExecution` 的 C01–C12/A01–A05/X01–X05 对照验证）。

### 3.2 `UiCad/View.h` 扩展 `IViewService`

```cpp
class IViewService
{
public:
    virtual void refresh(int documentId) = 0;
    virtual void applyView(const ViewRequest& request) = 0;

    // 由 Runtime 创建并配置好（文档/总线/选择/图层/动作中枢/3D 场景），客户不再逐项注入。
    virtual CadPorts::IViewportFactory& viewportFactory() = 0;

    virtual void setContextMenuHandler2D(std::function<void(const QPoint&)> handler) = 0;
    virtual void setContextMenuHandler3D(std::function<void(const QPoint&)> handler) = 0;
    virtual void setWorkbenchIdProvider(std::function<QString()> provider) = 0;

    // grid_visible / snap_enabled / ortho_mode / angle_snap 等开关态。
    virtual bool isToggleEnabled(const QString& toggle) const = 0;
    // zoom_in / zoom_out / fit / reset / pan 等视图动作。
    virtual void handleAction(const QString& action) = 0;
};
```

`Runtime::build()` 内创建 `DefaultViewportFactory`，从 `ApplicationCompositionRoot` 取 `document2D/operationBus/selectionService/layerManager/layerManagerBridge/viewportActionHub/sceneManager3D` 一次配置完成；`CadServices::ViewAdapter` 持有并返回它。

### 3.3 新头 `UiCad/Layers.h`：`ILayerService`

```cpp
class ILayerService
{
public:
    virtual ~ILayerService() = default;
    virtual QObject* changeNotifier() = 0;
    virtual int currentLayerId() const = 0;
    virtual bool setCurrentLayer(int layerId) = 0;
    // 无选中：选中该层全部图元；有选中：把选中图元移动到该层。
    virtual bool applyLayerActivation(int layerId) = 0;
    virtual void openLayerManager(QWidget* parent) = 0;
};
```

配套 `UiCad/Kit/Layers.h`：`QWidget* createLayerColorBar(QWidget* parent, Services& services)`，内部构造 UI2D `RightToolBar` 并完成 `setLayerManager(...)` 与信号到 `ILayerService` 的连接；April `PanelFactory` 只调用该工厂。

### 3.4 `UiCad/Properties.h` / `UiCad/Selection.h`

- `IPropertyTarget` 增加 `virtual std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList& ids) = 0;`（实现用 `EntityPropertyEditSession2D`）。
- `UiCad/Selection.h` 增加 `ISelectionEvents`：
  - `std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler)`；
  - `void notifySelectionChanged()`（3D 视口选择变化由客户上报；2D 由 UiCad 内部观察 `SceneNotifier` 扇出）。
  - `Services` 增加 `virtual ISelectionEvents& selectionEvents() = 0;`。

### 3.5 `UiCad/Files.h` 扩展 `IImportExport`

```cpp
struct FileImportOptions { bool importAsNewDocument = false; bool autoFit = true; };

class IImportExport
{
public:
    virtual ImportResult importFiles(const QStringList& files) = 0;
    virtual QStringList importableExtensions(const QString& workbenchId) const = 0;
    virtual ImportResult importFile(const QString& path, const FileImportOptions& options) = 0;
    // 拖放图片：插入当前场景并归入当前图层（原 FileDropHandler::importImage）。
    virtual ImportResult importImageAt(const QString& path, double worldX, double worldY) = 0;
    // file.import_* 命令：文件对话框 + 导入；返回 true 表示命令已处理（含用户取消）。
    virtual bool dispatchImportCommand(const QString& commandId, QWidget* parent) = 0;
    using WorkbenchSwitchCallback = std::function<void(const QString& workbenchId)>;
    using ViewportFitCallback = std::function<void()>;
    virtual void setPostImportCallbacks(WorkbenchSwitchCallback onSwitch, ViewportFitCallback onFit) = 0;
};
```

### 3.6 `UiCad/Safety.h`

- 删除 `../../src/UI/Safety/*` 转发。
- `ISafetyService` 增加 `void triggerEmergencyStop()`、`bool isAvailable() const`、`QObject* stateNotifier()`（或 `subscribeChanged(std::function<void(bool)>)`），供急停浮层绑定与 `CadLaserProcessPort` 使用，不再返回 `EmergencyStopController*`。

### 3.7 `UiCad/MultiDocument.h`（新，服务 AprilX 多文档，P2 原样提升为标准客户端 API）

职责一分为二，**P1 就按此分工落地，P2 不再包第二套接口**：

```cpp
struct DocumentViewportCallbacks
{
    std::function<void(double, double)> onCursor2D;
    std::function<void(double, double, double, bool)> onCursor3D;
    std::function<void(const QString& toolName)> onActiveToolChanged;
};

struct DocumentLifecycleCallbacks
{
    std::function<void(const QString& documentId)> contextCreated;
    std::function<void(const QString& documentId)> context3DReady;
    std::function<void(const QString& documentId)> contextReleasing;
    std::function<void(const QString& documentId)> activeChanged;
};

// 生命周期与执行：文档、视口、命令、导入导出。
class IMultiDocumentHost
{
public:
    virtual ~IMultiDocumentHost() = default;
    virtual QString createDocument() = 0;
    virtual bool closeDocument(const QString& documentId) = 0;
    virtual QStringList documentIds() const = 0;
    virtual QString activeDocumentId() const = 0;
    virtual bool activateDocument(const QString& documentId) = 0;
    virtual bool isThreeD(const QString& documentId) const = 0;
    virtual bool setThreeD(const QString& documentId, bool threeD) = 0;

    virtual QWidget* createViewport(const QString& documentId, QWidget* parent,
                                    const DocumentViewportCallbacks& callbacks) = 0;
    virtual void destroyViewport(const QString& documentId, QWidget* viewport) = 0;
    virtual CadPorts::ICadViewport* viewportForDocument(const QString& documentId) const = 0;
    virtual void activateViewport(const QString& documentId) = 0;

    virtual bool importFile(const QString& documentId, const QString& path, QString* error) = 0;
    virtual void exportFile(const QString& documentId, const DocumentExportRequest& request,
                            std::function<void(bool, const QString&)> completion) = 0;
    virtual CadCommandResult executeCommand(const QString& documentId, const QString& commandId,
                                            const QVariantMap& params) = 0;

    virtual void setLifecycleCallbacks(DocumentLifecycleCallbacks callbacks) = 0;
};

// 展示/属性/选择读写：QML 场景树、属性面板、选择同步。
class ISceneBinding
{
public:
    virtual ~ISceneBinding() = default;
    using ChangeHandler = std::function<void()>;
    virtual void setChangeHandler(ChangeHandler handler) = 0;
    virtual void refresh() = 0;

    virtual QVariantList sceneItems(const QString& documentId) const = 0;
    virtual QVariantList propertyItems(const QString& documentId) const = 0;
    virtual int selectedCount(const QString& documentId) const = 0;
    virtual QString selectionSummary(const QString& documentId) const = 0;

    virtual bool select(const QString& documentId, const QString& entityId, bool additive) = 0;
    virtual bool setVisible(const QString& documentId, const QString& entityId, bool visible) = 0;
    virtual bool setLocked(const QString& documentId, const QString& entityId, bool locked) = 0;
    virtual bool rename(const QString& documentId, const QString& entityId, const QString& name) = 0;
    virtual bool setProperty(const QString& documentId, const QString& name, const QVariant& value) = 0;
};
```

实现放 `UiCad/src/MultiDoc/`：`MultiDocumentHost`（生命周期/视口/命令/导入导出）与 `SceneBindingService`（即 P1 从 `CadSceneBindingPort` 迁入的通用实现）。`Services` 增加 `multiDocument()` 与 `sceneBinding()` 两个访问器（NullServices 返回空实现）。客户只拿这两个接口。

### 3.8 `UiCad/Algorithms.h`、`UiCad/ArrayAlgorithm.h` 与 `UiCad/CommandIds.h`

- `UiCad/Algorithms.h`：干净公共头，定义 `IAlgorithmHost`，由 `Services::algorithms()` 提供：
  ```cpp
  class IAlgorithmHost
  {
  public:
      virtual ~IAlgorithmHost() = default;
      virtual AA::IAlgorithmService& service() = 0;
      virtual AA::AlgorithmCatalog& catalog() = 0;
      virtual bool registerCompute(const QString& algorithmId,
                                   std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)> compute) = 0;
      virtual void setResultApplier(const QString& algorithmId, AA::IResultApplier* applier) = 0;
      virtual void setDocumentRevisionSource(const QString& algorithmId, AA::IDocumentRevisionSource* source) = 0;
      virtual void setCallbackGuard(QObject* guard) = 0;
  };
  ```
  内部实现 `AlgorithmHost` 包装 `CadPorts::ApplyingAlgorithmService` 与 `AA::AlgorithmCatalog`；客户不再 `new ApplyingAlgorithmService`，`Ports/ApplyingAlgorithmService.h` 可以按 P3 计划内部化而不影响公共头。
- `UiCad/ArrayAlgorithm.h`：只依赖 `Services&`、`AA::IShellRuntime*`、`QWidget*`、`QJsonObject` 等公开类型，**不出现 `CadPorts::ApplyingAlgorithmService`**：
  ```cpp
  namespace CadUi
  {
  using ArrayCommandHook = std::function<bool(const QString& commandId, const QVariantMap& params,
                                              std::function<void(const QJsonObject&)> submit,
                                              QWidget* dialogParent)>;
  class ArrayAlgorithmRegistration
  {
  public:
      virtual ~ArrayAlgorithmRegistration() = default;
      virtual bool attach(Services& services, AA::IShellRuntime* shell, QWidget* dialogParent,
                          ArrayCommandHook commandHook) = 0;
  };
  std::unique_ptr<ArrayAlgorithmRegistration> createArrayAlgorithm();
  }
  ```
- `UiCad/CommandIds.h`：纯映射函数（`toolNameForCommandId`、`commandIdForToolName`、`isImportCommand`、`findImportCommandSpec` 等），无 Engine/Qt Widgets 依赖；实现 `UiCad/commands/CommandIds.cpp` 编入轻量 STATIC 目标 `UiCadCommandIds`，供 AprilX `APRILX_WITH_CAD_APPLICATION=OFF` 分支链接，不再直接编译 `UiCad/commands/CadCommandExecution.cpp`。

## 4. 工作包与任务清单

### WP0 基线冻结（先做，约 0.5 天）

- [ ] 按 P0 §4 固定构建基线：`build/`（April）、`build-aprilx/`（AprilX）、`build-aprilx-off/`（AprilX OFF，仅改 OFF 路径时跑）；`git status --short` 中既有未提交改动（`SceneRefreshCoordinator.*`、`ViewportRefreshRegressionTests.cpp`、`UiEngineAccessRatchet.cmake` 等）先提交到独立分支或 stash，P1 提交不得混入。
- [ ] 记录基线：`grep -rn 'CompositionPorts' UiShell/customers UiCad`；`grep -rnE '#include\s*"Engine(2D|3D)?/' UiShell/customers --include='*.h' --include='*.cpp' | grep -v /tests/`；保存输出到 `Docs/superpowers/plans/2026-12-17-p1-baseline.txt`。
- [ ] 跑通现有门禁与测试，确认起点全绿：
  ```bash
  ctest --test-dir build -R '^(UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders|UiTstCadCommandExecution)$' --output-on-failure
  ctest --test-dir build-aprilx -R '^(UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders|AprilXLogic|AprilXSceneDomain)$' --output-on-failure
  ```
- [ ] 新增回归用例（先在旧实现上绿，再迁移）：
  - `UiCad/Test/tstCommandExecutor.cpp`：2D 命令已注册/未注册/缺失 handler、3D 命令分派、`snapshot2D` 的 selection/clipboard/undo/lock 字段。
  - `UiCad/Test/tstImportExportService.cpp`：`importableExtensions`、`importFile`、`dispatchImportCommand` 取消路径。
  - `UiCad/Test/tstLayerService.cpp`：`applyLayerActivation` 无选中/有选中两条分支。

### WP1 新增契约与服务实现（只加不改，约 2 天）

- [ ] `UiCad/include/UiCad/Commands.h`：加入 `ICommandExecutor` 与 `Services::commandExecutor()`；`Services.h` 同步声明。
- [ ] `UiCad/src/Services/CommandExecutor.{h,cpp}`：包装组合根的 `OperationBus/OperationBus3D/CommandCatalog/CommandCatalog3D`；把 April `CompositionRoot.cpp` 的 `capture2DSnapshot` 与 3D snapshot 逻辑原样搬入；工具命令注册逻辑从 April `DrawToolSwitchRegistry.cpp` 搬入，激活动作走 `ActiveToolHandler`。
- [ ] `UiCad/include/UiCad/View.h` + `UiCad/src/Services/ViewAdapter.{h,cpp}`：加入 `viewportFactory()`、上下文菜单/工作台 id 注入、`isToggleEnabled`、`handleAction`；`CadServices` 构造时创建并配置 `DefaultViewportFactory`。
- [ ] `UiCad/include/UiCad/Layers.h` + `UiCad/src/Services/LayerService.{h,cpp}`：实现 3.3；`UiCad/Kit/Layers.h/.cpp` 提供 `createLayerColorBar`。
- [ ] `UiCad/include/UiCad/Properties.h` + `PropertyTarget`：加入 `createEditTarget`。
- [ ] `UiCad/include/UiCad/Selection.h` + `UiCad/src/Services/SelectionEvents.{h,cpp}`：2D `SceneNotifier` 观察者 + 订阅表 + `notifySelectionChanged`。
- [ ] `UiCad/include/UiCad/Files.h` + `UiCad/src/Services/FilesAdapter.{h,cpp}`：实现 3.5；`importImageAt` 逻辑从 April `FileDropHandler.cpp` 搬入。
- [ ] `UiCad/include/UiCad/Safety.h` + `SafetyAdapter`：实现 3.6；把 April `EmergencyStopOverlay`/`EmergencyStopShellBinding` 的控制器/总线依赖改走 `ISafetyService`。
- [ ] `UiCad/include/UiCad/MultiDocument.h` + `UiCad/src/MultiDoc/`：
  - [ ] `DocumentSceneStore.{h,cpp}`（从 AprilX 迁入，构造参数改为 `ApplicationCompositionRoot&` 或内部共享服务句柄，删除 `DocumentSharedServices` 公开暴露）。
  - [ ] `OperationBindings.{h,cpp}`（从 AprilX `DocumentOperationBindings.*` 迁入）。
  - [ ] `DocumentViewportFactory.{h,cpp}`（从 AprilX `CadDocumentViewportFactory.*` 迁入核心，回调通过 `DocumentViewportCallbacks` 注入）。
  - [ ] `MultiDocumentHost.{h,cpp}` 实现 §3.7，并在 `Services` 增加 `virtual IMultiDocumentHost& multiDocument() = 0;` 与 `virtual ISceneBinding& sceneBinding() = 0;`（NullServices 返回空实现）。
- [ ] 构建 `UiCad` 及其测试：`cmake --build build --target UiCad UiCad_tstCommandExecutor UiCad_tstImportExportService UiCad_tstLayerService`。

### WP2 April 迁移（约 2 天）

- [ ] `UiCad/src/Algorithms/Array/`：迁入 `ArrayAlgorithmSlice.{h,cpp}`、`ArrayRevisionSource.h`、`ArrayCommandInterceptor.{h,cpp}`、`ArrayCommandController.{h,cpp}`；新增干净公共头 `UiCad/ArrayAlgorithm.h`，**签名按 §3.8（不出现 `CadPorts::ApplyingAlgorithmService`）**：`ArrayCommandHook` + `ArrayAlgorithmRegistration::attach(Services&, AA::IShellRuntime*, QWidget*, ArrayCommandHook)`，算法宿主从 `services.algorithms()`（`IAlgorithmHost`）取。`UiCad/CMakeLists.txt` 把 `src/Algorithms/**` 纳入源文件 glob。
- [ ] `UiCad/src/Client/SceneTree/`：迁入 `SceneTreeBinding.{h,cpp}`、`SceneTreeDataSource.{h,cpp}`（实现留在 `src/Client`，只依赖 `Services&` + `AA::IShellRuntime*`，无 Engine 类型）；公开头 `UiCad/Client/SceneTree.h` 由 P2 定义，P1 不建公开头。
- [ ] `UiCad/src/Client/FileDrop/`：迁入 `FileDropHandler.{h,cpp}`，依赖 `Services`（`files()/documents()`），去掉 Engine include。
- [ ] `UiCad/src/Client/CommandState/`：迁入 `CommandStateBridge.{h,cpp}`，`attach(refresh, Services&)` 内部订阅 `documents().changeNotifier()`、`history().changeNotifier()`、`layers().changeNotifier()`、`selectionEvents()` 与 3D 场景；`CommandStateSources` 结构体删除。
- [ ] `UiCad/src/Client/StandardPanelAdapters/`：迁入 `CompositionRootAdapter.{h,cpp}` 中属性/图层/选择三段实现，改为 `UiCad/Client/PanelServices.h` 定义的 `IPropertyPanel / ILayerPanel / ISelectionPanel`（公开头由 P2 定义；P1 先在 `src/Client` 内部落地同名接口），只依赖 `Services`。
- [ ] `UiCad/src/Client/Safety/`：迁入 `EmergencyStopOverlay.{h,cpp}`、`EmergencyStopShellBinding.{h,cpp}`，只依赖 `ISafetyService` 与 `AA::IShellRuntime`。
- [ ] April 删除：`algorithm/` 整目录、`ports/SceneTreeBinding.*`、`ports/SceneTreeDataSource.*`、`ports/FileDropHandler.*`、`ports/CommandStateBridge.*`、`ports/CompositionRootAdapter.*`、`ports/DrawToolSwitchRegistry.*`、`ports/EmergencyStop*`、`ports/ILayerPanelServices.h`、`ports/IPropertyPanelServices.h`、`ports/ISelectionServices.h`、`ports/IViewportServices.h`、`ports/CommandStateBridgeRuntime.h`（保留仍被面板使用的 April 本地端口，逐一核对）。
- [ ] 重写 `April/CompositionRoot.{h,cpp}`：只保留 `CadUi::Runtime` 创建、`ProductInfo`、调用标准适配器工厂、`commands.setStateResolver`（快照改走 `services.commandExecutor().snapshot2D()/snapshot3D()`，开关态走 `services.view().isToggleEnabled()`）；不再 include 任何 Engine 头。
- [ ] 重写 `April/commands/OperationCommandSink.{h,cpp}`：持有 `CadUi::Services*`，`dispatch` 走 `commandExecutor().execute2D/execute3D`，导入走 `files().dispatchImportCommand`，`isRegistered` 走 `commandExecutor().isKnownCommand`；删除 `OperationBus* / OperationBus3D* / ImportDispatcher` 成员与 `UI2D/Operation/*` include。
- [ ] `April/CustomerModule.cpp`：删除 `wiring.ports` 与 `setImportWorkbenchSwitchCallback/setImportViewportFitCallback` 直调，改为 `services.files().setPostImportCallbacks(...)`；`sources` 改为传 `services`；`bindEmergencyStop` 走 `services.safety()`；阵列算法改调 `CadUi::createArrayAlgorithm()->attach(...)`。
- [ ] `April/panels/PanelFactory.cpp`：图层色块改用 `CadUi::createLayerColorBar(parent, services)`；属性/选择服务从 `CadUi::IPropertyPanel/ISelectionPanel` 取。
- [ ] 验证：`cmake --build build --target UiApril April`；`ctest --test-dir build -R 'UiTst|UiCad_|UiLayerCheck|UiBoundaryCheck|UiProfileCheck' --output-on-failure`；`grep -rnE '#include\s*"Engine' UiShell/customers/April --include='*.h' --include='*.cpp' | grep -v /tests/` 为空。

### WP3 AprilX 迁移（约 2 天）

- [ ] `AprilX/ports/DocumentSceneStore.{h,cpp}`、`DocumentOperationBindings.{h,cpp}`、`DocumentExportBinding.{h,cpp}`、`CadDocumentViewportFactory.{h,cpp}`：删除（核心已迁入 `UiCad/src/MultiDoc/`）；`DocumentSceneContext` 不再对客户可见。
- [ ] `AprilX/composition/CadComposition.{h,cpp}`：删除 `CadWiring` 与 `buildAndWireCad`；`CustomerModule` 只 `runtime.build(hostWindow, productInfo)`，`ProductInfo` 仍为 AprilX 品牌；`setWorkbenchIdProvider` 改走 `services.view()`。
- [ ] `AprilX/ports/CadSceneBindingPort.{h,cpp}`：改为薄适配：持有 `CadUi::IMultiDocumentHost*`，所有方法转发（或直接由 `AprilXBridge` 消费 `IMultiDocumentHost`，删除该端口）。
- [ ] `AprilX/ports/CadCommandPort.{h,cpp}`：改为薄适配：`dispatch` 调 `multiDocument().executeCommand(documentId, commandId, params)`；导入导出走 `multiDocument().importFile/exportFile`；`setSceneStore`/`m_sceneStore` 删除。**注意（2026-12-19 评估）**：`setSceneStore` 并非可直接删除的兼容壳——`CadCommandPort::tryDispatchImport` 用 `m_sceneStore->find(documentId)` 取导入上下文，`CadLaserProcessPort::startJob/previewJob` 用 `m_sceneStore->activeContext()` 取场景/图层；关闭流程 `CustomerModule.cpp` 与轻量单测（`laserTransportCapturesOnlyActiveDocument...`、`laserControllerDrivesGlobalStates...` 用栈上自建 `DocumentSceneStore` + `TestIdentity`，刻意不启 runtime）依赖注入。收口前置：先在 `IMultiDocumentHost` 增 store 无关的窄接口（如 `activeSceneSnapshot()` 返回 scene/layers/lifecycle 句柄），再迁移这些读点并重写两个激光单测，最后删 `setSceneStore/setConnected`。属独立设计批次，非本计划可直接收尾的清理项。
- [ ] `AprilX/ports/CadLaserProcessPort.cpp`：`ports->emergencyStopController()` 改走 `services.safety()`；其余 `ILaserJobService` 调用保持不变（P3 按 P0 §3.4 过渡期再把 `startJob` 签名去 Engine 化）。
- [ ] `AprilX/CMakeLists.txt`：`APRILX_WITH_CAD_APPLICATION=OFF` 分支改为链接 `UiCadCommandIds`（只含 `CommandIds.cpp`），**不再直接编译 `UiCad/commands/CadCommandExecution.cpp`、不再把 `UiCad/commands` 加进 include 路径**；验证 `build-aprilx-off/` 可配置构建（P0 §4）。
- [ ] `AprilX/CustomerModule.cpp`：删除 `cadWiring.ports`、`setWorkbenchIdProvider({})` 的端口清理；创建 `IMultiDocumentHost`（经 `services.multiDocument()`）并交给 bridge/ports；场景存储回调改接 `IMultiDocumentHost::setLifecycleCallbacks(DocumentLifecycleCallbacks{contextCreated/context3DReady/contextReleasing/activeChanged})`（按 §3.7 定义，不另起接口）。
- [ ] 测试：`AprilXSceneDomainTests` 改为通过 `CadUi::IMultiDocumentHost` 构造/操作文档（去掉对 `DocumentSceneStore` 内部字段的直接访问）；`AprilXLogicTests` 保持纯逻辑不变。
- [ ] 验证：`cmake --build build-aprilx --target UiAprilX AprilX`；`ctest --test-dir build-aprilx -R 'AprilX(Logic|SceneDomain)|UiLayerCheck|UiBoundaryCheck|UiProfileCheck' --output-on-failure`；`grep -rnE '#include\s*"Engine' UiShell/customers/AprilX --include='*.h' --include='*.cpp' | grep -v /tests/` 为空。

### WP4 删除后门、清空白名单（约 0.5 天）

- [ ] 删除 `UiCad/include/UiCad/Ports/CompositionPorts.h`、`UiCad/src/Services/CompositionPorts.h`；`CadServices.{h,cpp}` 移除继承与 20 个实现；`UiCad/include/UiCad/Ports/DocumentOperations.h` 若已无引用一并删除。
- [ ] `UiShell/cmake/CheckLayers.cmake`：
  - 删除 `_customer_engine_debt`、`_customer_engine_debt_caps`、计数上限与 stale 校验整段；
  - 客户目录规则改为零容忍（`Engine|Engine2D|Engine3D|EngineCommon|FileIO|CAM|Hardware` 任一命中即违规）；
  - 更新注释：不再提“存量债务白名单”。
- [ ] `UiShell/cmake/CheckLayers.cmake` 的客户 `UI/` 规则保留（`#include "UI/"` 仍禁止）。
- [ ] `Tools/ui_boundary_allowlist.txt`：删除已迁走文件的条目（如 `customers/April/ports/CompositionRootAdapter.cpp`、`FileDropHandler.*`、`CustomerModule.cpp` 的 drag-drop 项在文件迁移后按新 owner 更新或删除），`python3 Tools/check_ui_boundaries.py --strict` 绿。
- [ ] `UiShell/MIGRATION.md`、`Docs/架构/UI算法分离与客户定制指南.md` 记录“客户零 Engine 依赖、无 CompositionPorts”。

### WP5 验收（约 0.5 天）

- [ ] 全量构建两个客户（Release，`BUILD_TESTS=ON`，`BUILD_UI3D=ON`）。
- [ ] 双客户门禁 + 测试全绿（见 WP0 命令）。
- [ ] 结构断言：
  ```bash
  test -z "$(grep -rn 'CompositionPorts' UiCad UiShell/customers --include='*.h' --include='*.cpp')"
  test -z "$(grep -rnE '#include\s*"(Engine|Engine2D|Engine3D|FileIO|CAM|Hardware)/' UiShell/customers --include='*.h' --include='*.cpp' | grep -v /tests/)"
  test -z "$(grep -rn 'dynamic_cast<CadUi::CompositionPorts' UiShell/customers)"
  ```
- [ ] 记录前后指标到 `Docs/superpowers/plans/2026-12-17-p1-result.md`：CompositionPorts 引用 34 → 0；dynamic_cast 11 → 0；客户 Engine include 51（12 文件）→ 0；April 生产代码行数、AprilX 生产代码行数。

## 5. 风险与回滚

| 风险 | 缓解 |
|---|---|
| 命令行为差异（`BareOperationPolicy` 两条旧路径） | 先写 `tstCommandExecutor` 锁定现有 C01–C12 / A01–A05 / X01–X05 结果；执行器内部保留策略分支到测试全绿后再删 |
| 多文档宿主迁移破坏 AprilX 关闭/切标签/3D 回退 | 用 `AprilXSceneDomain` 现有 23 项场景域用例作为门禁；`IMultiDocumentHost` 先做适配层（旧 `DocumentSceneStore` 实现接口），再删旧类 |
| 对象生命周期（Services/Runtime 晚于面板析构） | 迁移后所有适配器由 `Services`/`UiCad` 持有或显式 `attach/detach`；保留 April 的 `alive` 令牌与析构顺序注释 |
| 迁移期客户 CMake 仍引用已删源文件 | 客户库用 `GLOB_RECURSE CONFIGURE_DEPENDS` 自动收集；删文件后重新 configure |
| 一次提交过大难回滚 | 按 WP 分提交：WP1 契约 → WP2 April → WP3 AprilX → WP4 门禁；每个 WP 单独双客户构建通过 |

回滚：每个 WP 是独立 commit，`git revert <wp-commit>` 即可回到上一可用状态；WP4 删白名单前，WP1–WP3 已保证客户 Engine include 为 0。
