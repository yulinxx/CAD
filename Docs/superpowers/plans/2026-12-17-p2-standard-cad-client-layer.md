# P2：抽出“标准 CAD 客户层”，客户只留 UI 差异

- 日期：2026-12-17
- 状态：待执行（依赖 P1 合入）
- 范围：`UiCad/include/UiCad/Client/**`、`UiCad/src/Client/**`、`UiCad/src/MultiDoc/**`、`customers/April`、`customers/AprilX`、客户 CMake、客户模板与文档
- 关联：
  - P0 协调约束（统计口径/基线/权威接口/构建基线，**开工前必读**）：`Docs/superpowers/plans/2026-12-17-p0-coordination-and-baseline.md`
  - P1：`Docs/superpowers/plans/2026-12-17-p1-remove-composition-ports-backdoor.md`
  - P3：`Docs/superpowers/plans/2026-12-17-p3-public-contract-and-gates.md`
  - 设计依据：`Docs/superpowers/specs/2026-12-14-uicad-shared-ui-layer-design.md` §2 目标 3/7、§6.2 Customer 职责
- 前置：P1 已完成（`CompositionPorts` 删除、客户 Engine include 归零、`UiCad/src/Client` 与 `UiCad/src/MultiDoc` 已有内部实现、`UiCad/MultiDocument.h`（`IMultiDocumentHost` + `ISceneBinding`）、`UiCad/Algorithms.h`、`UiCad/ArrayAlgorithm.h`、`UiCad/CommandIds.h` 已落地）。

## 1. 目标与完成定义（DoD）

1. `UiCad` 提供公开的“标准 CAD 客户层” `UiCad/Client/*`：单文档标准客户端（April 型）与多文档标准客户端（AprilX 型），客户只写面板/QML、命令映射、产品工作流。
2. April 删除 `ports/` 与 `CompositionRoot.{h,cpp}`；`CustomerModule.cpp` 只负责创建标准客户端、注入产品回调、挂面板/命令。April 生产代码中 UI（`panels/`）占比 ≥ 80%。
3. AprilX 删除 `ports/` 下的场景仓库/视口工厂/操作绑定/场景绑定/命令端口/导出绑定实现；`CustomerModule.cpp` 只负责创建多文档客户端、注入 QML 桥/文档管理/激光工作流。AprilX 的 `ports/` 行数 ≤ 300（仅保留 QML/激光需要的薄接口）。
4. 新增客户 = 复制 `UiShell/customers/_template/` + 改 `ui.json` + 写面板/命令；不改 `UiCad`/`UiShell` 核心。`_template` 本身即可构建的最小客户，`-DUI_CUSTOMER=_template` 可独立配置、构建、通过门禁与冒烟测试（**不再另建 `StandardCadFixture` 夹具**，见 P0 §5）。
5. 双客户构建、门禁、测试全绿；行为与 P1 结束时一致。
6. 客户 CMake 不再自行添加 `UiCad/ports`、`UiCad/commands`、`UiCad/src`、`Main/Src`、`UI/3D/Include`、`UI/3D/Src`、`Main/Src/Stubs` 等内部 include 目录；只链接 `UiCad`（PUBLIC 暴露 `UiCad/include`）与客户自身需要的 UI 控件库。

## 2. 现状基线（P1 完成后应达到的形态）

| 指标 | April（P1 后） | AprilX（P1 后） | P2 目标 |
|---|---:|---:|---:|
| 生产代码总行数（排除 `tests/`） | 7,923（`.h/.cpp`） | 7,517（`.h/.cpp/.qml`，含 1,550 行 QML） | ≤ 4,000 / ≤ 4,600（较 7,517 减少 ≥ 2,000） |
| `panels/` | 3,261（Widgets 面板） | 255（`MultiDocCenterView.*`，**不含 QML**） | 保持 |
| `resources/`（QML 面板） | 0 | 1,550（`resources/qml/**`） | 保持 |
| `ports/` | 2,564 | 2,701 | **删除** / ≤ 300 |
| `(root)` | 859 = `CompositionRoot.*` 438 + `CustomerModule.cpp` 421 | 466（`CustomerModule.cpp`） | ≤ 500（仅 `CustomerModule.cpp`） / ≤ 200 |
| `composition/` | —（April 无此目录） | 138（`CadComposition.{h,cpp}`） | — / **删除** |
| `algorithm/` | 816 | 0 | **删除**（P1 已进 UiCad） |
| `commands/` | 423 | 476 | ≤ 250 / ≤ 300 |
| `model/`、`bridge/`、`laser/`、`qml/` | — | 796 / 628 / 317 / 190 | 保持（P2 不改） |
| 客户 `ports/` 里的 Engine include | 0（P1 后） | 0（P1 后） | 0 |
| 新客户接入需要复制的接线代码 | ~2.5–3k 行 | ~3k 行 | **0**（只写面板 + 配置） |

当前重复/可下沉的具体文件（P1 已迁入 `UiCad/src/Client`、`UiCad/src/MultiDoc`，本批将其提升为公开标准客户端 API 并删除客户侧残留）：

- 单文档通用：`SceneTreeBinding`、`SceneTreeDataSource`、`FileDropHandler`、`CommandStateBridge`、`StandardPanelAdapters`（属性/图层/选择）、`EmergencyStopOverlay` + `EmergencyStopShellBinding`、`DrawToolSwitchRegistry`、`OperationCommandSink` 的通用分派部分、`CompositionRoot` 的装配部分、`ArrayAlgorithm` 注册。
- 多文档通用：`DocumentSceneStore`、`DocumentViewportFactory`、`DocumentOperationBindings`、`DocumentExportBinding`、`CadSceneBindingPort` 的通用场景绑定、`CadCommandPort` 的通用分派/导入导出、`CadLaserProcessPort` 中与 UiCad 服务交互的部分。

## 3. 目标结构

```text
UiCad/
  include/UiCad/                 领域契约（P1 已落地 / P3 收口）：Services / Commands / Document / Files / View / Layers / Algorithms / ArrayAlgorithm / CommandIds / MultiDocument（IMultiDocumentHost + ISceneBinding） / ...
  include/UiCad/Client/          本批新增：标准 CAD 客户层公开 API
    StandardClient.h             单文档标准客户端（Runtime + 视口 + 适配器 + 命令桥）
    PanelServices.h              IPropertyPanel / ILayerPanel / ISelectionPanel
    SceneTree.h                  SceneTreeBinding（挂到 shell 的 SceneTreePanel）
    FileDrop.h                   FileDropController（拖放导入）
    CommandBridge.h              CommandStateBridge + StandardCommandRouter + IToolSwitch
    Safety.h                     EmergencyStopShellBinding
    MultiDocument.h              MultiDocumentCadClient（include UiCad/MultiDocument.h；不重复声明 IMultiDocumentHost / ISceneBinding）
    Laser.h                      ILaserJobController（按文档启停激光作业的客户端封装，P3 激光接口过渡后切换）
  src/Client/                    实现（可 include Engine/UI2D；不进公共头）
  src/MultiDoc/                  多文档场景宿主实现（可 include Engine）
  src/Algorithms/Array/          阵列算法纵切片（P1 迁入）
  src/Services/                  领域服务实现
  src/UI/                        既有共享 CAD UI 实现（P3 继续收口公共头）
```

依赖方向不变：`customers -> UiCad/Client + UiCad 领域契约 -> UiCad 内部 -> CadApplication/Engine`。

## 4. 公开 API 设计（`UiCad/include/UiCad/Client/*`）

所有头满足 P3 的公共头规则：无 `../` 相对 include、无 Engine 类型、无 `UiCad/src|ports|commands` 路径。

### 4.1 `StandardClient.h`

```cpp
namespace CadUi
{
struct StandardClientCallbacks
{
    std::function<bool(const QString& toolName)> activateTool;        // 工具命令落到当前视口
    std::function<void(const QString& workbenchId)> onImportWorkbenchSwitch;
    std::function<void()> onImportViewportFit;
    std::function<void(const QString& commandId, const QPoint& globalPos)> onContextMenu2D;
    std::function<void(const QString& commandId, const QPoint& globalPos)> onContextMenu3D;
};

class StandardCadClient
{
public:
    static std::unique_ptr<StandardCadClient> create();

    // 创建 Runtime、装配组合根、创建并配置标准视口工厂与适配器；幂等。
    virtual bool build(QWidget* hostWindow, const ProductInfo& info,
                       StandardClientCallbacks callbacks) = 0;
    virtual void setShellHost(AA::IShellHost* shellHost) = 0;
    virtual void shutdown() = 0;

    virtual Services& services() = 0;
    virtual CadPorts::IViewportFactory& viewportFactory() = 0;   // 内部转发 services.view().viewportFactory()
    virtual ICommandRouter& commandRouter() = 0;                 // StandardCommandRouter 实例

    // 标准适配器（只暴露窄接口，面板直接使用）。
    virtual IPropertyPanel& propertyPanel() = 0;
    virtual ILayerPanel& layerPanel() = 0;
    virtual ISelectionPanel& selectionPanel() = 0;

    // 把场景树绑定到 shell 的 SceneTreePanel；2D/3D 随工作台切换。
    virtual SceneTreeBinding& sceneTree() = 0;
    // 拖放导入（安装应用级事件过滤器）。
    virtual FileDropController& fileDrop() = 0;
    // 命令状态刷新桥。
    virtual CommandStateBridge& commandStateBridge() = 0;
    // 急停浮层绑定。
    virtual EmergencyStopShellBinding& safetyOverlay() = 0;
};
}
```

职责边界：
- 持有 `Runtime`、`DefaultViewportFactory`、全部标准适配器；客户不再 `new` 这些对象。
- `build()` 内完成 P1 前分散在 April `CompositionRoot.cpp` 的所有装配：`ProductInfo` 注入、`setWorkbenchIdProvider`、上下文菜单回调、导入后回调、视口工厂配置、适配器构造。
- 不包含 April 品牌/面板/命令目录；产品差异通过 `ProductInfo` 与 `StandardClientCallbacks` 注入。

### 4.2 `CommandBridge.h`

```cpp
class ICommandRouter
{
public:
    virtual ~ICommandRouter() = default;
    virtual void dispatch(const QString& commandId, const QVariantMap& params) = 0;
    virtual bool isRegistered(const QString& commandId) const = 0;
};

// 通用外壳命令（theme./language./help.about/view.switch_to_2d/3d/文件导入导出）+
// 引擎命令（经 ICommandExecutor）；产品专属命令通过 hook 扩展，不改本类。
class StandardCommandRouter : public ICommandRouter
{
public:
    struct Hooks
    {
        std::function<void(const QString& commandId)> onWorkbenchSwitch;   // 客户切换工作台状态
        std::function<bool(const QString& commandId, const QVariantMap& params)> dispatchExtra;
        std::function<bool(const QString& commandId) const> isRegisteredExtra;
    };
    void attach(Services& services, AA::IShellRuntime* shellRuntime, Hooks hooks);
    void setThreeD(bool threeD);
    void dispatch(const QString& commandId, const QVariantMap& params) override;
    bool isRegistered(const QString& commandId) const override;
};
```

`CommandStateBridge` 只保留 `attach(std::function<void()> refresh, Services&)` 与 `detach()`；不再暴露 `CommandStateSources` 或任何 Engine 前向声明。

### 4.3 `UiCad/Client/MultiDocument.h`

P1 已把 `IMultiDocumentHost`（生命周期/视口/执行）与 `ISceneBinding`（展示/属性/选择读写）落在 `UiCad/MultiDocument.h`（见 P1 §3.7、P0 §3.1）。本批**只新增薄封装 `MultiDocumentCadClient`**，不重复声明这两个接口、不再包第二套：

```cpp
#include "UiCad/MultiDocument.h"   // IMultiDocumentHost / ISceneBinding 来自 P1

namespace CadUi
{
class MultiDocumentCadClient
{
public:
    static std::unique_ptr<MultiDocumentCadClient> create();
    virtual bool build(QWidget* hostWindow, const ProductInfo& info) = 0;
    virtual void shutdown() = 0;
    virtual Services& services() = 0;
    virtual IMultiDocumentHost& documents() = 0;     // 生命周期/视口/命令/导入导出（P1 接口）
    virtual ISceneBinding& sceneBinding() = 0;       // QML 场景树/属性/选择绑定（P1 接口）
};
}
```

- `documents()` 直接返回 P1 的 `IMultiDocumentHost&`（`Services::multiDocument()` 的同一个实例）；`sceneBinding()` 直接返回 P1 的 `ISceneBinding&`（`Services::sceneBinding()` 的同一个实例）。**`IMultiDocumentHost` 不再声明 `sceneItems/propertyItems/selectedCount/selectionSummary/select/setVisible/setLocked/rename/setProperty/refresh/setChangeHandler`。**
- 生命周期回调沿用 P1 的 `DocumentLifecycleCallbacks`（`contextCreated/context3DReady/contextReleasing/activeChanged`）与 `setLifecycleCallbacks`；本批只负责在 `build()` 里把内部 `MultiDocumentHost`/`SceneBindingService` 接好并暴露给客户，不再新增 `fillGeometryRebind` 等回调（如 AprilX 确实需要，先加进 P1 的 `DocumentLifecycleCallbacks`，不在 P2 另起）。
- `ISceneBinding` 的实现即 P1 从 `CadSceneBindingPort` 迁入的 `SceneBindingService`（`UiCad/src/MultiDoc/`），内部使用每文档 context 的 `SceneManager/SelectionService/LayerManager/SceneEditService/SceneManager3D`。
- 客户保留：`DocumentManager`（标签/当前文档模型）、`DocumentLifecycle`（关闭守卫，如果与产品关闭流程强绑定则留在客户）、`AprilXBridge`（QML 数据桥）、`LaserJobController`（激光状态机）、`AprilXCommandSink`（命令映射）、`panels/` + `resources/qml`。

### 4.4 其余公开头

- `PanelServices.h`：`IPropertyPanel`（`buildPropertyModel/createEditTarget`）、`ILayerPanel`（`createColorBar`/`setCurrentLayer`/`applyLayerActivation`/`openLayerManager`）、`ISelectionPanel`（`selectedIds/setSelectedIds/subscribe`）。April 的 `PanelFactory` 与面板只 include 此头与 `UiCad/Kit/*`。
- `SceneTree.h`：`SceneTreeBinding` 的公开头（`attach(Services&, AA::IShellRuntime*)`、`detach()`、`setThreeD(bool)`、`refresh()`），内部实现 `UiCad/src/Client/SceneTree`。
- `FileDrop.h`：`FileDropController`（`setServices(Services&)`、`setCurrentWorkbenchId(QString)`、`setScreenToWorldConverter(...)`、`installAppEventFilter()`、信号 `sigFileImported/sigDropFinished`）。
- `Safety.h`：`EmergencyStopShellBinding`（`attach(AA::IShellRuntime*, Services&)`、`detach()`）。
- `ArrayAlgorithm.h`：**P1 §3.8 已落地 `UiCad/ArrayAlgorithm.h`**（`ArrayCommandHook` + `ArrayAlgorithmRegistration::attach(Services&, AA::IShellRuntime*, QWidget*, ArrayCommandHook)` + `createArrayAlgorithm()`，不出现 `CadPorts::ApplyingAlgorithmService`），本批不新增、不改签名；April `CustomerModule.cpp` 只调用一次 `CadUi::createArrayAlgorithm()->attach(...)`，并移除 April 自建 `ApplyingAlgorithmService`。
- `Laser.h`：`ILaserJobController`（按 `documentId` 启动/暂停/恢复/中止/急停，内部走 `ILaserJobService` 与 `ISafetyService`），**按 P0 §3.4 / P3 §4.2 的激光过渡方案实现**：过渡期内若 `ILaserJobService` 旧签名仍在，本头只暴露 `documentId` 版本，不暴露 Engine 类型；旧签名删除后再去掉过渡适配。
- 命令 ID：客户只 include `UiCad/CommandIds.h`（P1 新增）；AprilX `APRILX_WITH_CAD_APPLICATION=OFF` 分支链接 `UiCadCommandIds`，不再直接编译 `UiCad/commands/CadCommandExecution.cpp`（见 P0 §3.3）。

## 5. 工作包与任务清单

### WP0 评审与契约冻结（约 0.5 天）

- [ ] 开工前按 P0 §4 固定构建基线：`build/`（April，Release，`BUILD_TESTS=ON`、`BUILD_UI3D=ON`、`APRILX_WITH_CAD_APPLICATION=ON`）、`build-aprilx/`（AprilX，同配置）、`build-aprilx-off/`（AprilX OFF，仅改 AprilX CMake/OFF 路径时跑）；`git status --short` 中既有未提交改动（`SceneRefreshCoordinator.*`、`ViewportRefreshRegressionTests.cpp`、`UiEngineAccessRatchet.cmake` 等）先提交到独立分支或 stash，P2 提交不得混入。
- [ ] 复核 P1 交付物齐全：`UiCad/MultiDocument.h`（`IMultiDocumentHost` + `ISceneBinding`）、`UiCad/Algorithms.h`、`UiCad/ArrayAlgorithm.h`、`UiCad/CommandIds.h`、`UiCadCommandIds` 目标；缺任一项先补 P1，不在 P2 另建同义接口。
- [ ] 评审第 4 节接口签名；确认不出现 Engine/UI 内部类型（`Eg::`、`SceneManager*`、`LayerManager*`、`OperationBus*`、`QtLayerManagerBridge*`、`ImportDispatcher*` 等）。
- [ ] 把 `UiCad/include/UiCad/Client/*.h` 加入 `UiCad/CMakeLists.txt` 的 `UiCadPublicHeaderProbes` 单头探针列表（P3 会扩展为全量探针）。
- [ ] 新增 `UiCad/Test/tstStandardClient.cpp`：`StandardCadClient::create/build/shutdown` 冒烟、命令路由（shell 命令/引擎命令/产品 hook）、场景树绑定 2D/3D 切换、拖放导入（无窗口时走 `importFile` 路径）。
- [ ] 新增 `UiCad/Test/tstMultiDocumentClient.cpp`：多文档创建/关闭/切换、每文档独立场景与撤销栈、场景绑定查询/修改、每文档命令执行与导入导出。

### WP1 单文档标准客户端落地（约 2 天）

- [ ] 新建 `UiCad/src/Client/StandardClient.cpp`（+ 内部头）：合并 `UiCad/src/Client/SceneTree`、`FileDrop`、`CommandState`、`StandardPanelAdapters`、`Safety`、`CommandRouter` 的构造与生命周期；实现 `StandardCadClient`。
- [ ] `UiCad/src/Client/CommandRouter.cpp`：把 April `OperationCommandSink` 的通用部分（theme/language/help/workbench switch/导入命令/2D/3D 分派）搬入；产品扩展点走 `Hooks`。
- [ ] `UiCad/src/Client/SceneTree/SceneTreeBinding.{h,cpp}`：把 `attach` 改为只接受 `Services&` 与 `AA::IShellRuntime*`；3D 数据源改为从 UiCad 内部（`IMultiDocumentHost` 或组合根）获取，不再经过客户 adapter。
- [ ] `UiCad/src/Client/StandardPanelAdapters`：实现 `IPropertyPanel/ILayerPanel/ISelectionPanel`；`ILayerPanel::createColorBar(parent)` 内部调用 `createLayerColorBar`（Kit）。
- [ ] `UiCad/src/Client/FileDrop/FileDropController.{h,cpp}`：公开头只依赖 `Services`/`QObject`。
- [ ] `UiCad/src/Client/Safety/EmergencyStopShellBinding.{h,cpp}`：只依赖 `ISafetyService` 与 `AA::IShellRuntime`。
- [ ] 更新 `UiCad/CMakeLists.txt`：`src/Client/**`、`src/MultiDoc/**`、`src/Algorithms/**` 纳入生产库 glob；公共 include 仍只有 `UiCad/include`。
- [ ] 构建 + 跑 `tstStandardClient`。

### WP2 多文档标准客户端落地（约 2 天）

- [ ] 新建 `UiCad/src/MultiDoc/MultiDocumentCadClient.cpp`：实现 `MultiDocumentCadClient`，持有 `MultiDocumentHost`、`SceneBindingService`、共享 `Runtime`；把 AprilX `CadComposition.cpp` 的装配逻辑（工厂配置、`DocumentSharedServices`、`setWorkbenchIdProvider`、`DocumentManager` 回调挂点）收进 `build()`。
- [ ] `IMultiDocumentHost` / `ISceneBinding`：P1 §3.7 已定义并实现（`UiCad/src/MultiDoc/`）；本 WP **只做接线与公开化**（`documents()`/`sceneBinding()` 返回 `Services` 中的同一实例），不新增接口方法、不改签名。如发现缺口，回到 P1 §3.7 改权威定义并同步 P3 §2.1 的公共头分类，避免两份接口分叉。
- [ ] 激光：`CadLaserProcessPort` 中“按文档启动/暂停/恢复/中止作业 + 急停”收进 `UiCad/Client/Laser.h` 的 `ILaserJobController`（内部调 `ILaserJobService` 与 `ISafetyService`），客户只保留 `LaserJobController` 状态机与 QML 绑定；按 P0 §3.4 过渡期保留旧 `ILaserJobService` 重载直至 P3 WP4 删除。
- [ ] 构建 + 跑 `tstMultiDocumentClient` 与 `AprilXSceneDomain`（改用新客户端构造场景）。

### WP3 April 收成薄客户（约 1 天）

- [ ] 删除 `April/CompositionRoot.{h,cpp}`、`April/ports/` 整目录、`April/commands/OperationCommandSink.{h,cpp}`（改继承/组合 `StandardCommandRouter`）。
- [ ] 重写 `April/CustomerModule.cpp`：
  ```text
  createCustomerModule():
    moduleParts.client = CadUi::StandardCadClient::create();
    build(hostWindow, aprilProductInfo, callbacks)
    parts.panels.setServices(client.propertyPanel()/layerPanel()/selectionPanel(), ...)
    parts.commands.setRouter(client.commandRouter())   // 或直接持有 StandardCommandRouter
    client.sceneTree().attach(...)
    client.fileDrop().setServices(...) / installAppEventFilter()
    client.safetyOverlay().attach(shellRuntime, ...)
    client.commandStateBridge().attach(refresh, ...)
    CadUi::createArrayAlgorithm()->attach(client.services(), shellRuntime, parent, commandHook)
  ```
- [ ] `April/commands/Commands.{h,cpp}` 只保留 April 专属命令映射/参数（若只剩通用映射，则并入 `StandardCommandRouter` 并删除）。
- [ ] `April/panels/PanelFactory.{h,cpp}`：改为接收 `CadUi::IPropertyPanel*/ILayerPanel*/ISelectionPanel*`；面板文件保持不动（Widgets 面板继续用 UI2D 控件）。
- [ ] `April/CMakeLists.txt`：删除 `UiCad/ports`、`UiCad/commands`、`Main/Src`、`UI/3D/Include`、`UI/3D/Src`、`Main/Src/Stubs` 等私有 include；只保留 `UiCad` 链接、`UI2D`（面板控件）、`UiShell`；`BUILD_UI3D` 相关宏由 `UiCad` 公共定义或保留在客户库。
- [ ] 验收：`find UiShell/customers/April -maxdepth 1 -type d` 只剩 `panels/`、`commands/`、`resources/`（及可选 `algorithm/` 若保留 UI 拦截器）；`wc -l` 统计 April 非 panels 生产代码 ≤ 800 行；构建 + `UiTst*` 全绿。

### WP4 AprilX 收成薄客户（约 1.5 天）

- [ ] 删除 `AprilX/ports/` 下的 `DocumentSceneStore.*`、`DocumentOperationBindings.*`、`DocumentExportBinding.*`、`CadDocumentViewportFactory.*`、`CadSceneBindingPort.*`、`CadCommandPort.*`（若 `CadCommandPort`/`CadSceneBindingPort` 仍有 QML 端口接口价值，保留同名薄适配 ≤ 60 行，转发到 `MultiDocumentCadClient`）。
- [ ] 删除 `AprilX/composition/CadComposition.{h,cpp}`。
- [ ] 重写 `AprilX/CustomerModule.cpp`：`MultiDocumentCadClient::create()/build()`，把 `AprilXBridge`、`DocumentManager`、`LaserJobController`、`AprilXCommandSink`、QML 面板挂到客户端回调上；关闭守卫与文档生命周期回调按 4.3 挂接。
- [ ] `AprilX/model/DocumentLifecycle.h` 中与场景/引擎相关的部分（`DocumentSceneContext` 依赖）改为只持有文档 id/状态；关闭守卫如仍依赖 context 释放时机，改由 `IMultiDocumentHost` 回调驱动。
- [ ] `AprilX/CMakeLists.txt`：删除 `UiCad/ports`、`UiCad/commands`、`UiCad/src`、`Main/Src`、`UI/3D/*`、`Stubs` 等私有 include；`APRILX_WITH_CAD_APPLICATION=OFF` 分支改为链接 `UiCadCommandIds`（P1 新增的轻量 STATIC 目标），**不再直接编译 `UiCad/commands/CadCommandExecution.cpp`**；`AprilXSceneDomainTests` 改为只链接 `UiCad` + Qt（不再加 `UiCad/src`）。
- [ ] 验收：`AprilX/ports/` 行数 ≤ 300；`AprilX` 生产代码总行数（`.h/.cpp/.qml`，基线 **7,517**）较迁移前减少 ≥ 2,000 行（目标 ≤ 4,600）；`AprilXLogic`、`AprilXSceneDomain`、QML 冒烟（offscreen 可跑部分）通过；`build-aprilx-off/` 可配置并构建。

### WP5 新客户模板（`_template` 即夹具，约 1 天）

- [ ] 新增 `UiShell/customers/_template/`（**同时作为可构建的客户夹具，不再另建 `StandardCadFixture`**，见 P0 §5）：
  - `CMakeLists.txt`（`msUiAddCustomerLibrary(${UI_CUSTOMER_TARGET})` + 链接 `UiCad`/`UiShell`/`UICommon`）；
  - `ui.json`（**完整合法 profile**：最小区域/面板/菜单/主题，含 `brand` 占位，确保 `UiProfileCheck` 在 `UI_CUSTOMER=_template` 下通过）；
  - `CustomerModule.cpp`（≤ 150 行：`StandardCadClient` 创建、`ProductInfo` 从 ui.json 读、一个示例面板、`StandardCommandRouter` 挂载、`createArrayAlgorithm()->attach(...)`）；
  - `panels/SamplePanel.{h,cpp}`（只 include `UiCad/Client/*`、`UiCad/*.h` 与 Qt）；
  - `README.md`（新增客户 6 步：复制目录 → 改 ui.json → 改 ProductInfo → 写面板 → 映射命令 → 构建 `-DUI_CUSTOMER=<id>`）。
- [ ] 新增脚本 `Tools/check-new-customer.sh`：在临时构建目录执行 `cmake -DUI_CUSTOMER=_template ...`、构建客户目标、跑 `UiLayerCheck/UiBoundaryCheck/UiProfileCheck/UiCadPublicHeaders` 与最小冒烟（客户模块可加载）；把该脚本加入 CI 一个 job（证明不改 UiCad/UiShell 核心即可新增客户）。
- [ ] 门禁兼容：`_template` 视为真实客户目录，**`CheckLayers.cmake` 与 `Tools/check_ui_boundaries.py` 的 `customers/*` 规则同样适用（不排除）**；确认 `UI_CUSTOMER` 默认值仍为 `April`（`UiProjectDefaults.cmake`），只有显式 `-DUI_CUSTOMER=_template` 时才选中模板。
- [ ] 双客户 CI 矩阵不受影响：`customers/*` 的现有门禁扫描只要求 `_template` 自身合规，不把它加入默认构建矩阵。

### WP6 文档与验收（约 0.5 天）

- [ ] 新增 `UiCad/README.md`（或扩展现有 `UiShell/README.md` 的客户章节）：标准客户端 API 地图、单文档/多文档选型、`StandardClientCallbacks` 各回调说明、常见定制点（换面板/加命令/换主题/加产品工作流）。
- [ ] 更新 `Docs/架构/UI算法分离与客户定制指南.md` 与 `UiShell/MIGRATION.md`：新客户流程从“实现 IWidgetFactory/ICommand*/IAlgorithmService”改为“`StandardCadClient` + 面板/命令”。
- [ ] 输出前后指标表到 `Docs/superpowers/plans/2026-12-17-p2-result.md`：客户 LOC 构成（按 P0 §1 口径：`.h/.cpp`，客户 UI 总量含 `.qml`）、ports 行数、新客户模板行数、构建/测试结果。
- [ ] 最终验证（固定 P0 §4 的两个构建目录，不新建默认目录）：
  ```bash
  # 双客户
  cmake --build build --target UiApril April
  cmake --build build-aprilx --target UiAprilX AprilX
  ctest --test-dir build -R 'UiTst|UiCad_|UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders' --output-on-failure
  ctest --test-dir build-aprilx -R 'AprilX(Logic|SceneDomain)|UiCad_|UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders' --output-on-failure
  # 新客户模板（即夹具）
  bash Tools/check-new-customer.sh
  # 结构断言
  test ! -d UiShell/customers/April/ports
  test ! -f UiShell/customers/April/CompositionRoot.cpp
  test -z "$(grep -rnE '#include\s*"(Engine|Engine2D|Engine3D|FileIO|CAM|Hardware)/' UiShell/customers --include='*.h' --include='*.cpp' | grep -v /tests/)"
  test -z "$(grep -rn 'UiCad/\(src\|ports\|commands\)' UiShell/customers --include='*.h' --include='*.cpp' --include='CMakeLists.txt')"
  # 行数口径（P0 §1）
  find UiShell/customers/April -type f \( -name '*.h' -o -name '*.cpp' \) -not -path '*/tests/*' | xargs wc -l | tail -1
  find UiShell/customers/AprilX -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.qml' \) -not -path '*/tests/*' | xargs wc -l | tail -1
  ```

## 6. 风险与回滚

| 风险 | 缓解 |
|---|---|
| 标准客户端 API 过度设计，后续客户仍需绕开 | 先按 April/AprilX 真实调用点收敛方法，不预设“未来可能需要”；产品差异一律走 `ProductInfo` + callbacks + `Hooks` |
| AprilX 多文档生命周期（关闭守卫/context 释放/3D 回退）迁移回归 | 保留 `DocumentManager`/`DocumentLifecycle` 在客户；`IMultiDocumentHost` 生命周期回调先逐一对照 `AprilXSceneDomain` 23 项用例与 `CustomerModule.cpp:370-400` 的现有回调 |
| 面板仍依赖 UI2D 控件类型（`RightToolBar`/`StatusBar` 等） | `UiCad/Kit` 包装控件（如 `createLayerColorBar`）；客户保留 `UI2D` 链接，P3 不把“客户零 UI2D”作为本批目标 |
| 模板目录被门禁/构建误扫描 | `_template` 不满足默认 `UI_CUSTOMER`（默认 `April`，需显式 `-DUI_CUSTOMER=_template`）；但**不排除**门禁扫描，模板自身必须通过 `CheckLayers`/`check_ui_boundaries.py`/`UiProfileCheck` |
| 一次改动面过大 | 按 WP 分提交：WP1 单文档客户端 → WP3 April → WP2 多文档客户端 → WP4 AprilX → WP5 模板/CI → WP6 文档；每个 WP 双客户可构建 |

回滚：各 WP 独立 commit；`UiCad/src/Client`、`UiCad/src/MultiDoc` 在 P1 已存在，P2 只做“公开 API 化 + 客户切换”，回滚某客户 WP 不影响另一客户。
