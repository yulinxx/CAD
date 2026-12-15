#include "ArrayCommandController.h"
#include "../../_compat/CadPortsAliases.h"

#include <QObject>
#include <QUuid>

namespace Apr
{
    ArrayCommandController::ArrayCommandController(CadPorts::ApplyingAlgorithmService* service,
        Eg::SceneManager* scene, QObject* parent)
        : QObject(parent)
        , m_service(service)
        , m_scene(scene)
    {
        if (m_service)
            m_service->registerAlgorithm(kArrayAlgorithmId, &computeArray);
    }

    void ArrayCommandController::submit(const QJsonObject& params)
    {
        if (!m_service || !m_scene)
        {
            if (m_statusSink)
                m_statusSink(QStringLiteral("Array service is not ready"), true);
            return;
        }

        const AA::AlgorithmDescriptor descriptor = createArrayAlgorithmDescriptor();
        Eg::ArrayParams validated;
        QString errorCode;
        QString errorMessage;
        // 此处只做提交前校验，工作线程使用同一份 JSON 再转换。
        if (!parseArrayParams(descriptor, params, &validated, &errorCode, &errorMessage))
        {
            if (m_statusSink)
                m_statusSink(errorMessage.isEmpty() ? errorCode : errorMessage, true);
            return;
        }

        const std::shared_ptr<ArrayInputPayload> snapshot = captureArraySelection(m_scene, &errorCode, &errorMessage);
        if (!snapshot)
        {
            if (m_statusSink)
                m_statusSink(errorMessage.isEmpty() ? errorCode : errorMessage, true);
            return;
        }

        AA::AlgorithmRequest request;
        request.taskId = QStringLiteral("array-%1-%2")
            .arg(++m_taskSequence)
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
        request.algorithmId = kArrayAlgorithmId;
        request.workbenchId = QStringLiteral("2D");
        request.params = params;
        request.documentRevision = static_cast<quint64>(m_scene->currentRevision());
        request.inputEntityIds.reserve(static_cast<int>(snapshot->sources.size()));
        for (const ArraySource& source : snapshot->sources)
            request.inputEntityIds.push_back(QString::number(source.originalEntityId));
        request.inputPayload = snapshot;

        QPointer<ArrayCommandController> self(this);
        m_service->submit(request, {}, [self](AA::AlgorithmResult result) {
            if (!self || !self->m_guard || !self->m_statusSink)
                return;
            if (result.state == AA::AlgorithmState::Succeeded)
            {
                self->m_statusSink(QStringLiteral("Array created %1 entities")
                    .arg(result.payload.value(QStringLiteral("createdCount")).toInt()), false);
            }
            else if (result.state == AA::AlgorithmState::Cancelled)
            {
                self->m_statusSink(QStringLiteral("Array cancelled"), false);
            }
            else
            {
                self->m_statusSink(result.errorMessage.isEmpty() ? result.errorCode : result.errorMessage, true);
            }
        });
    }
}  // namespace Apr
