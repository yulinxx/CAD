#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <functional>

#include "UiShell/Contract/Command.h"
#include "ports/ICommandSink.h"

namespace AprX
{
    // 命令目录适配器：与 April 的 Commands 同职责（目录来自 ui.json、执行转发给 sink、
    // 状态由 sink 登记判定 + 可选 resolver 细化），但只依赖 AprilX 自己的 ICommandSink 端口。
    // 两个定制端共用同一套“profile 登记命令”的做法，差异只在 sink 的路由实现（合成复用、SRP）。
    class Commands final : public AA::ICommandCatalog,
                           public AA::ICommandInvoker,
                           public AA::ICommandState,
                           public AA::ICommandProfileRegistrar
    {
    public:
        const AA::CommandView* find(const QString& commandId) const override;
        void invoke(const QString& commandId) override;
        void invokeWithArgs(const QString& commandId, const QJsonObject& args) override;
        void queryState(const QString& commandId, AA::CommandStatus& status) const override;
        int registerFromProfile(const QByteArray& profileJson) override;

        using StateResolver = std::function<void(const QString& commandId, AA::CommandStatus& status)>;
        void setStateResolver(StateResolver resolver) { m_stateResolver = std::move(resolver); }

        void addCommand(const AA::CommandView& command);
        int addCommandsFromProfile(const QByteArray& profileJson);
        void setSink(ICommandSink* sink) { m_sink = sink; }
        ICommandSink* sink() const { return m_sink; }
        const QList<AA::CommandView>& commands() const { return m_commands; }

    private:
        void collectCommands(const QJsonArray& nodes);

        QList<AA::CommandView> m_commands;
        ICommandSink* m_sink = nullptr;
        StateResolver m_stateResolver;
    };
}  // namespace AprX
