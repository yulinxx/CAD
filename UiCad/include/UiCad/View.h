#pragma once

#include <QPoint>
#include <QRectF>
#include <QString>

#include <functional>

// 视口动作与截图：客户只接线，不重写渲染细节。
#include "UI/Service/ViewCaptureService.h"
#include "../../src/UI/Services/ViewportActionHub.h"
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
};
} // namespace CadUi
