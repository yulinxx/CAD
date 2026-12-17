#pragma once

// 过渡期客户端口：把组合根里客户仍需要的具体出口按窄方法逐个暴露，
// 不暴露 ApplicationCompositionRoot 本身。
//
// 这是过渡期公共窄口：客户只经 CadUi::Services 取得能力；
// 需要引擎对象的旧客户端口在迁移期通过 dynamic_cast 取本接口，
// 后续任务会把这些方法逐个替换成 Services 的域接口。

#include <functional>

class QString;
class SceneDocument2D;
class OperationBus;
class ISelectionService;
class LayerManager;
class LayerEditService;
class QtLayerManagerBridge;
class ViewportActionHub;
class ImportService;
class ImportDispatcher;
class ExportDispatcher;
class SceneEditService;
class EmergencyStopController;
class UnitManager;

namespace Ui
{
class ViewCaptureService;
} // namespace Ui

namespace Eg
{
class EntityClipboard;
class SceneManager;
class SceneManager3D;
} // namespace Eg

namespace CadUi
{
class CompositionPorts
{
public:
    virtual ~CompositionPorts() = default;

    virtual SceneDocument2D* document2D() = 0;
    virtual OperationBus* operationBus2D() = 0;
    virtual ISelectionService* selectionService() = 0;
    virtual Eg::SceneManager* sceneManager2D() = 0;
    virtual SceneEditService* sceneEditService2D() = 0;
    virtual LayerManager* layerManager() = 0;
    virtual LayerEditService* layerEditService() = 0;
    virtual QtLayerManagerBridge* layerManagerBridge() = 0;
    virtual ViewportActionHub* viewportActionHub() = 0;
    virtual Eg::EntityClipboard* clipboard2D() = 0;
    virtual ImportService* importService() = 0;
    virtual EmergencyStopController* emergencyStopController() = 0;
    virtual Eg::SceneManager3D* sceneManager3D() = 0;

    // 过渡期：导入后工作台切换/视口适配回调（避免客户直接依赖 ImportService 头）。
    virtual void setImportWorkbenchSwitchCallback(std::function<void(const QString& workbenchId)> callback) = 0;
    virtual void setImportViewportFitCallback(std::function<void()> callback) = 0;
    // 最近文件与导出路径需要当前工作台/文档维度；客户销毁前必须清空捕获。
    virtual void setWorkbenchIdProvider(std::function<QString()> provider) = 0;

    // 每文档命令注册需要的共享服务。客户经 UiCad/Ports/DocumentOperations.h
    // 取值，不直接依赖本过渡接口。
    virtual UnitManager* unitManager() = 0;
    virtual Ui::ViewCaptureService* captureService() = 0;
    virtual ImportDispatcher* importDispatcher() = 0;
    virtual ExportDispatcher* exportDispatcher() = 0;
};
} // namespace CadUi
