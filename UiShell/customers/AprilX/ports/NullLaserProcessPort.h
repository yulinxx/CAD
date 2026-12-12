#pragma once

#include "ILaserProcessPort.h"

namespace AprX
{
    // 未连接硬件时的显式实现：所有动作返回 false 并给出可读原因。
    // 它与真实实现在契约上可互换（LSP），但绝不假装加工已经开始——
    // 界面据此进入 Error 态并提示用户，避免出现“点了启动却什么都没发生”的误导。
    class NullLaserProcessPort final : public ILaserProcessPort
    {
    public:
        bool isConnected() const override { return false; }
        bool startJob(const LaserParams& params, QString* error = nullptr) override;
        bool pauseJob(QString* error = nullptr) override;
        bool resumeJob(QString* error = nullptr) override;
        bool stopJob(QString* error = nullptr) override;
        bool emergencyStop(QString* error = nullptr) override;
        bool previewJob(const LaserParams& params, QString* error = nullptr) override;

    private:
        static bool reject(QString* error);
    };
}  // namespace AprX
