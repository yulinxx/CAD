#pragma once

#include <functional>

#include "UiCad/View.h"

namespace CadUi
{
// 基于回调后端的 IViewService 适配器：刷新与视图请求都交给现有视口服务。
class ViewAdapter final : public IViewService
{
public:
    using RefreshCallback = std::function<void(int)>;
    using ApplyCallback = std::function<void(const ViewRequest&)>;
    using ToggleQuery = std::function<bool(const QString&)>;
    using ActionHandler = std::function<void(const QString&)>;
    using AvailableQuery = std::function<bool()>;

    ViewAdapter(RefreshCallback refresh, ApplyCallback applyView);

    void refresh(int documentId) override;
    void applyView(const ViewRequest& request) override;
    CadPorts::IViewportFactory& viewportFactory() override;
    void setContextMenuHandler2D(std::function<void(const QPoint&)> handler) override;
    void setContextMenuHandler3D(std::function<void(const QPoint&)> handler) override;
    void setWorkbenchIdProvider(std::function<QString()> provider) override;
    bool isToggleEnabled(const QString& toggle) const override;
    void handleAction(const QString& action) override;
    bool isAvailable() const override;
    bool isThreeD() const override;
    void setThreeD(bool threeD) override;

    void setViewportFactory(CadPorts::IViewportFactory* factory);
    void setToggleQuery(ToggleQuery query);
    void setActionHandler(ActionHandler handler);
    void setAvailableQuery(AvailableQuery query);

private:
    RefreshCallback m_refresh;
    ApplyCallback m_applyView;
    CadPorts::IViewportFactory* m_factory{ nullptr };
    std::function<void(const QPoint&)> m_ctx2d;
    std::function<void(const QPoint&)> m_ctx3d;
    std::function<QString()> m_workbenchIdProvider;
    ToggleQuery m_toggleQuery;
    ActionHandler m_actionHandler;
    AvailableQuery m_availableQuery;
    bool m_threeD{ false };
};
} // namespace CadUi
