#include "Assembly/Dialogs/DialogRegistry.h"

#include <QtGlobal>

namespace AA
{
    namespace
    {
        QString jsonTypeName(const QJsonValue& value)
        {
            switch (value.type())
            {
            case QJsonValue::Null: return QStringLiteral("null");
            case QJsonValue::Bool: return QStringLiteral("bool");
            case QJsonValue::Double: return QStringLiteral("number");
            case QJsonValue::String: return QStringLiteral("string");
            case QJsonValue::Array: return QStringLiteral("array");
            case QJsonValue::Object: return QStringLiteral("object");
            default: return QStringLiteral("undefined");
            }
        }

        bool validateObject(const QJsonObject& types, const QStringList& required,
            const QJsonObject& object, const char* what, QString* error)
        {
            for (const QString& key : required)
            {
                if (!object.contains(key))
                {
                    if (error)
                        *error = QStringLiteral("%1 is missing required %2 '%3'")
                                     .arg(QLatin1String(what), QLatin1String("key"), key);
                    return false;
                }
            }
            for (auto it = types.constBegin(); it != types.constEnd(); ++it)
            {
                if (!object.contains(it.key()))
                    continue;
                const QString expected = it.value().toString();
                if (expected.isEmpty() || expected == QStringLiteral("any"))
                    continue;
                const QString actual = jsonTypeName(object.value(it.key()));
                if (actual != expected)
                {
                    if (error)
                        *error = QStringLiteral("%1 '%2' has type %3, expected %4")
                                     .arg(QLatin1String(what), it.key(), actual, expected);
                    return false;
                }
            }
            return true;
        }
    } // namespace

    void DialogRegistry::registerFactory(const QString& dialogId, IDialogFactory* factory)
    {
        if (dialogId.isEmpty() || !factory)
            return;

        if (m_dialogs.contains(dialogId))
        {
            // 框架层已注册默认工厂后，客户模块的同名 dialogId 允许覆盖。
            qInfo("DialogRegistry: dialog id '%s' overridden (later factory replaces earlier)",
                qPrintable(dialogId));
        }

        m_dialogs.insert(dialogId, factory);
    }

    IDialogFactory* DialogRegistry::find(const QString& dialogId) const
    {
        return m_dialogs.value(dialogId, nullptr);
    }

    void DialogRegistry::destroy()
    {
        delete this;
    }

    IDialogFactoryRegistry* createDialogRegistry()
    {
        return new DialogRegistry;
    }
}  // namespace AA

bool AA::validateDialogParams(const DialogDescriptor& descriptor, const QJsonObject& params, QString* error)
{
    return validateObject(descriptor.paramTypes, descriptor.requiredParams, params, "params", error);
}

bool AA::validateDialogResult(const DialogDescriptor& descriptor, const QJsonObject& data, QString* error)
{
    return validateObject(descriptor.resultTypes, descriptor.requiredResults, data, "result", error);
}
