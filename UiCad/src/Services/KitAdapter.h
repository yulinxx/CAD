#pragma once

#include <functional>

#include "UiCad/Services.h"

namespace CadUi
{
// 基于回调后端的 IKitFactory 适配器：是否可用由组合根在接线时决定。
class KitAdapter final : public IKitFactory
{
public:
    using AvailableCallback = std::function<bool()>;

    explicit KitAdapter(AvailableCallback isAvailable);

    bool isAvailable() const override;

private:
    AvailableCallback m_isAvailable;
};
} // namespace CadUi
