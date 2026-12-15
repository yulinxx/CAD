#pragma once

#include <QRectF>
#include <QString>

// 视口动作与截图：客户只接线，不重写渲染细节。
#include "UI/Service/ViewCaptureService.h"
#include "../../src/UI/Services/ViewportActionHub.h"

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
};
} // namespace CadUi
