#pragma once

#include <memory>

#include "UiCad/Client/PanelServices.h"

namespace CadUi
{
class Services;

// 选择面板标准适配器：选择集读写转发 Services::selection()（按当前形态切换 2D/3D），
// 订阅与 3D 上报转发 Services::selectionEvents()，视口形态转发 Services::view()。
class SelectionPanelAdapter final : public ISelectionPanel
{
public:
    explicit SelectionPanelAdapter(Services& services);

    std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) override;
    QStringList selectedEntityIds() const override;
    void setSelectedEntityIds(const QStringList& ids) override;
    void notifySelectionChanged() override;
    void setThreeD(bool threeD) override;
    bool isThreeD() const override;

private:
    Services& m_services;
};
} // namespace CadUi
