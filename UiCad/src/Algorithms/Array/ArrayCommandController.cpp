#include "ArrayCommandController.h"

#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "Algorithms/AlgorithmProgressHost.h"

#include <QObject>
#include <QUuid>

namespace CadUi
{
    ArrayCommandController::ArrayCommandController(CadUi::IAlgorithmHost* host,
        Eg::SceneManager* scene, QObject* parent)
        : QObject(parent)
        , m_host(host)
        , m_scene(scene)
    {
        if (m_host)
        {
            m_host->registerContextCompute(kArrayAlgorithmId,
                [](const AA::AlgorithmRequest& request, const CadUi::AlgorithmComputeContext& context) {
                    CadPorts::ApplyingAlgorithmService::ComputeContext adapted;
                    adapted.cancelRequested = context.cancelRequested;
                    adapted.reportProgress = context.reportProgress;
                    return computeArray(request, adapted);
                });
        }
    }

    ArrayCommandController::ArrayCommandController(CadPorts::ApplyingAlgorithmService* service,
        Eg::SceneManager* scene, QObject* parent)
        : QObject(parent)
        , m_directService(service)
        , m_scene(scene)
    {
        if (m_directService)
        {
            m_directService->registerAlgorithm(kArrayAlgorithmId,
                [](const AA::AlgorithmRequest& request,
                    const CadPorts::ApplyingAlgorithmService::ComputeContext& context) {
                    return computeArray(request, context);
                });
        }
    }

    void ArrayCommandController::submit(const QJsonObject& params)
    {
        if ((!m_host && !m_directService) || !m_scene)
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
        request.documentId = m_documentId;
        request.documentRevision = static_cast<quint64>(m_scene->currentRevision());
        request.inputEntityIds.reserve(static_cast<int>(snapshot->sources.size()));
        for (const ArraySource& source : snapshot->sources)
            request.inputEntityIds.push_back(QString::number(source.originalEntityId));
        request.inputPayload = snapshot;

        QPointer<ArrayCommandController> self(this);
        AA::IAlgorithmService* service = m_host ? &m_host->service()
                                                : static_cast<AA::IAlgorithmService*>(m_directService);
        // 4g 批 0：进度对话框与交互锁由命令层的进度宿主所有，服务保持零 UI 职责。
        CadUi::AlgorithmProgressHost::submit(*service, request, QStringLiteral("Array"), m_parentWidget,
            [self](AA::AlgorithmResult result) {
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
}  // namespace CadUi
