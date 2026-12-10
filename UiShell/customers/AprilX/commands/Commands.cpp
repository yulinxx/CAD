#include "Commands.h"

#include <QJsonDocument>
#include <QVariantMap>

namespace AprX
{
    const AA::CommandView* Commands::find(const QString& commandId) const
    {
        for (const auto& command : m_commands)
        {
            if (command.strId == commandId)
                return &command;
        }
        return nullptr;
    }

    void Commands::invoke(const QString& commandId)
    {
        if (m_sink)
            m_sink->dispatch(commandId, QVariantMap{});
    }

    void Commands::invokeWithArgs(const QString& commandId, const QJsonObject& args)
    {
        if (m_sink)
            m_sink->dispatch(commandId, args.toVariantMap());
    }

    void Commands::queryState(const QString& commandId, AA::CommandStatus& status) const
    {
        status.bEnabled = m_sink ? m_sink->isRegistered(commandId) : false;
        if (m_stateResolver)
            m_stateResolver(commandId, status);
    }

    int Commands::registerFromProfile(const QByteArray& profileJson)
    {
        return addCommandsFromProfile(profileJson);
    }

    void Commands::addCommand(const AA::CommandView& command)
    {
        if (!find(command.strId))
            m_commands.append(command);
    }

    int Commands::addCommandsFromProfile(const QByteArray& profileJson)
    {
        const QJsonDocument doc = QJsonDocument::fromJson(profileJson);
        if (!doc.isObject())
            return 0;
        const int before = m_commands.size();
        const QJsonObject root = doc.object();
        if (root.value(QStringLiteral("menus")).isArray())
            collectCommands(root.value(QStringLiteral("menus")).toArray());
        if (root.value(QStringLiteral("contextMenus")).isArray())
            collectCommands(root.value(QStringLiteral("contextMenus")).toArray());
        return m_commands.size() - before;
    }

    void Commands::collectCommands(const QJsonArray& nodes)
    {
        for (const QJsonValue& value : nodes)
        {
            if (!value.isObject())
                continue;
            const QJsonObject obj = value.toObject();
            const QString id = obj.value(QStringLiteral("commandId")).toString();
            if (obj.value(QStringLiteral("type")).toString() == QStringLiteral("command")
                && !id.isEmpty() && !find(id))
            {
                AA::CommandView view;
                view.strId = id;
                view.strTitleKey = obj.value(QStringLiteral("titleKey")).toString();
                view.strIconKey = obj.value(QStringLiteral("iconKey")).toString();
                view.strShortcut = obj.value(QStringLiteral("shortcut")).toString();
                view.bCheckable = obj.value(QStringLiteral("checkable")).toBool(false);
                view.strCheckedTitleKey = obj.value(QStringLiteral("checkedTitleKey")).toString();
                view.strCheckedIconKey = obj.value(QStringLiteral("checkedIconKey")).toString();
                m_commands.append(view);
            }
            const QJsonValue children = obj.value(QStringLiteral("children"));
            if (children.isArray())
                collectCommands(children.toArray());
        }
    }
}  // namespace AprX
