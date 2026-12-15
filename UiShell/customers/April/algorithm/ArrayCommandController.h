#pragma once

#include <QPointer>
#include "../../_compat/CadPortsAliases.h"
#include <QString>

#include <functional>

#include "ArrayAlgorithmSlice.h"

namespace Apr
{
    class ArrayCommandController : public QObject
    {
        Q_DISABLE_COPY(ArrayCommandController)

    public:
        using StatusSink = std::function<void(const QString& message, bool error)>;

        ArrayCommandController(CadPorts::ApplyingAlgorithmService* service,
            Eg::SceneManager* scene, QObject* parent = nullptr);

        void setStatusSink(QObject* guard, StatusSink sink)
        {
            m_guard = guard;
            m_statusSink = std::move(sink);
        }
        void submit(const QJsonObject& params);

    private:
        CadPorts::ApplyingAlgorithmService* m_service = nullptr;
        Eg::SceneManager* m_scene = nullptr;
        StatusSink m_statusSink;
        QPointer<QObject> m_guard;
        quint64 m_taskSequence = 0;
    };
}  // namespace Apr
