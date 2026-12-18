# P1 WP2：April 场景树/文件/状态迁移设计（定稿）

- 日期：2026-12-18
- 状态：已实施完成（**实施依据为 §3–§11**；原草案中冲突的接口草稿已删除；S1–S5 全部完成，详见 §9/§11）
- 范围：`customers/April` 中按 P1 WP2 迁移的文件：`ports/SceneTreeBinding.*`、`ports/SceneTreeDataSource.*`、`ports/FileDropHandler.*`、`ports/CommandStateBridge.*`、`ports/CommandStateBridgeRuntime.*`（如保留）、`ports/CompositionRootAdapter.*`、`ports/EmergencyStopOverlay.*`、`ports/EmergencyStopShellBinding.*`；对应实现目标 `UiCad/src/Client/SceneTree/`、`UiCad/src/Client/FileDrop/`、`UiCad/src/Client/CommandState/`、`UiCad/src/Client/StandardPanelAdapters/`、`UiCad/src/Client/Safety/`。
- 关联：P1 计划 `2026-12-17-p1-remove-composition-ports-backdoor.md` §WP2；P0 口径；P3 迁移表。
- 实施完成记录：2026-12-18 完成 S1–S5；`UiCad`、`UiApril`、`April` 与全部测试目标编译通过；`ctest -R 'UiTst|UiCad_|UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders'` 62/62 通过；§11 四条结构断言全部为空。

## 1. 目标

每个客户文件在迁移后**不再 include 任何 Engine/Engine2D/Engine3D/UI2D/UI3D 头**（P1 DoD #2），且不直接引用 `CadUi::CompositionPorts` 窄口；能力统一从 `CadUi::Services` 的域接口取得。具体到每组需要哪些"干净能力"，列在 §2。

## 2. 迁移文件与当前 Engine 类型使用清单

### 2.1 `ports/SceneTreeBinding.{h,cpp}` + `ports/SceneTreeDataSource.{h,cpp}`

使用的 Engine 类型与 API：
- `Eg::SceneManager*`（经 `ports->sceneEditService2D()->sceneManager()`）：
  - `addObserver/removeObserver`（`SceneNotifier::IObserver`，订阅场景变更）；
  - `groupManager().topologyRevision()`、`.`findGroup(id)`、`getEntityCount()`、`structureRevision()`、`currentRevision()`、`findEntityById(id)`；
  - `SceneTreeBuilder2D` 静态构建 API（`buildTopology`、`rowMeta`、`groupMembers`）——内部实现，数据源应通过干净能力取行数据。
- `LayerManager*`（经 `ports->layerManager()`）：`rowMeta` 需要按图元取图层信息。
- 3D（仅 `BUILD_UI3D`）：`Eg::SceneManager3D*`、`SceneMonitor3D*`（`SceneMonitor3D::sceneChanged` 信号）。
- `ports/CompositionPorts` 的 `sceneEditService2D()`、`layerManager()`、`setWorkbenchIdProvider` 等逐个替换为 `Services` 域接口（见 §3–§5）。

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

## 3. 定稿决策表

> 本节起（§3–§11）为唯一实施依据；原草案中冲突的接口草稿（`ISceneTreeSceneSource`、`setStateChangedHandler`、`subscribe/unsubscribe`、`OperationBus::run` 急停等）已删除。

| # | 议题 | 定稿结论（照此实现） | 解决的问题 |
|---|---|---|---|
| D1 | 通知机制 | 统一 RAII 订阅：`std::unique_ptr<IXxxSubscription> subscribeChanged(std::function<void()> handler)`。**禁止**单槽 `setXxxHandler`、**禁止** `subscribe()/unsubscribe()` 配对、**禁止**新接口返回裸 `QObject*`。handler 为空返回 `nullptr`；句柄析构即退订；支持多订阅者互不覆盖；回调期间增删订阅安全（先拷贝再遍历，同 `UiCad/src/Services/SelectionEvents.cpp:26-34`）。 | 原草案 4 套通知风格并存，且新接口全选单槽回调 |
| D2 | 命令状态桥事件源 | `ICommandExecutor` **不新增任何通知**。`IEditHistory` 增 `subscribeChanged`（撤销栈变化 + 操作成功完成，含 2D/3D 总线）；`ILayerService` 以 `subscribeChanged` 取代 `changeNotifier()`；`IDocumentService` 增 `subscribeSceneChanged`（弃用 `changeNotifier()`）；`ISafetyService` 以 `subscribeChanged` 取代 `stateNotifier()`。 | 原草案给执行器塞状态通知，与 `IEditHistory`/`commandState()` 职责重叠 |
| D3 | 场景树接口 | 拆成查询口与事件口：`ISceneTree2D` + `ISceneTreeEvents2D`、`ISceneTree3D` + `ISceneTreeEvents3D`，新公共头 `UiCad/include/UiCad/SceneTree.h`。3D 为独立接口并带 `isAvailable()`，公共头不出现 `#if BUILD_UI3D`。 | 原胖接口三合一、2D/3D 靠复制接口扩展、命名与 P1 计划不一致 |
| D4 | 场景树写能力 | 补 `setVisible(EntityId target, bool visible)`：`target` 可为图元或群组，群组展开由实现内部完成（原 `SceneTreeBinding.cpp:181-225` 的逻辑下沉）。 | 原草案遗漏显隐写能力 |
| D5 | 行元图层信息 | `rowMeta` 内部求值，不暴露 `LayerManager`。 | 避免客户感知图层管理器 |
| D6 | 3D 场景/监视器归属 | 不走 `IMultiDocumentHost`，不扩展它；`ISceneTree3D/Events3D` 实现放 `UiCad/src/Client/SceneTree/SceneTreeSource3D.*`，内部用 `DefaultViewportFactory::services3D()` 的 `sceneManager()/sceneMonitor()/sceneEditService()`；`BUILD_UI3D` 关闭时 `isAvailable()==false`、`buildModel()` 返回空模型。 | 原草案未决 |
| D7 | 急停与开始加工入口 | 急停 → `ISafetyService::triggerEmergencyStop()`（内部 = 设备急停 + 中止运行中作业 + 锁存控制器，顺序同 `UiCad/src/Composition/LaserOperationRegistry.cpp:175-190`）；复位确认 → `ISafetyService::confirmReset()`；开始加工 → `ICommandExecutor::execute2D("laser.start_process", {})`（`UiShell/customers/April/ui.json:1991` 已定义，路由到 `Laser_StartProcess`）。**不再使用 `OperationBus::run`**；急停路径不经过字符串命令。 | 原草案把安全关键动作降级为字符串命令路由，且漏掉状态机查询面 |
| D8 | 类型与命名 | 统一 `CadUi::EntityId`（`UiCad/Ports/EntityId.h`，`std::int64_t`），字符串解析用 `CadUi::parseEntityId`；`findEntityById -> bool` 改名 `hasEntity`；接口名见 §4。 | 原草案三套 id 类型混用、`findEntityById` 名不副实 |
| D9 | 3D 属性/选择/视口就绪 | `IViewService` 增 `isAvailable()/isThreeD()/setThreeD()`；`Services::selection()` 返回当前形态对应的选择服务（3D 时为 `SelectionService3D`）；3D 属性会话搬进 `PropertyTarget` 内部（按 `isThreeD()` 分支），客户不感知；`IViewportServices` 删除，`viewportWired` 改 `services.view().isAvailable()`。 | 原草案未决，且把 3D 分支留在客户适配器 |
| D10 | 文件落点与构建 | 公共头：`UiCad/include/UiCad/SceneTree.h`（新）+ §4 列出的既有头；实现：`UiCad/src/Client/{SceneTree,FileDrop,CommandState,StandardPanelAdapters,Safety}/`；装配：`UiCad/src/Services/CadServices.{h,cpp}`；`UiCad/CMakeLists.txt` 增 `src/Client/**` glob（见 5-H）。 | 原草案未写公共头落点与构建接入 |
| D11 | 场景树面板归属 | `SceneTreePanel` 一并迁入 UiCad：公共头 `UiCad/include/UiCad/Kit/SceneTreePanel.h`（类 `CadUi::SceneTreePanel`，仅依赖 Qt + UiCad Kit），实现 `UiCad/src/Client/SceneTree/SceneTreePanel.cpp`；April `PanelFactory` 与 `UiShell/tests` 两个用例同步改 include/命名空间，行为不变。 | 原草案让迁入 UiCad 的绑定直接 include 客户面板头（反向依赖，无法编译） |

## 4. 公共头改动定稿（`UiCad/include/UiCad/`，已完成）

### 4.1 `Edit.h`（替换整个文件，已完成）

```cpp
#pragma once

#include <functional>
#include <memory>

namespace CadUi
{
class IEditHistorySubscription
{
public:
    virtual ~IEditHistorySubscription() = default;
};

// 撤销/重做窄接口：状态、操作与状态变化订阅。
class IEditHistory
{
public:
    virtual ~IEditHistory() = default;

    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual void undo() = 0;
    virtual void redo() = 0;

    // 编辑状态变化：撤销栈变化（原 OperationBus::undoStateChanged），
    // 或一次操作成功完成（原 OperationBus::operationCompleted(success == true)）。
    // 2D 与 3D（BUILD_UI3D）总线并入同一订阅；同一轮事件循环可能连发多次，
    // 合并由订阅方负责（CommandStateBridge 用 0ms 单发定时器）。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<IEditHistorySubscription> subscribeChanged(std::function<void()> handler) = 0;
};
}
```

### 4.2 `Layers.h`（替换整个文件，已完成）

```cpp
#pragma once

#include <functional>
#include <memory>

class QWidget;

namespace CadUi
{
class ILayerSubscription
{
public:
    virtual ~ILayerSubscription() = default;
};

class ILayerService
{
public:
    virtual ~ILayerService() = default;

    // 图层变化订阅：图层属性变更 / 显隐变更 / 图层删除
    // （原 QtLayerManagerBridge::sigLayerChanged / sigLayerVisibilityChanged / sigLayerRemoved）。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<ILayerSubscription> subscribeChanged(std::function<void()> handler) = 0;

    virtual int currentLayerId() const = 0;
    virtual bool setCurrentLayer(int layerId) = 0;
    // 无选中：选中该层全部图元；有选中：把选中图元移动到该层。
    virtual bool applyLayerActivation(int layerId) = 0;
    virtual void openLayerManager(QWidget* parent) = 0;
};
}
```

### 4.3 `Document.h`（只改 `IDocumentService`，其余不动，已完成）

```cpp
#include <functional>
#include <memory>

namespace CadUi
{
class IDocumentSubscription
{
public:
    virtual ~IDocumentSubscription() = default;
};

class IDocumentService
{
public:
    virtual ~IDocumentService() = default;
    virtual int currentDocumentId() const = 0;

    // 场景内容/结构变化通知（等价旧 SceneMonitor::sceneChanged）：当前文档 2D 场景，
    // 以及 BUILD_UI3D 下 3D 场景变更（SceneMonitor3D::sceneChanged）。
    // 选择变化不在本订阅内，走 ISelectionEvents。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<IDocumentSubscription> subscribeSceneChanged(std::function<void()> handler) = 0;

    // 弃用（P1 WP4 删除）：返回 QObject* 要求调用方知道具体信号名。
    // 新代码只用 subscribeSceneChanged / changeStream()。
    virtual QObject* changeNotifier() = 0;
    // 场景变更流；未接线时返回 nullptr（调用方应退化为全量刷新）。
    virtual IDocumentChangeStream* changeStream() = 0;
};
}
```

### 4.4 `Safety.h`（替换整个文件，已完成）

```cpp
#pragma once

#include <functional>
#include <memory>

namespace CadUi
{
enum class SafetyState
{
    Normal,
    EmergencyStopped,
    ResetConfirmed,
};

class ISafetySubscription
{
public:
    virtual ~ISafetySubscription() = default;
};

// 安全域窄接口：只读态与急停状态机由安全策略驱动（急停、许可等）。
// 共享层只读状态，不承担安全职能。
class ISafetyService
{
public:
    virtual ~ISafetyService() = default;

    virtual bool isAvailable() const = 0;

    // 当前是否只读；未接线时为 false。
    virtual bool isReadOnly() const = 0;
    // 仅 readOnly == true 生效：等价 triggerEmergencyStop()；传 false 被忽略
    // （退出只读只能由物理复位 + 复位确认完成）。
    virtual void setReadOnly(bool readOnly) = 0;

    // 触发急停：设备关光/停机 + 中止运行中作业 + 锁存界面状态机。
    // 顺序不可颠倒（等价旧 OperationBus::run(OperationId::Laser_EmergencyStop)）。
    virtual void triggerEmergencyStop() = 0;

    // 急停状态机（原 EmergencyStopController 的只读查询面）。
    virtual SafetyState state() const = 0;
    virtual bool canConfirmReset() const = 0;
    // 复位确认：仅清软件闭锁，不开光。
    virtual bool confirmReset() = 0;
    virtual bool isPhysicalResetObserved() const = 0;
    virtual bool isMonitoringAvailable() const = 0;

    // 状态变化订阅：state / physicalResetObserved / monitoringAvailable 任一变化触发。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<ISafetySubscription> subscribeChanged(std::function<void()> handler) = 0;
};
}
```

### 4.5 `View.h`（`IViewService` 追加三个方法，其余不动，已完成）

```cpp
    // 组合根是否已装配 2D 文档与操作总线（原 IViewportServices::hasSceneDocument2D/hasOperationBus）。
    virtual bool isAvailable() const = 0;
    // 当前视口形态：客户切换视口时上报；属性/选择/场景树适配器据此选择 2D/3D 域实现。
    virtual bool isThreeD() const = 0;
    virtual void setThreeD(bool threeD) = 0;
```

### 4.6 `SceneTree.h`（新公共头，全文，已完成）

```cpp
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "UiCad/Kit/SceneTreeModel2D.h"
#include "UiCad/Kit/SceneTreeModel3D.h"
#include "UiCad/Ports/EntityId.h"

namespace CadUi
{
class ISceneTreeSubscription
{
public:
    virtual ~ISceneTreeSubscription() = default;
};

// 2D 场景树能力（只读查询 + 显隐写）。
// 实现：UiCad/src/Client/SceneTree/SceneTreeSource2D.{h,cpp}（内部包装 SceneManager/LayerManager/SceneTreeBuilder2D）。
class ISceneTree2D
{
public:
    virtual ~ISceneTree2D() = default;

    // 2D 场景是否可用；未装配时 false，其余查询返回空值。
    virtual bool isAvailable() const = 0;

    // 增量合并判据（等价旧 SceneManager::groupManager().topologyRevision() / structureRevision() /
    // getEntityCount() / findEntityById(id) != nullptr）。
    virtual std::uint64_t topologyRevision() const = 0;
    virtual std::uint64_t structureRevision() const = 0;
    virtual std::size_t entityCount() const = 0;
    virtual bool hasEntity(EntityId id) const = 0;

    // 全量拓扑 / 单行元 / 群组成员（纯值返回，客户不见 SceneTreeBuilder2D）。
    virtual SceneTreeTopology2D buildTopology() const = 0;
    virtual SceneTreeRowMeta2D rowMeta(const SceneTreeRow2D& row) const = 0;
    virtual QVector<SceneTreeRow2D> groupMembers(EntityId groupId) const = 0;

    // 显隐切换（可撤销）：target 为图元或群组 id；群组由实现展开为全体成员。
    virtual void setVisible(EntityId target, bool visible) = 0;
};

// 2D 场景变更订阅（等价旧 SceneManager 观察者 onSceneChanged，优先级 SceneTree）。
class ISceneTreeEvents2D
{
public:
    virtual ~ISceneTreeEvents2D() = default;
    // handler 为空返回 nullptr；返回句柄析构即退订；可多订阅。
    virtual std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) = 0;
};

// 3D 场景树能力：整树重建（无增量修订号）。BUILD_UI3D 关闭时 isAvailable()==false。
class ISceneTree3D
{
public:
    virtual ~ISceneTree3D() = default;
    virtual bool isAvailable() const = 0;
    virtual SceneTreeModel3D buildModel() const = 0;
    // 显隐切换（可撤销）：target 为 3D 图元 id。
    virtual void setVisible(EntityId target, bool visible) = 0;
};

// 3D 场景变更订阅（SceneMonitor3D::sceneChanged）。
class ISceneTreeEvents3D
{
public:
    virtual ~ISceneTreeEvents3D() = default;
    virtual std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) = 0;
};
}
```

### 4.7 `Services.h`（追加访问器与包含，已完成）

```cpp
#include "UiCad/SceneTree.h"   // 新增

class Services
{
public:
    ...
    // 场景树域（实现：UiCad/src/Client/SceneTree/SceneTreeSource2D.* / SceneTreeSource3D.*）。
    virtual ISceneTree2D& sceneTree2D() = 0;
    virtual ISceneTreeEvents2D& sceneTreeEvents2D() = 0;
    virtual ISceneTree3D& sceneTree3D() = 0;
    virtual ISceneTreeEvents3D& sceneTreeEvents3D() = 0;
};
```

**`selection()` 语义定稿**（D9）：返回“当前视口形态”对应的 `ISelectionService&`——`view().isThreeD()` 且 `BUILD_UI3D` 时返回 `services3D().selectionService()`，否则返回 2D 选择服务；未接线时返回空实现。客户与面板适配器一律只调 `services.selection()`，不再自己判断 2D/3D。

**`Commands.h` 不改**（不新增状态通知）；**`Properties.h`、`Selection.h` 不改**。

### 4.8 `Files.h`（`IImportExport` 追加两个方法，其余不动，已完成）

```cpp
    // 是否为图片扩展名（如 "png"/"jpg"；不含点）。拖放据此在 importImageAt 与
    // importFileWithProgress 之间分流（原 ImportService::isImageExtension）。
    virtual bool isImageExtension(const QString& extension) const = 0;
    // 带进度对话框的同步导入（内部局部事件循环；原 ImportProgressRunner::run）。
    // 未接线或导入服务缺失时回退为 importFile(path, options)。
    virtual ImportResult importFileWithProgress(const QString& path, const FileImportOptions& options,
                                                QWidget* parent) = 0;
```

- `FilesAdapter` 增 `IsImageExtensionCallback = std::function<bool(const QString&)>` 与 `ImportWithProgressCallback = std::function<ImportResult(const QString&, const FileImportOptions&, QWidget*)>` 及对应 setter。
- `NullImportExport`：`isImageExtension` 返回 `false`；`importFileWithProgress` 回退 `importFile(path, options)`。
- `CadServices` 构造时绑定（`Import/*` 头只在此处 include，`src/Client` 不接触）：
  - `isImageExtension` → `ImportService::isImageExtension(extension)`；
  - `importFileWithProgress` → `ImportService* svc = root.importService(); if (!svc) return importFile(path, options);` 否则 `ImportContext context; context.sourcePath = path;` 组装 `ImportOptions` 后 `return toCadUiImportResult(ImportProgressRunner::run(svc, context, opts, parent));`。

## 5. 内部实现定稿（UiCad 内，可 include Engine，已完成）

### A. `UiCad/src/Services/EditHistory.{h,cpp}`（已完成）

```cpp
class EditHistory final : public IEditHistory
{
public:
    using StateCallback = std::function<bool()>;
    using ActionCallback = std::function<void()>;
    using SubscribeCallback = std::function<std::unique_ptr<IEditHistorySubscription>(std::function<void()>)>;

    EditHistory(StateCallback canUndo, StateCallback canRedo,
                ActionCallback undo, ActionCallback redo,
                SubscribeCallback subscribe);

    bool canUndo() const override;
    bool canRedo() const override;
    void undo() override;
    void redo() override;
    std::unique_ptr<IEditHistorySubscription> subscribeChanged(std::function<void()> handler) override;

private:
    StateCallback m_canUndo, m_canRedo;
    ActionCallback m_undo, m_redo;
    SubscribeCallback m_subscribe;
};
```

- 删除 `changeNotifier()` 与 `QObject* m_notifier`。
- `subscribeChanged`：`if (!handler) return {}; return m_subscribe ? m_subscribe(std::move(handler)) : nullptr;`
- `CadServices.cpp` 构造 `m_history` 时第 5 个实参由 `root.operationBus()` 改为 lambda：
  - 连接 `root.operationBus()` 的 `&OperationBus::undoStateChanged`（直接转发）与 `&OperationBus::operationCompleted`（`success == true` 才转发）；
  - `#if BUILD_UI3D` 再连接 `m_defaultViewportFactory.services3D().operationBus()` 的 `&OperationBus3D::undoStateChanged` 与 `&OperationBus3D::operationCompleted`（`success == true` 才转发）；
  - 返回的句柄持有 `QList<QMetaObject::Connection>`，析构时逐一 `QObject::disconnect`；总线为空时返回 `nullptr`。
- 更新 `UiCad/Test/tstEditHistory.cpp`（原第 25 行断言 `changeNotifier()`，改为断言 `subscribeChanged` 的触发/退订语义）。

### B. `UiCad/src/Services/LayerService.{h,cpp}`（已完成）

- 删除 `changeNotifier()`。
- 新增 `subscribeChanged`：取 `m_root.layerManagerBridge()`；为空返回 `nullptr`；否则返回句柄，内部以 `bridge` 为上下文 `connect` 三个信号（`sigLayerChanged`、`sigLayerVisibilityChanged`、`sigLayerRemoved`）到同一 `handler`，句柄析构时 `disconnect`。

### C. `UiCad/src/Services/CadServices.cpp` → `DocumentService::subscribeSceneChanged`（已完成）

- 2D：共享扇出表（`QHash<int, std::function<void()>>` + 自增 id，同 `SelectionEvents`）；首个订阅者加入时创建 `Eg::SceneNotifier::IObserver`（`onSceneChanged` → 扇出）并 `scene->addObserver`；最后一个退订或 `DocumentService` 析构时 `removeObserver`。`root.sceneManager()` 为空时返回 `nullptr`。
- `DocumentService` 构造签名改为 `(ApplicationCompositionRoot& root, CadPorts::DefaultViewportFactory& factory)`（`m_defaultViewportFactory` 是 `CadServices` 成员、声明在 `m_documents` 之前，构造时已存在）；**不缓存** 3D 指针，每次 `subscribeSceneChanged` 现取 `factory.services3D()`。
- 3D（`#if BUILD_UI3D`）：`SceneMonitor3D* monitor = factory.services3D().sceneMonitor()` 非空时，`connect(monitor, &SceneMonitor3D::sceneChanged, monitor, 扇出)`，连接随 monitor 销毁自动断开；句柄析构时 `disconnect`。monitor 为空（`BUILD_UI3D=OFF` 或 3D 未装配）时仅保留 2D 扇出。
- `changeNotifier()` 保留原实现（返回 `root.operationBus()`），仅作弃用兼容。

### D. `UiCad/src/Services/SafetyAdapter.{h,cpp}` + `CadServices.cpp`（已完成）

`SafetyAdapter` 扩展回调集（保持回调式、可单测）：

```cpp
using StateQuery = std::function<SafetyState()>;
using BoolQuery = std::function<bool()>;
using ConfirmResetCallback = std::function<bool()>;
using SubscribeCallback = std::function<std::unique_ptr<ISafetySubscription>(std::function<void()>)>;

void setStateQuery(StateQuery cb);
void setCanConfirmResetCallback(BoolQuery cb);
void setConfirmResetCallback(ConfirmResetCallback cb);
void setPhysicalResetObservedQuery(BoolQuery cb);
void setMonitoringAvailableQuery(BoolQuery cb);
void setSubscribeCallback(SubscribeCallback cb);
```

`CadServices` 构造时绑定到 `root.emergencyStopController()`：

- `state()` → `Normal / EmergencyStopped / ResetConfirmed` 映射；
- `canConfirmReset()`、`confirmReset()`、`isPhysicalResetObserved()`、`isMonitoringAvailable()` 直接转发；
- `subscribeChanged`：以 controller 为上下文连接 `stateChanged`、`physicalResetObservedChanged`、`monitoringAvailableChanged` 三信号到同一 `handler`；controller 为空返回 `nullptr`；
- `triggerEmergencyStop()` 回调（**顺序固定**，与 `LaserOperationRegistry` 的 `Laser_EmergencyStop` 操作一致）：
  1. `if (DeviceHost* host = m_root.deviceHost()) host->requestEmergencyStop();`
  2. `if (ProcessingJobService* job = m_root.processingJobService(); job && (job->isRunning() || job->isPaused())) { QString ignored; job->abortJob(ignored); }`
  3. `if (EmergencyStopController* safety = m_root.emergencyStopController()) safety->triggerEmergencyStop();`
- `CadServices::LaserJobService::requestEmergencyStop()` 改为 `m_safety.triggerEmergencyStop();`（消除两份实现）；`setReadOnly(true)` 同样走该入口，`setReadOnly(false)` 空操作。

### E. `UiCad/src/Client/SceneTree/SceneTreeSource2D.{h,cpp}`、`SceneTreeSource3D.{h,cpp}`（已完成）

`SceneTreeSource2D` 同时实现 `ISceneTree2D` 与 `ISceneTreeEvents2D`（构造接收 `ApplicationCompositionRoot&`，每次调用现取 `root.sceneEditService()` / `root.layerManager()`，**不缓存** Engine 指针）：

| 接口方法 | 内部实现 |
|---|---|
| `isAvailable` | `sceneEditService() && sceneEditService()->sceneManager()` |
| `topologyRevision` | `scene->groupManager().topologyRevision()` |
| `structureRevision` | `scene->structureRevision()` |
| `entityCount` | `scene->getEntityCount()` |
| `hasEntity(id)` | `scene->findEntityById(id) != nullptr` |
| `buildTopology` | `SceneTreeBuilder2D::buildTopology(scene)` |
| `rowMeta(row)` | `SceneTreeBuilder2D::rowMeta(scene, layers, row)` |
| `groupMembers(id)` | `SceneTreeBuilder2D::groupMembers(scene, id)` |
| `setVisible(target, v)` | `groupManager().findGroup(target)` 非空 → 收集 `group->flatten()` 的成员 id，否则 `{target}`；`edit->setEntitiesVisible(ids, v)` |
| `subscribeChanged` | 共享扇出表；首个订阅者时创建 `Eg::SceneNotifier::IObserver`（`observerPriority() == Eg::ObserverPriority::SceneTree`，`onSceneChanged` → 扇出）并 `addObserver`；最后退订/析构时 `removeObserver`。无场景时返回 `nullptr`。 |

`SceneTreeSource3D` 实现 `ISceneTree3D` 与 `ISceneTreeEvents3D`（构造签名 `(CadPorts::DefaultViewportFactory& factory)`，每次调用现取 `factory.services3D()` 的 `sceneManager()/sceneMonitor()/sceneEditService()`，**不缓存** 3D 指针——`Viewport3DServices::setSceneManager()` 会整体重建 3D 服务）：

| 接口方法 | 内部实现 |
|---|---|
| `isAvailable` | `#if BUILD_UI3D` `services3D().sceneManager() != nullptr`；`#else` `false` |
| `buildModel` | `#if BUILD_UI3D` `SceneTreeBuilder3D::build(scene)`；`#else` `SceneTreeModel3D{}` |
| `setVisible(target, v)` | `#if BUILD_UI3D` `services3D().sceneEditService()->setEntitiesVisible({static_cast<Eg::EntityId>(target)}, v)`；`#else` 空操作 |
| `subscribeChanged` | `#if BUILD_UI3D` 以 `monitor` 为上下文连接 `SceneMonitor3D::sceneChanged`，句柄析构 `disconnect`；`#else` 返回 `nullptr` |

两者由 `CadServices` 以 `std::unique_ptr` 持有（`m_sceneTree2D`、`m_sceneTree3D`），`Services` 四个访问器分别返回其 `ISceneTree2D&`/`ISceneTreeEvents2D&`/`ISceneTree3D&`/`ISceneTreeEvents3D&`。

### F. `UiCad/src/Services/CadServices.cpp`：`importImageAt` 落地（删除 TODO，已完成）

- 复用已有 `UI/2D/Src/Adapter/ImageImporter.h`（`CadServices.cpp:25` 已 include，UI2D 目标已编译），**不新建 ImageImporter**。
- `ImportProgressRunner/ImportContext/ImportOptions/ImportService` 的 include 只出现在 `CadServices.cpp`（`Main/Src` 已在 UiCad PRIVATE include 路径、`CadApplication` 已 PRIVATE 链接）；`src/Client/**` 不 include `Import/*`。
- 替换 `m_files.setImportImageCallback` 空实现：

```cpp
m_files.setImportImageCallback([&root](const QString& path, double worldX, double worldY) -> CadUi::ImportResult {
    CadUi::ImportResult result;
    Eg::SceneManager* scene = root.sceneManager();
    SceneEditService* edit = root.sceneEditService();
    if (!scene || !edit)
    {
        result.error = QStringLiteral("No active 2D scene");
        return result;
    }
    const bool ok = ImageImporter::importFromFile(
        path, scene, root.layerManager(), QPointF(worldX, worldY), nullptr, edit);
    result.ok = ok;
    if (!ok)
        result.error = QStringLiteral("Image import failed: %1").arg(path);
    return result;
});
```

- **行为一致性**：旧 `FileDropHandler::importImage` 失败只 `qWarning` 不弹框，而 `ImageImporter::loadImage` 会 `QMessageBox::warning/information`。给 `ImageImporter::loadImage` 与三个 `importFromFile` 重载追加末尾参数 `bool showDialogs = true`，拖放路径传 `false`（`if (showDialogs) QMessageBox::...`），默认行为不变。

### G. `UiCad/src/Services/PropertyTarget`（3D 属性分支下沉）与 `ViewAdapter`（已完成）

- `ViewAdapter` 增：`bool m_threeD{false}`；`isThreeD()/setThreeD()` 读写它；`isAvailable()` 经注入的 `AvailableQuery = std::function<bool()>` 返回（新增 setter `setAvailableQuery(AvailableQuery)`，与现有 `setToggleQuery` 同风格；`CadServices` 绑定 `[&root] { return root.document2D() != nullptr && root.operationBus() != nullptr; }`，即原 `hasSceneDocument2D() || hasOperationBus()` 的等价）。
- `PropertyTarget` 构造改为 `(ApplicationCompositionRoot& root, CadPorts::DefaultViewportFactory& factory, std::function<bool()> isThreeD)`；`buildPropertyModel` / `createEditTarget` 在 `isThreeD()` 且 `BUILD_UI3D` 时现取 `factory.services3D()` 的 `sceneManager()/sceneEditService()` 构造 `EntityPropertyEditSession3D`（把 `CompositionRootAdapter.cpp:282-306` 的 3D 分支原样搬入；`sceneManager()==nullptr` 时回退 2D 会话），否则走现有 2D 会话。`CadServices.h` 成员声明把 `m_view` 移到 `m_properties` 之前，lambda 绑定 `[this] { return m_view.isThreeD(); }`。
- `CadServices::selection()` 按 4.7 的语义切换。

### H. `UiCad/src/Services/NullServices.h` 与 `UiCad/CMakeLists.txt`（已完成）

- `NullServices` 新增空实现（均为 `inline static` 成员）：
  - `NullSceneTree2D`：`isAvailable()=false`，revision/count 为 0，`hasEntity=false`，`buildTopology/groupMembers` 空，`rowMeta` 返回 `SceneTreeRowMeta2D{}`，`setVisible` 空操作；
  - `NullSceneTreeEvents2D/3D`、`NullSceneTree3D`（同上，`buildModel()` 空模型）、`NullSceneTreeEvents3D`：`subscribeChanged` 恒返回 `nullptr`；
  - `NullEditHistory::subscribeChanged`、`NullLayerService::subscribeChanged`、`NullDocumentService::subscribeSceneChanged`、`NullSafetyService::subscribeChanged` 均返回 `nullptr`；`NullSafetyService` 补 `state()=Normal`、`canConfirmReset()=false`、`confirmReset()=false`、`isPhysicalResetObserved()=false`、`isMonitoringAvailable()=false`；
  - `NullViewService` 补 `isAvailable()=false`、`isThreeD()=false`、`setThreeD` 空操作。
  - 约定：**所有 `subscribeChanged` 调用方必须容忍 `nullptr` 返回值**（视为无通知源，不接线）。
- `UiCad/CMakeLists.txt` 在 `_uicad_services_sources` 之后新增：

```cmake
file(GLOB_RECURSE _uicad_client_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Client/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Client/*.h")
```

  并把 `${_uicad_client_sources}` 加入 `target_sources(UiCad PRIVATE ...)`；`UiCadPublicHeaders` 门禁自动覆盖新公共头 `UiCad/SceneTree.h`（必须无 `../`、无 Engine 类型、无 `#if BUILD_UI3D`）。

### I. 场景树面板迁入（`SceneTreePanel`，见 D11，已完成）

- 移动：`UiShell/customers/April/panels/SceneTreePanel.{h,cpp}` → `UiCad/include/UiCad/Kit/SceneTreePanel.h`（公共头，类声明）+ `UiCad/src/Client/SceneTree/SceneTreePanel.cpp`（实现原样迁移）。
- 命名空间 `Apr` → `CadUi`；类名 `CadUi::SceneTreePanel`；实现 include 改为 `"UiCad/Kit/SceneTree.h"`、`"UiCad/Kit/SceneTreePanel.h"`、`"UiShell/Export.h"`（UiCad 经 PUBLIC `UiContract` 已可见 `UiShell/include`）；`LanguageManager` 来自 UICommon（UiCad PUBLIC 链接）。
- 公共头只暴露面板自身 API（构造、`setMode2D/setMode3D/appendTopLevelRows/appendTopLevelNodes/setSelectedIds/selectedIds/selectedIdNumbers/refreshRows/setRowsVisible/mode/setCommandState/setContextMenuHandler` 与信号），不含任何 Engine 类型。
- `SceneTreeBinding`/`SceneTreeDataSource` 直接 include `"UiCad/Kit/SceneTreePanel.h"`，`qobject_cast<SceneTreePanel*>` 与 `connect(panel, &SceneTreePanel::visibilityToggled, ...)` 保持不变（命名空间 `CadUi`）。
- April 侧改动（仅 3 处）：
  - `panels/PanelFactory.cpp`：include 改 `"UiCad/Kit/SceneTreePanel.h"`；`new Apr::SceneTreePanel` → `new CadUi::SceneTreePanel`；`&Apr::SceneTreePanel::selectionChanged` → `&CadUi::SceneTreePanel::selectionChanged`；`PanelFactory.h` 前向声明 `namespace CadUi { class SceneTreePanel; }`、成员 `QPointer<CadUi::SceneTreePanel>`；删除 `panels/SceneTreePanel.{h,cpp}`。
  - `UiShell/tests/unit/SceneTree/tstSceneTreePanel.cpp`、`UiShell/tests/unit/Customers/tstSceneTreeBindingWorkbench.cpp`：include/命名空间同步改 `CadUi`，断言不变（`UiShell/tests/CMakeLists.txt` 若直接列了面板源文件路径，改为指向新位置或移除——面板实现已随 UiCad 库链接）。

## 6. April 侧迁移定稿（`UiShell/customers/April/` → `UiCad/src/Client/`，逐文件，已完成）

### 6.1 场景树组（已完成）

- `UiCad/src/Client/SceneTree/SceneTreeDataSource.{h,cpp}`（由 `April/ports/` 迁入）：
  - 头文件只依赖 `UiCad/SceneTree.h`、`UiCad/Document.h`、`UiCad/Kit/SceneTree.h`、`UiCad/Kit/SceneTreePanel.h`（面板已迁入 UiCad，见 5-I）；删除 `Engine*/UI3D/*` include 与 `CompositionPorts`。
  - 基类去掉 `subscribe()/unsubscribe()/setChangeHandler()/notifyChanged()`——事件订阅由 `SceneTreeBinding` 通过 `ISceneTreeEvents2D/3D` 持有句柄完成。
  - `class Source2D final : public SceneTreeDataSource`，构造 `(ISceneTree2D& tree, IDocumentChangeStream* changes)`；`refresh` 用 `tree.buildTopology()`、`rowMeta`/`groupMembers` 回调直接转发给 `tree`（`tree` 由 `Services` 持有，寿命长于面板）；`applyIncremental` 把 `scene->groupManager().topologyRevision()` 等替换为 5-E 表中的 `tree.*` 方法，其余判定逻辑逐行保留（含 `pureAdd` 注释与语义）。
  - `class Source3D` 构造 `(ISceneTree3D& tree)`；`isValid()` → `tree.isAvailable()`；`refresh` → `panel.setMode3D(tree.buildModel())`。
  - 工厂：`makeSceneTreeDataSource2D(Services&)` 用 `services.sceneTree2D()` 与 `services.documents().changeStream()`；`makeSceneTreeDataSource3D(Services&)` 用 `services.sceneTree3D()`。**不再 `dynamic_cast<CompositionPorts*>`**。
- `UiCad/src/Client/SceneTree/SceneTreeBinding.{h,cpp}`：
  - `attach(Services& services, AA::IShellRuntime* runtime)`（删除 `CompositionRootAdapter*` 参数与 `m_ports/m_adapter/m_scene/m_layers` 成员）。
  - 2D 源：`services.sceneTree2D().isAvailable()` 时 `makeSceneTreeDataSource2D(services)`，并 `m_events2D = services.sceneTreeEvents2D().subscribeChanged([this]{ scheduleRefresh(); })`；3D 同理用 `sceneTree3D()/sceneTreeEvents3D()`。`detach()` 重置两个订阅句柄与数据源。
  - `visibilityToggled(id, visible)`：`auto eid = CadUi::parseEntityId(id.toStdString()); if (!eid) return;` 然后 `m_threeD ? m_services->sceneTree3D().setVisible(*eid, visible) : m_services->sceneTree2D().setVisible(*eid, visible);`（群组展开已在 UiCad 实现内）。
  - 其余（`setThreeD`、`scheduleRefresh` 16ms、`refresh/refresh3D/applyIncremental`、`findPanel/attachPanel`）保持不变；`findPanel` 的 `qobject_cast<SceneTreePanel*>` 指向 `CadUi::SceneTreePanel`（`UiCad/Kit/SceneTreePanel.h`）。

### 6.2 文件拖放组（已完成）

- `UiCad/src/Client/FileDrop/FileDropHandler.{h,cpp}`（由 `April/ports/` 迁入）：
  - 删除 `#include "UiCad/Ports/CompositionPorts.h"`、`Engine2D/*`、`UI2D/Operation/*`、`Import/ImportService.h`、`Import/ImportProgressRunner.h`、`Import/ImportOptions.h`、`Import/ImportContext.h`、`UiCad/Ports/Image.h`；头文件只留 `UiCad/Services.h` 前向声明与 Qt 类型。
  - 扩展名过滤：`m_services->files().importableExtensions(m_workbenchId)`（`setCurrentWorkbenchId` 保留）。
  - 图片判断：`if (m_services->files().isImageExtension(ext))`（原 `ImportService::isImageExtension(ext)`）。
  - 图片分支：删除 `FileDropHandler::importImage` 整个实现与 `loadRgbaImage/readImageInfo/pixelsToMillimeters` 辅助；改 `const ImportResult r = m_services->files().importImageAt(filePath, anchor.x(), anchor.y()); ok = r.ok;`（失败 `qWarning` 打印 `r.error`）。
  - 普通文件：删除 `ImportOptions/ImportContext/ImportProgressRunner` 局部组装；改 `const ImportResult r = m_services->files().importFileWithProgress(filePath, FileImportOptions{false, true}, QApplication::activeWindow());`（`r.ok` / `r.error`）。
  - 删除 `sceneManager2D()/layerManager()` 调用与 `AprImage`/`LayerManager` 依赖。

### 6.3 命令状态桥（已完成）

- `UiCad/src/Client/CommandState/CommandStateBridge.{h,cpp}`（由 `April/ports/` 迁入，命名空间 `CadUi`）：
  - 删除 `struct CommandStateSources` 与所有 Engine/OperationBus include。
  - `void attach(std::function<void()> refresh, Services& services);` 实现：

```cpp
void CommandStateBridge::attach(std::function<void()> refresh, Services& services)
{
    detach();
    m_refresh = std::move(refresh);
    if (!m_refresh)
        return;
    const auto cb = [this]() { requestRefresh(); };
    m_historySub = services.history().subscribeChanged(cb);
    m_layerSub = services.layers().subscribeChanged(cb);
    m_documentSub = services.documents().subscribeSceneChanged(cb);
    m_selectionSub = services.selectionEvents().subscribeSelectionChanged(cb);
    refreshNow();   // 回绑时先同步一次，避免按钮停留在默认禁用态
}
```

  - `detach()`：停 0ms 定时器，四个句柄 `.reset()`，`m_refresh = nullptr`。
  - 保留 `requestRefresh()` 的 0ms 单发定时合并与 `refreshNow()` 语义（原 `CommandStateBridge.cpp:21-23,121-133`）。
  - 删除 `m_connections/m_sceneMonitor2D`（SceneMonitor 的 `selectionChanged` 已由 `selectionEvents` 覆盖；`sceneChanged` 已由 `documents().subscribeSceneChanged` 覆盖）。
- `April/ports/CommandStateBridgeRuntime.{h,cpp}`：仅依赖 `IShellRuntime`，无 Engine 依赖，保留在 April；`CustomerModule.cpp` 调用改为 `commandStateBridge->attach(makeRefreshCommandsCallback(shellRuntime), *wiring.services);`。

### 6.4 组合根适配（面板适配器，已完成）

- 新建 `UiCad/src/Client/PanelServices.h`（P1 内部头，P2 提升为 `UiCad/Client/PanelServices.h`）：定义 `IPropertyPanel`、`ILayerPanel`、`ISelectionPanel`，方法集与原 `IPropertyPanelServices`/`ILayerPanelServices`/`ISelectionServices` 相同，但**不出现** `LayerManager*`、`QtLayerManagerBridge*`、`ISelectionServices`（改用 `ISelectionPanel`）等 Engine 类型：
  - `IPropertyPanel`：`PropertyModel buildPropertyModel(const QStringList&) const`、`std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList&)`；
  - `ILayerPanel`：`int currentLayerId() const`、`bool setCurrentLayer(int)`、`bool applyLayerActivation(int)`、`void openLayerManager(QWidget*)`、`std::unique_ptr<ILayerSubscription> subscribeChanged(std::function<void()>)`；
  - `ISelectionPanel`：`std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()>)`、`QStringList selectedEntityIds() const`、`void setSelectedEntityIds(const QStringList&)`、`void notifySelectionChanged()`。
- `UiCad/src/Client/StandardPanelAdapters/PropertyPanelAdapter.{h,cpp}`：全部转发 `services.properties()`（3D 由 `PropertyTarget` 内部处理）；不再有 `setThreeD`。
- `.../LayerPanelAdapter.{h,cpp}`：全部转发 `services.layers()`；`subscribeChanged` 转发 `services.layers().subscribeChanged`；不再暴露 `layerManager()/layerManagerBridge()`。
- `.../SelectionPanelAdapter.{h,cpp}`：`selectedEntityIds()` 用 `services.selection().visitSelectedIds`（`collectSelectedIdString` 逻辑保留）；`setSelectedEntityIds` 空则 `clear()`，否则 `selectMultiple`；`subscribeSelectionChanged/notifySelectionChanged` 转发 `services.selectionEvents()`；`setThreeD/isThreeD` 转发 `services.view()`。
- `hasSceneDocument2D()/hasOperationBus()` 删除：`April/CompositionRoot.cpp:282` 改 `const bool viewportWired = services.view().isAvailable();`；`IViewportServices.h` 删除。
- `April/panels/PanelFactory.cpp`：图层色块改走 `CadUi::createLayerColorBar(parent, services)`（P1 计划 §3.3 交付的 Kit 工厂；若尚未就绪，本 WP 只切换接口、色块接线留 TODO 并登记到 WP2 完成清单，不得保留 `layerManagerBridge()` 直连）。

### 6.5 急停组（已完成）

- `UiCad/src/Client/Safety/EmergencyStopOverlay.{h,cpp}`（由 `April/ports/` 迁入，命名空间 `CadUi`）：
  - 构造签名：`EmergencyStopOverlay(ISafetyService& safety, std::function<void()> startRequest, QWidget* parent = nullptr)`；成员 `ISafetyService* m_safety`、`std::unique_ptr<ISafetySubscription> m_stateSub`、`std::function<void()> m_startRequest`。
  - 删除 `#include "../../../../UiCad/src/UI/Safety/EmergencyStopController.h"` 与所有控制器类型引用。
  - `updateUi()/syncVisibility()`：用 `m_safety->state()`（`SafetyState`）、`canConfirmReset()`、`isPhysicalResetObserved()`、`isMonitoringAvailable()` 替换原控制器查询；文案与显隐规则逐行保留（`EmergencyStopped` / `ResetConfirmed` / `Normal` 三分支）。
  - 构造时 `m_stateSub = m_safety->subscribeChanged([this] { updateUi(); });`（替换两条 `connect(controller, ...)`）。
  - 急停按钮：`m_safety->triggerEmergencyStop();`；复位确认按钮：`if (m_safety->confirmReset()) updateUi();`；开始按钮：`if (m_safety->state() == SafetyState::ResetConfirmed && m_startRequest) m_startRequest();`。
  - 保留 `emergencyButton()/confirmResetButton()/startLaserButton()/stepsLabel()/safetyNoticeLabel()` 访问器与 `EmergencyStopFeature::kEnabled` 判断位置（在 binding）。
- `UiCad/src/Client/Safety/EmergencyStopShellBinding.{h,cpp}`：
  - `void attach(AA::IShellRuntime* runtime, Services& services);` 持有 `ISafetyService* m_safety`（不持有 Services 引用，避免悬空）；`EmergencyStopFeature::kEnabled` 为 false 或 `!services.safety().isAvailable()` 时 `qCritical` 并返回（保留原日志语义）。
  - 创建浮层：`m_overlay = std::make_unique<EmergencyStopOverlay>(services.safety(), [&services]() { services.commandExecutor().execute2D(QStringLiteral("laser.start_process"), {}); });`
  - 状态订阅：`m_stateSub = services.safety().subscribeChanged([this] { if (m_runtime && m_safety) m_runtime->setSafetyReadOnly(m_safety->isReadOnly()); });` 并首次 `runtime->setSafetyReadOnly(safety.isReadOnly())`；`detach()` 重置 `m_stateSub`。
  - 删除 `OperationBus*`、`OperationId::Laser_*`、`EmergencyStopController*` 全部引用与 include。
- `April/CustomerModule.cpp`：`bindEmergencyStop(shellRuntime)` 改为 `emergencyStop->attach(shellRuntime, *wiring.services);`；`CustomerModule.cpp:124-146` 的 `CommandStateSources` 组装整段删除，改为 `commandStateBridge->attach(makeRefreshCommandsCallback(shellRuntime), *wiring.services);` 与 `sceneTree.attach(*wiring.services, shellRuntime);`。

## 7. 生命周期与所有权约定

1. 所有实现由 `CadServices` 以值/`unique_ptr` 持有，寿命 ≥ `Runtime`；`Services&` 只在 `Runtime::build()` 成功后有效，`Runtime` 析构后任何端口/订阅句柄不得再使用。
2. 订阅句柄（`unique_ptr<IXxxSubscription>`）由订阅方持有，**声明位置必须在被订阅对象的生命周期内**；面板/绑定类析构时先 `.reset()` 句柄再释放其它成员。
3. 实现内部用 `QObject::connect(..., context, ...)` 时，`context` 取被观察的 QObject（bridge / monitor / controller），使其销毁时连接自动断开；非 QObject 源（`SceneNotifier` 观察者）由实现管理 attach/detach。
4. 回调触发时不得在回调内销毁发送方；实现扇出前先拷贝 handler 列表（同 `SelectionEvents.cpp`）。
5. 所有端口方法不抛异常；不可用/未接线时返回空值（`nullptr`、`false`、空模型、`-1`），由调用方容忍。
6. 3D 服务（`Viewport3DServices`）由 `DefaultViewportFactory::services3D()` 持有，`setSceneManager3D()` 会整体重建 `sceneMonitor()/sceneEditService()/selectionService()/operationBus()`。因此 3D 相关实现（`SceneTreeSource3D`、`DocumentService` 的 3D 扇出、`PropertyTarget`、`Services::selection()`）一律**按调用现取**，不缓存 3D 指针；3D 订阅绑定调用时的 `SceneMonitor3D` 实例。`CadServices` 构造尾部完成 `setSceneManager3D`，客户在 `Runtime::build()` 之后才 attach，满足“订阅时 3D 服务已稳定”；若运行期再次 `setSceneManager3D`，调用方必须重新订阅（重建 `m_events3D` 等句柄）。

## 8. NullServices 契约

- `NullServices` 必须实现 §4 全部新增方法（见 5-H）；`subscribeChanged/subscribeSceneChanged/subscribeSelectionChanged` 返回 `nullptr`；`sceneTree2D()/sceneTree3D()` 的 `isAvailable()` 为 `false`；`view().isAvailable()` 为 `false`；`selection()` 返回空选择服务。
- 任何调用方拿到 `nullptr` 订阅句柄都视为“无通知源”，不视为错误。

## 9. 实施顺序（已完成：S1–S5）

1. **S1 公共头 + 空实现（已完成）**（§4 全部头、5-H、CMake glob）：保证 `UiCad` 与测试目标可编译。
2. **S2 服务实现（已完成）**（5-A/B/C/D/E/F/G）：EditHistory、LayerService、DocumentService、SafetyAdapter、SceneTreeSource2D/3D、importImageAt、PropertyTarget/ViewAdapter/selection 切换。
3. **S3 客户迁移（已完成）**（§6 + 5-I）：先做 5-I 面板迁入（`SceneTreePanel` → UiCad，April `PanelFactory` 与两个面板测试同步改），再按 场景树 → 文件拖放 → 命令状态桥 → 面板适配器 → 急停 的顺序，每步可单独提交；每步完成后 April 可构建。
4. **S4 删除（已完成）**：`April/ports/{SceneTreeBinding,SceneTreeDataSource,FileDropHandler,CommandStateBridge,CompositionRootAdapter,EmergencyStopOverlay,EmergencyStopShellBinding,IViewportServices,IPropertyPanelServices,ILayerPanelServices,ISelectionServices}.{h,cpp}` 与 `April/algorithm/`（按 P1 计划 WP2 清单）；`UiCad/Ports/CompositionPorts.h`、`UiCad/src/Services/CompositionPorts.h` 删除留给 WP4，但本 WP 完成后 April 侧对 `CompositionPorts` 引用必须为 0。
5. **S5 门禁（已完成）**：P1 计划 WP4/WP5 的 `CheckLayers` 零容忍与结构断言。

## 10. 测试用例（已完成）

| 测试文件 | 必须覆盖 |
|---|---|
| `UiCad/Test/tstEditHistory.cpp`（改） | `subscribeChanged`：撤销栈信号触发；`operationCompleted(false)` 不触发、`true` 触发；空 handler 返回 `nullptr`；句柄析构后不再触发；两个订阅者互不影响 |
| `UiCad/Test/tstSafetyAdapter.cpp`（新） | `state/canConfirmReset/confirmReset/isPhysicalResetObserved/isMonitoringAvailable` 转发；`triggerEmergencyStop` 调用序 = 设备急停 → abortJob（仅 running/paused）→ 控制器锁存；三信号任一变化触发一次 `subscribeChanged`；句柄析构退订 |
| `UiCad/Test/tstSceneTreeSource.cpp`（新） | 2D：`buildTopology/rowMeta/groupMembers` 与 `SceneTreeBuilder2D` 输出逐字段一致；`setVisible` 对图元与群组（整组成员）生效且可撤销；`hasEntity/entityCount/structureRevision/topologyRevision` 随编辑变化；`subscribeChanged` 场景变更触发、句柄析构后不触发、多订阅者；`BUILD_UI3D=OFF` 时 `sceneTree3D().isAvailable()==false` 且 `buildModel()` 为空 |
| `UiCad/Test/tstCommandStateBridge.cpp`（新） | attach 后 history/layer/document/selection 任一源触发 → 事件循环处理后 refresh 恰好 1 次（0ms 合并）；detach 后不触发；重复 attach 不叠加；refresh 为空等同 detach |
| `UiCad/Test/tstFilesAdapter.cpp`（新/扩展） | `importImageAt` 成功插入位图并归当前图层、失败返回 `ok=false` 且 `error` 非空、不弹模态框（`showDialogs=false`）；`isImageExtension` 对 png/jpg 为 true、dxf 为 false；`importFileWithProgress` 在导入服务缺失时回退 `importFile` |
| `UiCad/Test/tstLayerService.cpp`（扩展） | `subscribeChanged` 三信号任一触发、句柄析构退订 |
| April 现有用例 | `UiTst*` 中拖放/场景树/命令态/急停/面板相关用例改走新入口，断言不变；`tstSceneTreePanel.cpp`、`tstSceneTreeBindingWorkbench.cpp` 改 include/命名空间到 `CadUi::SceneTreePanel`（D11），断言不变 |

> 完成记录：已新增 `UiCad/Test/tstSafetyAdapter.cpp`、`tstSceneTreeSource.cpp`、`tstCommandStateBridge.cpp`、`tstFilesAdapter.cpp`，扩展 `tstEditHistory.cpp`（含 `operationCompleted(false/true)`、`undoStateChanged`、空 handler 与 RAII 退订）和 `tstLayerService.cpp`（三信号扇出与退订）。客户侧改写 `tstSceneTreeBindingWorkbench.cpp`、`tstEmergencyStopShell.cpp`、`tstOperationCommandSink.cpp`、`tstArrayAlgorithmSlice.cpp`、`tstViewportContract.cpp`、`tstAlgorithmSchema.cpp`、`tstArrayCommandInterceptor.cpp`、`tstCommandStateBridge.cpp`。上述用例均已编译并纳入 ctest 通过。

## 11. 验收（已完成）

```bash
# 构建与测试
cmake --build build --target UiApril April
ctest --test-dir build -R 'UiTst|UiCad_|UiLayerCheck|UiBoundaryCheck|UiProfileCheck' --output-on-failure

# 结构断言（必须全空）
grep -rnE '#include\s*"Engine' UiShell/customers/April --include='*.h' --include='*.cpp' | grep -v /tests/
grep -rn 'CompositionPorts' UiShell/customers/April --include='*.h' --include='*.cpp' | grep -v /tests/
grep -rn 'OperationBus::run\|Laser_EmergencyStop' UiShell/customers/April --include='*.cpp' | grep -v /tests/
grep -rn 'setStateChangedHandler' UiCad UiShell/customers
```

最后一条必须无匹配（D1/D2 的约束）；`UiCad/include/UiCad/SceneTree.h` 必须通过 `UiCadPublicHeaders` 门禁（无 `../`、无 Engine 类型、无 `#if BUILD_UI3D`）。

> 验收结果（2026-12-18）：
>
> - `cmake --build build --target UiApril April`：通过；全量 `cmake --build build`：通过。
> - `ctest --test-dir build -R 'UiTst|UiCad_|UiLayerCheck|UiBoundaryCheck|UiProfileCheck|UiCadPublicHeaders' --output-on-failure`：62/62 通过（含 `UiCadPublicHeaders`、`UiLayerCheck`、`UiBoundaryCheck`、`UiProfileCheck`）。
> - 四条结构断言均为空：客户无 Engine include、无 `CompositionPorts`、无 `OperationBus::run`/`Laser_EmergencyStop`，`UiCad`/客户无 `setStateChangedHandler`。
> - 门禁清理：`UiShell/cmake/CheckLayers.cmake` 中 April 客户 Engine 债务条目已删除；`Tools/ui_boundary_allowlist.txt` 中迁移后失效的 5 条 allowlist 已删除；`UiCad/Client/*` 适配器头文件已提升为公共头，客户 CMake 私有 include 回落至 shrink-only 上限内。
