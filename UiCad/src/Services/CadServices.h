#pragma once

#include <memory>

#include "Services/CompositionPorts.h"
#include "Services/EditHistory.h"
#include "Services/FilesAdapter.h"
#include "Services/KitAdapter.h"
#include "Services/NullServices.h"
#include "Services/SafetyAdapter.h"
#include "Services/ViewAdapter.h"
#include "UiCad/Services.h"

class ApplicationCompositionRoot;

namespace AA
{
class IShellHost;
}

namespace CadUi
{
// Runtime::build() 产出的服务聚合：把组合根能力映射成客户窄接口。
//
// 已接线的域来自组合根：
//   - selection():  组合根的 ISelectionService；
//   - history():    组合根的撤销/重做管理器，变更通知来自操作总线；
//   - properties(): 2D 属性会话（选中 id → PropertyModel）；
//   - files():      组合根 ImportService 的导入入口；
//   - view():       场景刷新与视口动作中枢；
//   - safety():     急停控制器的只读态；
//   - kit():        UI kit 在组合根装配完成后可用；
//   - commandInvoker(): 转发到外壳宿主（AA::IShellHost）。
//
// 同时实现内部 CompositionPorts，供仍在迁移中的客户端口按需取组合根出口；
// 该接口不在公共头里，客户拿不到组合根本身。
class CadServices final : public Services,
                          public AA::ICommandInvoker,
                          public CompositionPorts
{
public:
    explicit CadServices(ApplicationCompositionRoot& root);
    ~CadServices() override;

    // 外壳宿主：命令调用出口；可在 build() 之后设置。
    void setShellHost(AA::IShellHost* shellHost);

    IDocumentService& documents() override;
    ISelectionService& selection() override;
    IPropertyTarget& properties() override;
    IEditHistory& history() override;
    IImportExport& files() override;
    IViewService& view() override;
    ISafetyService& safety() override;
    ILaserJobService& laserJobs() override;
    IKitFactory& kit() override;
    AA::ICommandCatalog& commandCatalog() override;
    AA::ICommandInvoker& commandInvoker() override;
    AA::ICommandState& commandState() override;

    // AA::ICommandInvoker
    void invoke(const QString& commandId) override;
    void invokeWithArgs(const QString& commandId, const QJsonObject& args) override;

    // CompositionPorts（迁移期窄口）
    SceneDocument2D* document2D() override;
    OperationBus* operationBus2D() override;
    ISelectionService* selectionService() override;
    Eg::SceneManager* sceneManager2D() override;
    SceneEditService* sceneEditService2D() override;
    LayerManager* layerManager() override;
    LayerEditService* layerEditService() override;
    QtLayerManagerBridge* layerManagerBridge() override;
    ViewportActionHub* viewportActionHub() override;
    Eg::EntityClipboard* clipboard2D() override;
    ImportService* importService() override;
    void setImportWorkbenchSwitchCallback(std::function<void(const QString& workbenchId)> callback) override;
    void setImportViewportFitCallback(std::function<void()> callback) override;
    void setWorkbenchIdProvider(std::function<QString()> provider) override;
    EmergencyStopController* emergencyStopController() override;
    Eg::SceneManager3D* sceneManager3D() override;
    UnitManager* unitManager() override;
    Ui::ViewCaptureService* captureService() override;
    ImportDispatcher* importDispatcher() override;
    ExportDispatcher* exportDispatcher() override;

private:
    class PropertyTarget;
    class DocumentService;
    class LaserJobService;

    ApplicationCompositionRoot& m_root;
    AA::IShellHost* m_shellHost{ nullptr };
    std::unique_ptr<DocumentService> m_documents;
    std::unique_ptr<LaserJobService> m_laserJobs;
    EditHistory m_history;
    std::unique_ptr<PropertyTarget> m_properties;
    ViewAdapter m_view;
    SafetyAdapter m_safety;
    FilesAdapter m_files;
    KitAdapter m_kit;
    NullServices m_fallback;
};
} // namespace CadUi
