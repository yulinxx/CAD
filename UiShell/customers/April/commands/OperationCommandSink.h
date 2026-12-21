#pragma once

#include <QString>
#include <QVariantMap>

#include <functional>

namespace AA
{
class IShellRuntime;
}

namespace CadUi
{
class Services;
}

namespace Apr
{
    // 轻量接口：Commands 只依赖它，独立测试无需链接重实现。
    class ICommandSink
    {
    public:
        virtual ~ICommandSink() = default;
        virtual void dispatch(const QString& commandId, const QVariantMap& params) = 0;
        virtual bool isRegistered(const QString& commandId) const = 0;
    };

    // P1 WP2：命令出口只经 CadUi::Services 的域接口分派，
    // 不再持有 OperationBus / OperationBus3D / ImportDispatcher。
    class OperationCommandSink final : public ICommandSink
    {
    public:
        using WorkbenchSwitch = std::function<void(const QString&)>;

        void setServices(CadUi::Services* services) { m_services = services; }
        void setThreeD(bool is3D);
        void setShellRuntime(AA::IShellRuntime* runtime) { m_shellRuntime = runtime; }
        void setWorkbenchSwitch(WorkbenchSwitch fn) { m_workbenchSwitch = std::move(fn); }

        void dispatch(const QString& commandId, const QVariantMap& params = {}) override;
        bool isRegistered(const QString& commandId) const override;

        // 与命令态解析器共用：这些命令由外壳处理，不需注册到 3D 总线。
        static bool isShellHandledCommand(const QString& commandId);

    private:
        CadUi::Services* m_services = nullptr;
        bool m_threeD = false;
        AA::IShellRuntime* m_shellRuntime = nullptr;
        WorkbenchSwitch m_workbenchSwitch;
    };
}  // namespace Apr
