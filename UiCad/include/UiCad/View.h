#pragma once

#include <QPoint>
#include <QRectF>
#include <QString>

#include <functional>

// 视口动作与截图：客户只接线，不重写渲染细节。
#include "UiCad/Ports/ICadViewport.h"

namespace CadUi
{
// 一次视图请求：作用于哪个文档、哪种视图，以及要适配的世界坐标区域。
struct ViewRequest
{
    int documentId{-1};
    QString viewKind;
    QRectF area;
};

// 视图域窄接口：刷新与按请求调整视图。
class IViewService
{
public:
    virtual ~IViewService() = default;

    // 刷新指定文档的视图；documentId 为 -1 时刷新当前文档。
    virtual void refresh(int documentId) = 0;

    // 应用一次视图请求；未接线时为空操作。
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

    // 组合根是否已装配 2D 文档与操作总线（原 IViewportServices::hasSceneDocument2D/hasOperationBus）。
    virtual bool isAvailable() const = 0;
    // 当前视口形态：客户切换视口时上报；属性/选择/场景树适配器据此选择 2D/3D 域实现。
    virtual bool isThreeD() const = 0;
    virtual void setThreeD(bool threeD) = 0;
};
} // namespace CadUi
