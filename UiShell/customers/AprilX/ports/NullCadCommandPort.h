#pragma once

#include <QString>

#include "ICadCommandPort.h"

namespace AprX
{
    // 未接入 CAD 引擎时的实现：记录最后一次被拒绝的命令并返回 false。
    // 与真实实现可互换（LSP），但从不假装编辑已经发生；上层统一提示“引擎待接入”。
    class NullCadCommandPort final : public ICadCommandPort
    {
    public:
        bool dispatch(const QString& commandId, const QVariantMap& params) override;
        bool isConnected() const override { return false; }
        QString lastRejectedCommand() const { return m_lastRejected; }

    private:
        QString m_lastRejected;
    };
}  // namespace AprX
