#include "ViewportActionHub.h"

#include "RenderWidget.h"
#include "UI/Render/RenderViewport2D.h"
#include "Engine2D/Environment/SceneEnvironment.h"
#include "Engine2D/Interaction/GridSnapManager.h"

void ViewportActionHub::setViewport(RenderViewport2D* viewport)
{
    m_viewport = viewport;
}

void ViewportActionHub::clearViewport()
{
    m_viewport = nullptr;
}

void ViewportActionHub::handle(const QString& action)
{
    if (!m_viewport)
    {
        return;
    }

    if (action == QLatin1String("zoom_in"))
    {
        m_viewport->zoomIn();
    }
    else if (action == QLatin1String("zoom_out"))
    {
        m_viewport->zoomOut();
    }
    else if (action == QLatin1String("zoom_fit"))
    {
        m_viewport->zoomToFit();
    }
    else if (action == QLatin1String("zoom_selection"))
    {
        m_viewport->zoomToSelection();
    }
    else if (action == QLatin1String("reset"))
    {
        m_viewport->resetView();
    }
    else if (action == QLatin1String("pan"))
    {
        m_viewport->setPanModeEnabled(!m_viewport->isPanModeEnabled());
    }
    else if (action == QLatin1String("grid_visible"))
    {
        auto* snap = m_viewport->gridSnapManager();
        auto* environment = m_viewport->renderWidget() ? m_viewport->renderWidget()->sceneEnvironment() : nullptr;
        if (!snap)
            return;
        // 与勾选状态使用同一事实源，避免捕捉管理器和渲染环境初值不一致时反向切换。
        const bool visible = !isEnabled(action);
        snap->setGridVisible(visible);
        if (environment)
            environment->setGridVisible(visible);
        m_viewport->requestRepaint();
    }
    else if (action == QLatin1String("snap_enabled"))
    {
        if (auto* snap = m_viewport->gridSnapManager())
            snap->setSnapEnabled(!snap->isSnapEnabled());
    }
    else if (action == QLatin1String("ortho_mode"))
    {
        if (auto* snap = m_viewport->gridSnapManager())
            snap->setOrthoEnabled(!snap->isOrthoEnabled());
    }
    else if (action == QLatin1String("angle_snap"))
    {
        if (auto* snap = m_viewport->gridSnapManager())
            snap->setPolarTrackingEnabled(!snap->isPolarTrackingEnabled());
    }
}

bool ViewportActionHub::isEnabled(const QString& action) const
{
    if (!m_viewport)
        return false;

    if (action == QLatin1String("pan"))
        return m_viewport->isPanModeEnabled();

    const auto* snap = m_viewport->gridSnapManager();
    if (!snap)
        return false;
    if (action == QLatin1String("grid_visible"))
    {
        const auto* widget = m_viewport->renderWidget();
        const auto* environment = widget ? widget->sceneEnvironment() : nullptr;
        return environment ? environment->settings().grid.visible : snap->isGridVisible();
    }
    if (action == QLatin1String("snap_enabled"))
        return snap->isSnapEnabled();
    if (action == QLatin1String("ortho_mode"))
        return snap->isOrthoEnabled();
    if (action == QLatin1String("angle_snap"))
        return snap->isPolarTrackingEnabled();
    return false;
}