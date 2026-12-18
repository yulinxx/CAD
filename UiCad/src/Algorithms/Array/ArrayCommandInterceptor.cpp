#include "UiCad/Algorithms/Array/ArrayCommandInterceptor.h"

#include "UiCad/Algorithms/Array/ArrayAlgorithmSlice.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace CadUi
{
    ArrayCommandInterceptor::ArrayCommandInterceptor()
    {
        m_descriptor = createArrayAlgorithmDescriptor();
    }

    bool ArrayCommandInterceptor::parseRequest(const QVariantMap& params, Request* request)
    {
        if (!request)
            return false;

        request->parameters = QJsonObject();
        request->hasExplicitParameters = false;
        if (params.isEmpty())
            return true;

        const QJsonObject root = QJsonObject::fromVariantMap(params);
        const QStringList envelopeKeys{
            QStringLiteral("params"), QStringLiteral("parameters")
        };
        QString envelopeKey;
        for (const QString& key : envelopeKeys)
        {
            if (root.contains(key))
            {
                envelopeKey = key;
                break;
            }
        }

        QJsonObject parameters = root;
        if (!envelopeKey.isEmpty())
        {
            const QJsonValue envelope = root.value(envelopeKey);
            if (envelope.isObject())
            {
                parameters = envelope.toObject();
            }
            else if (envelope.isString())
            {
                // 命令包装层可能把完整 JSON 序列化为单个字符串。
                QJsonParseError parseError;
                const QJsonDocument document = QJsonDocument::fromJson(
                    envelope.toString().toUtf8(), &parseError);
                if (parseError.error != QJsonParseError::NoError || !document.isObject())
                    return false;
                parameters = document.object();
            }
            else
            {
                // 不能把数字/数组等畸形信封当成根对象，否则 Schema 会补默认值误执行。
                return false;
            }
        }

        static const QSet<QString> wrapperKeys{
            QStringLiteral("params"), QStringLiteral("parameters"),
            QStringLiteral("taskId"), QStringLiteral("documentId"), QStringLiteral("workbenchId")
        };
        for (auto it = parameters.begin(); it != parameters.end(); ++it)
        {
            if (!wrapperKeys.contains(it.key()))
                request->parameters.insert(it.key(), it.value());
        }
        request->hasExplicitParameters = !request->parameters.isEmpty()
            || root.contains(QStringLiteral("params"))
            || root.contains(QStringLiteral("parameters"));
        return true;
    }

    bool ArrayCommandInterceptor::dispatch(const QString& commandId, const QVariantMap& params)
    {
        if (!m_enabled || commandId != QStringLiteral("algo.array") || !m_submit)
            return false;

        Request request;
        if (!parseRequest(params, &request))
        {
            if (m_errorSink)
                m_errorSink(QStringLiteral("invalid_parameters"));
            return true;
        }
        if (!request.hasExplicitParameters)
        {
            if (!m_dialogFactory)
                return false;
            bool accepted = false;
            const QJsonObject values = m_dialogFactory(m_descriptor, request.parameters, &accepted);
            if (!accepted)
                return true;
            request.parameters = values;
        }

        m_submit(request.parameters);
        return true;
    }
}  // namespace CadUi
