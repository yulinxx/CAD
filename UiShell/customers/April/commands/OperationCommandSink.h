#pragma once

#include <QJsonObject>
#include <QString>
#include <QVariantMap>

#include <functional>

class OperationBus;
class OperationBus3D;

namespace AA
{
    class IShellRuntime;
}

namespace Apr
{
    // 轻量接口：Commands 只依赖它，独立测试无需链接 OperationBus/UiShell 实现。
    class ICommandSink
    {
    public:
        virtual ~ICommandSink() = default;
        virtual void dispatch(const QString& commandId, const QVariantMap& params) = 0;
        virtual bool isRegistered(const QString& commandId) const = 0;
    };

    // M6：替代旧 IUiCommandDispatcher 的客户侧命令出口。
    // 2D 命令直接进 OperationBus（与工具栏/右键/快捷键同一条路径）；
    // 外壳级 theme/language/help 命令交回 UiShell 运行时，不再经过 WorkbenchWindow。
    class OperationCommandSink final : public ICommandSink
    {
    public:
        using WorkbenchSwitch = std::function<void(const QString&)>;
        using ImportDispatcher = std::function<bool(const QString&, const QVariantMap&)>;

        void setBus(OperationBus* bus) { m_bus = bus; }
        void setBus3D(OperationBus3D* bus) { m_bus3D = bus; }
        void setThreeD(bool is3D);
        void setImportDispatcher(ImportDispatcher dispatcher) { m_importDispatcher = std::move(dispatcher); }
        // 由 CustomerModule 经 IRuntimeBinding 回绑，替代进程级全局运行时查找。
        void setShellRuntime(AA::IShellRuntime* runtime) { m_shellRuntime = runtime; }
        void setWorkbenchSwitch(WorkbenchSwitch fn) { m_workbenchSwitch = std::move(fn); }

        void dispatch(const QString& commandId, const QVariantMap& params = {}) override;
        bool isRegistered(const QString& commandId) const override;

        // 命令状态解析器与分派口共用这一份判定：这些命令由 Shell 自己处理，
        // 不需要（也不会）注册到 3D OperationBus，不能因 hasOperation 为假而置灰。
        static bool isShellHandledCommand(const QString& commandId);

    private:
        bool tryDispatchImport(const QString& commandId, const QVariantMap& params);

        ImportDispatcher m_importDispatcher;
        OperationBus* m_bus = nullptr;
        OperationBus3D* m_bus3D = nullptr;
        bool m_threeD = false;
        AA::IShellRuntime* m_shellRuntime = nullptr;
        WorkbenchSwitch m_workbenchSwitch;
    };
}  // namespace Apr
