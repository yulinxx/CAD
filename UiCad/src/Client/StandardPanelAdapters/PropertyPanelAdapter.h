#pragma once

#include <memory>

#include "UiCad/Client/PanelServices.h"

namespace CadUi
{
class Services;

// 属性面板标准适配器：全部转发 Services::properties()。
class PropertyPanelAdapter final : public IPropertyPanel
{
public:
    explicit PropertyPanelAdapter(Services& services);

    PropertyModel buildPropertyModel(const QStringList& ids) const override;
    std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList& ids) override;

private:
    Services& m_services;
};
} // namespace CadUi
