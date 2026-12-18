#pragma once

#include <functional>
#include <memory>

namespace CadUi
{
enum class SafetyState
{
    Normal,
    EmergencyStopped,
    ResetConfirmed,
};

class ISafetySubscription
{
public:
    virtual ~ISafetySubscription() = default;
};

// 安全域窄接口：只读态与急停状态机由安全策略驱动（急停、许可等）。
// 共享层只读状态，不承担安全职能。
class ISafetyService
{
public:
    virtual ~ISafetyService() = default;

    virtual bool isAvailable() const = 0;

    // 当前是否只读；未接线时为 false。
    virtual bool isReadOnly() const = 0;
    // 仅 readOnly == true 生效：等价 triggerEmergencyStop()；传 false 被忽略
    // （退出只读只能由物理复位 + 复位确认完成）。
    virtual void setReadOnly(bool readOnly) = 0;

    // 触发急停：设备关光/停机 + 中止运行中作业 + 锁存界面状态机。
    // 顺序不可颠倒（等价旧 OperationBus::run(OperationId::Laser_EmergencyStop)）。
    virtual void triggerEmergencyStop() = 0;

    // 急停状态机（原 EmergencyStopController 的只读查询面）。
    virtual SafetyState state() const = 0;
    virtual bool canConfirmReset() const = 0;
    // 复位确认：仅清软件闭锁，不开光。
    virtual bool confirmReset() = 0;
    virtual bool isPhysicalResetObserved() const = 0;
    virtual bool isMonitoringAvailable() const = 0;

    // 状态变化订阅：state / physicalResetObserved / monitoringAvailable 任一变化触发。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<ISafetySubscription> subscribeChanged(std::function<void()> handler) = 0;
};
}
