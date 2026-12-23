#pragma once

#include <functional>

#include "UiCad/ActiveSceneAccess.h"
#include "UiCad/Algorithms.h"
#include "UiCad/Commands.h"
#include "UiCad/Document.h"
#include "UiCad/Edit.h"
#include "UiCad/Files.h"
#include "UiCad/Layers.h"
#include "UiCad/Laser.h"
#include "UiCad/MultiDocument.h"
#include "UiCad/Properties.h"
#include "UiCad/Safety.h"
#include "UiCad/SceneTree.h"
#include "UiCad/Selection.h"
#include "UiCad/View.h"

class QString;

namespace CadUi
{
// Kit 域：共享 UI kit 的工厂入口。
// 具体 kit 类型随 UiCad/Kit/* 落地；这里先保留稳定的可用性查询。
class IKitFactory
{
public:
    virtual ~IKitFactory() = default;

    // kit 是否已接线；未接线客户返回 false。
    virtual bool isAvailable() const = 0;
};

// 客户可见的服务聚合：按域返回窄接口。
// 调用方只依赖接口；真实实现或 NullServices 在 UiCad 内部决定。
class Services
{
public:
    virtual ~Services() = default;

    virtual IDocumentService& documents() = 0;
    virtual ISelectionService& selection() = 0;
    virtual IPropertyTarget& properties() = 0;
    virtual IEditHistory& history() = 0;
    virtual IImportExport& files() = 0;
    virtual IViewService& view() = 0;
    virtual ISafetyService& safety() = 0;
    // 加工作业控制（启动/暂停/恢复/中止/急停）；未接线时 isAvailable() 为 false。
    virtual ILaserJobService* laserJobs() = 0;
    virtual IKitFactory& kit() = 0;
    virtual AA::ICommandCatalog& commandCatalog() = 0;
    virtual AA::ICommandInvoker& commandInvoker() = 0;
    virtual AA::ICommandState& commandState() = 0;

    virtual ICommandExecutor& commandExecutor() = 0;
    virtual ILayerService& layers() = 0;
    virtual ISelectionEvents& selectionEvents() = 0;
    virtual IAlgorithmHost& algorithms() = 0;
    virtual IMultiDocumentHost& multiDocument() = 0;
    virtual ISceneBinding& sceneBinding() = 0;

    // 最近文件与导出路径需要当前工作台/文档维度；客户销毁前必须清空捕获。
    virtual void setWorkbenchIdProvider(std::function<QString()> /*provider*/) {}

    // 活动场景窄访问口（导入/加工读点）。默认空实现，避免波及仅有测试用的 Services 派生类。
    virtual IActiveSceneAccess& activeSceneAccess()
    {
        static NullActiveSceneAccess nullAccess;
        return nullAccess;
    }

    // 场景树域（实现：UiCad/src/Client/SceneTree/SceneTreeSource2D.* / SceneTreeSource3D.*）。
    virtual ISceneTree2D& sceneTree2D() = 0;
    virtual ISceneTreeEvents2D& sceneTreeEvents2D() = 0;
    virtual ISceneTree3D& sceneTree3D() = 0;
    virtual ISceneTreeEvents3D& sceneTreeEvents3D() = 0;
};
} // namespace CadUi
