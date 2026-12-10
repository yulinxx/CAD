#pragma once

#include <QVariantMap>

namespace AprX
{
    // 客户侧命令出口（ISP：分发 + 是否登记）。Commands 只依赖它，
    // 因此 Commands 可独立于文档/激光/引擎实现单测（与 April 的 ICommandSink 同形状）。
    class ICommandSink
    {
    public:
        virtual ~ICommandSink() = default;
        virtual void dispatch(const QString& commandId, const QVariantMap& params) = 0;
        virtual bool isRegistered(const QString& commandId) const = 0;
    };
}  // namespace AprX
