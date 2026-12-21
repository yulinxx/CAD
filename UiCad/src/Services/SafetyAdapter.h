#pragma once

#include <functional>
#include <memory>

#include "UiCad/Safety.h"

namespace CadUi
{
// 基于回调后端的 ISafetyService 适配器：只读态与急停状态机由安全策略后端持有，
// 适配器每次读写都转发，绝不缓存可能过期的状态。
class SafetyAdapter final : public ISafetyService
{
public:
    using ReadOnlyCallback = std::function<bool()>;
    using SetCallback = std::function<void(bool)>;
    using TriggerCallback = std::function<void()>;
    using AvailableCallback = std::function<bool()>;
    using StateQuery = std::function<SafetyState()>;
    using BoolQuery = std::function<bool()>;
    using ConfirmResetCallback = std::function<bool()>;
    using SubscribeCallback = std::function<std::unique_ptr<ISafetySubscription>(std::function<void()>)>;

    SafetyAdapter(ReadOnlyCallback isReadOnly, SetCallback setReadOnly);

    bool isAvailable() const override;
    bool isReadOnly() const override;
    void setReadOnly(bool readOnly) override;
    void triggerEmergencyStop() override;
    SafetyState state() const override;
    bool canConfirmReset() const override;
    bool confirmReset() override;
    bool isPhysicalResetObserved() const override;
    bool isMonitoringAvailable() const override;
    std::unique_ptr<ISafetySubscription> subscribeChanged(std::function<void()> handler) override;

    void setTriggerCallback(TriggerCallback cb) { m_trigger = std::move(cb); }
    void setAvailableCallback(AvailableCallback cb) { m_available = std::move(cb); }
    void setStateQuery(StateQuery cb) { m_state = std::move(cb); }
    void setCanConfirmResetCallback(BoolQuery cb) { m_canConfirmReset = std::move(cb); }
    void setConfirmResetCallback(ConfirmResetCallback cb) { m_confirmReset = std::move(cb); }
    void setPhysicalResetObservedQuery(BoolQuery cb) { m_physicalResetObserved = std::move(cb); }
    void setMonitoringAvailableQuery(BoolQuery cb) { m_monitoringAvailable = std::move(cb); }
    void setSubscribeCallback(SubscribeCallback cb) { m_subscribe = std::move(cb); }

private:
    ReadOnlyCallback m_isReadOnly;
    SetCallback m_setReadOnly;
    TriggerCallback m_trigger;
    AvailableCallback m_available;
    StateQuery m_state;
    BoolQuery m_canConfirmReset;
    ConfirmResetCallback m_confirmReset;
    BoolQuery m_physicalResetObserved;
    BoolQuery m_monitoringAvailable;
    SubscribeCallback m_subscribe;
};
} // namespace CadUi
