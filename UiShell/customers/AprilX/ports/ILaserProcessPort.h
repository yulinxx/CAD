#pragma once

#include <QString>

#include "laser/LaserParams.h"

namespace AprX
{
    // 激光执行端口（ISP：只有“加工控制”四件事，参数编辑与状态机都在上层）。
    // Phase 1 由 NullLaserProcessPort 实现（明确返回未连接）；Phase 2 的真实实现
    // 包装 CAM 编译 + Hardware DeviceHost，LaserJobController/桥接/QML 无需改动（OCP/DIP）。
    class ILaserProcessPort
    {
    public:
        virtual ~ILaserProcessPort() = default;

        virtual bool isConnected() const = 0;
        virtual bool startJob(const LaserParams& params, QString* error = nullptr) = 0;
        virtual bool pauseJob(QString* error = nullptr) = 0;
        virtual bool resumeJob(QString* error = nullptr) = 0;
        virtual bool stopJob(QString* error = nullptr) = 0;
        virtual bool emergencyStop(QString* error = nullptr) = 0;
        // 预览：使用与正式加工相同的参数/编译结果来源，不触发出光。
        virtual bool previewJob(const LaserParams& params, QString* error = nullptr) = 0;
    };
}  // namespace AprX
