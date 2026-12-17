#pragma once

#include <functional>

#include "UiCad/Safety.h"

namespace CadUi
{
// 基于回调后端的 ISafetyService 适配器：只读态由安全策略后端（急停、许可等）
// 持有，适配器每次读写都转发，绝不缓存可能过期的只读态。
class SafetyAdapter final : public ISafetyService
{
public:
    using StateCallback = std::function<bool()>;
    using SetCallback = std::function<void(bool)>;
    using TriggerCallback = std::function<void()>;
    using AvailableCallback = std::function<bool()>;
    using NotifierCallback = std::function<QObject*()>;

    SafetyAdapter(StateCallback isReadOnly, SetCallback setReadOnly);

    bool isReadOnly() const override;
    void setReadOnly(bool readOnly) override;
    void triggerEmergencyStop() override;
    bool isAvailable() const override;
    QObject* stateNotifier() override;

    void setTriggerCallback(TriggerCallback cb) { m_trigger = std::move(cb); }
    void setAvailableCallback(AvailableCallback cb) { m_available = std::move(cb); }
    void setNotifierCallback(NotifierCallback cb) { m_notifier = std::move(cb); }

private:
    StateCallback m_isReadOnly;
    SetCallback m_setReadOnly;
    TriggerCallback m_trigger;
    AvailableCallback m_available;
    NotifierCallback m_notifier;
};
} // namespace CadUi
