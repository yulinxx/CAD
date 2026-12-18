# P1 WP2：April 场景树/文件/状态迁移设计（草案）

- 日期：2026-12-18
- 状态：设计草案（待确认接口细节）
- 范围：`customers/April` 中按 P1 WP2 迁移的文件：`ports/SceneTreeBinding.*`、`ports/SceneTreeDataSource.*`、`ports/FileDropHandler.*`、`ports/CommandStateBridge.*`、`ports/CommandStateBridgeRuntime.*`（如保留）、`ports/CompositionRootAdapter.*`、`ports/EmergencyStopOverlay.*`、`ports/EmergencyStopShellBinding.*`；对应实现目标 `UiCad/src/Client/SceneTree/`、`UiCad/src/Client/FileDrop/`、`UiCad/src/Client/CommandState/`、`UiCad/src/Client/StandardPanelAdapters/`、`UiCad/src/Client/Safety/`。
- 关联：P1 计划 `2026-12-17-p1-remove-composition-ports-backdoor.md` §WP2；P0 口径；P3 迁移表。

## 1. 目标

每个客户文件在迁移后**不再 include 任何 Engine/Engine2D/Engine3D/UI2D/UI3D 头**（P1 DoD #2），且不直接引用 `CadUi::CompositionPorts` 窄口；能力统一从 `CadUi::Services` 的域接口取得。具体到每组需要哪些"干净能力"，列在 §3。

## 2. 迁移文件与当前 Engine 类型使用清单

### 2.1 `ports/SceneTreeBinding.{h,cpp}` + `ports/SceneTreeDataSource.{h,cpp}`

使用的 Engine 类型与 API：
- `Eg::SceneManager*`（经 `ports->sceneEditService2D()->sceneManager()`）：
  - `addObserver/removeObserver`（`SceneNotifier::IObserver`，订阅场景变更）；
  - `groupManager().topologyRevision()`、`.`findGroup(id)`、`getEntityCount()`、`structureRevision()`、`currentRevision()`、`findEntityById(id)`；
  - `SceneTreeBuilder2D` 静态构建 API（`buildTopology`、`rowMeta`、`groupMembers`）——内部实现，数据源应通过干净能力取行数据。
- `LayerManager*`（经 `ports->layerManager()`）：`rowMeta` 需要按图元取图层信息。
- 3D（仅 `BUILD_UI3D`）：`Eg::SceneManager3D*`、`SceneMonitor3D*`（`SceneMonitor3D::sceneChanged` 信号）。
- `ports/CompositionPorts` 的 `sceneEditService2D()`、`layerManager()`、`setWorkbenchIdProvider` 等逐个替换为 `Services` 域接口（见 §4）。

### 2.2 `ports/FileDropHandler.{h,cpp}`

使用的 Engine 类型与 API：
- `ImportService*`（经 `ports->importService()`）：`importableExtensions(workbenchId)`、`isImageExtension(ext)`、`importFile(path, opts)`（经 `ImportProgressRunner::run`）。
- 图片拖放（`importImage`）：`Eg::SceneManager*`（经 `ports->sceneManager2D()`）、`LayerManager*`（经 `ports->layerManager()`）、`Eg::AprImage`（创建位图图元并 `SceneEditService::insertEntityPreserveId`），位置/图层归属由锚点坐标决定。

### 2.3 `ports/CommandStateBridge.{h,cpp}` + `CommandStateBridgeRuntime.{h,cpp}`

使用的 Engine 类型与 API：
- 2D：`OperationBus*`（`undoStateChanged`、`operationCompleted(success)`）、`QtLayerManagerBridge*`（`sigLayerChanged`、`sigLayerVisibilityChanged`、`sigLayerRemoved`）、`SceneMonitor*`（`sceneChanged`、`selectionChanged`）。
- 3D（仅 `BUILD_UI3D`）：`OperationBus3D*`、`SceneMonitor3D*`（`sceneChanged`）。
- `CommandStateSources` 同时携带 `ISelectionServices*`（选择变更订阅）。

### 2.4 `ports/CompositionRootAdapter.{h,cpp}`

使用的 Engine 类型与 API：
- 2D：`SceneEditService*`（`sceneManager()`）、`LayerManager*`、`LayerEditService*`、`LayerManagerDialog::showDialog(layerEdit, parent, layerManagerBridge)`、`QtLayerManagerBridge*`、`Eg::SceneManager*`（观察者订阅）、`EntityPropertyEditSession2D`（属性编辑）。
- 3D（仅 `BUILD_UI3D`）：`SceneManager3D*`、`SceneEditService3D*`、`SceneMonitor3D*`、`SelectionService3D*`、`EntityPropertyEditSession3D*`。

### 2.5 `ports/EmergencyStopShellBinding.{h,cpp}` + `EmergencyStopOverlay.{h,cpp}`

使用的 Engine 类型与 API：
- `EmergencyStopController*`：`stateChanged` 信号、`isReadOnly()`；`OperationBus*`（`run(OperationId::Laser_EmergencyStop)`、`run(OperationId::Laser_StartProcess)`）。
- `EmergencyStopOverlay` 内部使用控制器/浮层 API。

## 3. 每组需要的新干净能力（设计结论，草案）

### 3.1 场景树（2D）—— 实现归属 `UiCad/src/Client/SceneTree/`

数据源需要六个能力，建议收敛为一个窄接口（名称草案）：

```cpp
namespace CadUi
{
// 2D 场景树数据源依赖的干净能力（仅字符串/值类型 + 回调）。
class ISceneTreeSceneSource  // 草案
{
public:
    virtual ~ISceneTreeSceneSource() = default;
    // 订阅/退订场景变更（等价 scene->addObserver/removeObserver + onSceneChanged）。
    virtual void subscribe(std::function<void()> changed) = 0;
    virtual void unsubscribe() = 0;
    // 拓扑/结构/实体计数与查找，供增量合并判断。
    virtual uint64_t structureRevision() const = 0;
    virtual uint64_t topologyRevision() const = 0;
    virtual uint64_t entityCount() const = 0;
    virtual bool findEntityById(CadUi::EntityId id) const = 0;
};
}
```

同时，行元的图层信息（`LayerManager*` 的 `rowMeta` 参数）也需干净化：建议以"图层 id"或纯值传递进行元构造，由 UiCad 内部实现完成（`SceneTreeRowMeta2D` 已是纯值，见 `UiCad/include/UiCad/Kit/SceneTreeModel2D.h`）。

3D 同理提供 `ISceneTreeSceneSource3D`（`subscribe` 走 `SceneMonitor3D::sceneChanged`，其余属性同 2D）。

### 3.2 文件拖放—— 实现归属 `UiCad/src/Client/FileDrop/`

- 扩展名过滤：`services.files().importableExtensions(workbenchId)`（`IImportExport`）。
- 普通文件导入：`services.files().importFile(path, FileImportOptions{...})`。
- 图片拖放：`先落地 ImageImporter（UI/2D/Src/Adapter）并实现 `FilesAdapter::setImportImageCallback`；FileDropHandler 改为 `services.files().importImageAt(path, x, y)`（锚点坐标），删除 `importImage` 的 bespoke 实现与 `Eg::AprImage`/`LayerManager` 依赖。

### 3.3 命令状态桥—— 实现归属 `UiCad/src/Client/CommandState/`

`CommandStateSources` 的六个来源在新 `Services` 下等价物：
- `bus2D.undoStateChanged` / `bus2D.operationCompleted(success)` → 等价于 `commandExecutor()` 的撤销/操作完成通知（**待定**：`ICommandExecutor` 尚无状态变更信号，需要先在 `CommandExecutor` 上补 `undoStateChanged`/`operationCompleted` 转发，或与 `EditHistory` 的变更通知对齐）。
- `QtLayerManagerBridge` 三个信号 → 等价于 `layers().changeNotifier()`（注意：`LayerService::changeNotifier()` 当前返回 `operationBus()`，需改为图层桥信号源）。
- `SceneMonitor`（`sceneChanged`/`selectionChanged`）→ 2D 已有 `SelectionEvents::subscribeSelectionChanged` 覆盖选择变更；场景拓扑变更可用文档变更流（`documents().changeStream()` 的 `readChanges`）或新增场景变更订阅。
- `bus3D` / `SceneMonitor3D` → 同上，3D 侧需 `BUILD_UI3D` 条件能力。

### 3.4 组合根适配（属性/图层/选择/视口就绪）—— 实现归属 `UiCad/src/Client/StandardPanelAdapters/`

- `hasSceneDocument2D()`/`hasOperationBus()` → 改由 `IViewportServices` 简化为就绪查询（如 `services.view().viewportFactory()` 是否已配置）。
- `layerManager()`/`layerManagerBridge()` → `services.layers()`（`ILayerService`）；`setCurrentLayer/applyLayerActivation/openLayerManager` 直接转发。
- `sceneEditService2D()` 的使用点（可见性/置顶等批量编辑）→ 需要 `IPropertyTarget`/`IEditHistory` 或新增窄接口。
- 3D 段（`sceneManager3D()`、`sceneEditService3D()`、`sceneMonitor3D()`、`SelectionService3D*`）→ 需要 `IMultiDocumentHost` 或内部多文档能力。

### 3.5 急停—— 实现归属 `UiCad/src/Client/Safety/`

- `EmergencyStopController*` → `services.safety()`（`ISafetyService`：`triggerEmergencyStop`、`isAvailable`、`stateNotifier`）。
- `OperationBus*`（`run(OperationId::Laser_EmergencyStop)` 等）→ 改走命令执行入口（`commandExecutor().execute2D/execute3D` 或工具名映射）。

## 4. 迁移顺序建议

1. 先补齐 `CommandExecutor` 的撤销/操作完成通知（3.3 的前提），否则命令状态桥无法干净化；
2. 场景树组（3.1）与文件拖放组（3.2，含 ImageImporter 落地）；
3. 组合根适配与急停组；
4. 最后删除 `CompositionPorts` 后门与 `CheckLayers` 冻结白名单。

## 5. 待确认（接口细节）

- 场景树 2D/3D 的"行数据"由谁产出（能力接口是否暴露 `SceneTreeModel2D/3D` 的构建入口）；
- `LayerManager` 在行元中的替代（图层 id 传递 vs 图层名称）；
- `CommandExecutor` 缺失的撤销/操作完成信号的具体设计；
- `IMultiDocumentHost` 是否已具备 3D 场景/监视器访问（否则 3D 段另行设计）。

以上为设计草案；接口细节以代码使用为准。确认后按 §5 实施任务分解推进。

## 6. 设计补充：CommandExecutor 撤销/操作完成通知（命令状态桥的前置）

`CommandStateBridge` 当前的触发源（2D `OperationBus::undoStateChanged`、
`OperationBus::operationCompleted(success)`；3D 同理）没有等价的
`ICommandExecutor` 接口。为让命令状态桥能改用 `Services::commandExecutor()`，
建议：

1. `ICommandExecutor`（`UiCad/Commands.h`）新增一个回调槽（名称草案）：

```cpp
// 撤销栈状态变化或某个操作成功时触发一次刷新请求。
virtual void setStateChangedHandler(std::function<void()> handler) = 0;
```

2. `CommandExecutor`（实现在 `UiCad/src/Services/CommandExecutor.cpp`）在构造时
   订阅 `m_root.operationBus()` 的 `undoStateChanged` 与 `operationCompleted`
   （`success == true` 时触发）；同时订阅 3D bus（`OperationBus3D`）同名信号
   （`BUILD_UI3D` 条件）。
3. 回调清空（handler 传 nullptr）等效于 detach；重复设置安全覆盖。
4. `CommandStateBridge` 迁移为只依赖 `services.commandExecutor()` 的
   `setStateChangedHandler`，并删除 `CommandStateSources` 中的
   `bus2D`/`bus3D` 来源；图层桥信号与场景监视器订阅改用
   `layers().changeNotifier()`（需先修正 `LayerService::changeNotifier()` 的
   返回源，见 §3.3）与 `selectionEvents()` 订阅。

## 7. 已确认设计补充：场景树行数据产出者

**结论**：行数据（拓扑行、行元、群组成员）由能力接口产出，即
`UiCad/src/Client/SceneTree/` 内部实现的窄接口返回**纯数据模型**，
而不是让客户代码调用 `SceneTreeBuilder2D`/`SceneTreeBuilder3D` 或再拿到
Engine 场景。具体：

- 2D 能力接口（草案）在 §3.1 基础上新增：

```cpp
// 全量拓扑（纯数据）；增量合并仍用 revision 查询。
virtual SceneTreeTopology2D buildTopology2D() const = 0;
// 单行元；由实现内部完成（SceneTreeBuilder2D::rowMeta 的干净化封装）。
virtual SceneTreeRowMeta2D rowMeta2D(const SceneTreeRow2D& row) const = 0;
// 群组成员列表（纯数据）。
virtual QVector<SceneTreeRow2D> groupMembers2D(qint64 groupId) const = 0;
```

- 3D 能力接口（草案）新增：

```cpp
virtual SceneTreeModel3D buildModel3D() const = 0;
```

- 客户 `SceneTreeDataSource` 收到能力后只消费 `SceneTreeTopology2D` /
  `SceneTreeRowMeta2D` / `SceneTreeModel3D`（均为 `UiCad/include/UiCad/Kit/`
  下的纯值类型），`SceneTreePanel` 继续按现有模型接口消费，无需再接触
  Engine 类型或内部 builder。

## 8. 已确认补充（第3轮）

### 8.1 LayerManager 在行元中的替代

`SceneTreeBuilder2D::rowMeta` 的层信息来自 `layers->getEntityLayer(entity)` →
`layers->layerName(...)`，以及群组行的可见/锁定由成员层状态推导。因此：

- 能力接口不应把 LayerManager 暴露给客户；
- `rowMeta2D(const SceneTreeRow2D& row) const = 0` 由内部实现完成
  （内部用 LayerManager 求值），客户只拿到纯值 `SceneTreeRowMeta2D`；
- 能力接口的 `buildTopology2D/groupMembers2D` 同样只产出纯值行。

### 8.2 CommandExecutor 撤销/操作完成信号（确认）

- 订阅 `OperationBus::undoStateChanged()` 与 `OperationBus::operationCompleted(id, bool success, const QString& message)`；
- 仅 `success == true` 时触发一次 `std::function<void()>` 回调；
- 3D bus（`OperationBus3D`）同名信号（`BUILD_UI3D` 条件）。

### 8.3 3D 场景/监视器访问归属

`IMultiDocumentHost` 目前没有暴露 3D 场景（`Eg::SceneManager3D*`）或
`SceneMonitor3D*`。选项：

- 在 `UiCad/src/Client/SceneTree/` 内为 3D 场景另建对称窄能力
  （`buildModel3D()` + 场景变更订阅），由内部实现包装 Engine 对象；
- 或扩展 `IMultiDocumentHost`（但需避免在公共头泄露 Engine 类型，
  建议走内部能力方式）。

以上仍是草案，待实现时以实际 API 为准。
