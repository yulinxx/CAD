#pragma once

class QObject;

// 急停界面状态机与功能开关：客户只消费 UI 状态，安全职能仍由硬回路承担。
#include "../../src/UI/Safety/EmergencyStopController.h"
#include "../../src/UI/Safety/EmergencyStopFeature.h"

namespace CadUi
{
// 安全域窄接口：只读态由安全策略驱动（急停、许可等）。
// 共享层只读状态，不承担安全职能。
class ISafetyService
{
public:
    virtual ~ISafetyService() = default;

    // 当前是否只读；未接线时为 false。
    virtual bool isReadOnly() const = 0;

    // 设置只读态；实现负责在变化时通知订阅方。
    virtual void setReadOnly(bool readOnly) = 0;

    // 触发急停（未接线时为空操作）。
    virtual void triggerEmergencyStop() = 0;
    virtual bool isAvailable() const = 0;
    // 状态变化通知对象（未接线时可返回 nullptr）。
    virtual QObject* stateNotifier() = 0;
};
} // namespace CadUi
