#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadLaserProcessPort.h"

#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/Safety.h"
#include "laser/LaserParams.h"

namespace AprX
{
    namespace
    {
        CadUi::LaserJobSpec makeSpec(const LaserParams& params, bool preview)
        {
            CadUi::LaserJobSpec spec;
            spec.jobId = preview ? QStringLiteral("aprilx-preview") : QStringLiteral("aprilx-job");
            spec.powerPercent = static_cast<double>(params.powerPercent);
            spec.speedMmPerSec = params.speedMmPerSec;
            spec.passes = params.passes;
            spec.focusOffsetMm = params.focusMm;
            // 气辅目前只是 AprilX 激光参数中的 UI 字段，尚未进入 Eg::ProcessParams；
            // 保留 UI 层校验，不在此虚构硬件映射。
            return spec;
        }
    }

    bool CadLaserJobTransport::isConnected() const
    {
        if (!m_services)
            return false;
        const CadUi::ILaserJobService* jobs = m_services->laserJobs();
        return jobs != nullptr && jobs->isAvailable();
    }

    bool CadLaserJobTransport::startJob(const CadUi::LaserJobRequest& request, QString& error)
    {
        if (!m_services || !m_services->laserJobs())
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return m_services->laserJobs()->startJob(request, error);
    }

    bool CadLaserJobTransport::pauseJob(QString& error)
    {
        CadUi::ILaserJobService* jobs = m_services ? m_services->laserJobs() : nullptr;
        if (!jobs)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return jobs->pauseJob(error);
    }

    bool CadLaserJobTransport::resumeJob(QString& error)
    {
        CadUi::ILaserJobService* jobs = m_services ? m_services->laserJobs() : nullptr;
        if (!jobs)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return jobs->resumeJob(error);
    }

    bool CadLaserJobTransport::abortJob(QString& error)
    {
        CadUi::ILaserJobService* jobs = m_services ? m_services->laserJobs() : nullptr;
        if (!jobs)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return jobs->abortJob(error);
    }

    bool CadLaserJobTransport::isRunning() const
    {
        if (!m_services)
            return false;
        const CadUi::ILaserJobService* jobs = m_services->laserJobs();
        return jobs != nullptr && jobs->isRunning();
    }

    bool CadLaserJobTransport::isPaused() const
    {
        if (!m_services)
            return false;
        const CadUi::ILaserJobService* jobs = m_services->laserJobs();
        return jobs != nullptr && jobs->isPaused();
    }

    void CadLaserProcessPort::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
    }

    CadUi::ILaserJobService* CadLaserProcessPort::jobService() const
    {
        return m_services ? m_services->laserJobs() : nullptr;
    }

    QString CadLaserProcessPort::activeDocumentId() const
    {
        if (!m_services)
            return QString();
        return m_services->multiDocument().activeDocumentId();
    }

    bool CadLaserProcessPort::isConnected() const
    {
        // 测试可注入传输桩；生产由 CustomerModule 注入 CadLaserJobTransport，
        // 直接 attach(Runtime) 时也认 Services 的加工作业域（未 build 时不可用）。
        if (m_jobTransport)
        {
            if (const auto* cad = dynamic_cast<const CadLaserJobTransport*>(m_jobTransport))
                return cad->isConnected();
            return true;
        }
        CadUi::ILaserJobService* jobs = jobService();
        return jobs != nullptr && jobs->isAvailable();
    }

    bool CadLaserProcessPort::startJob(const LaserParams& params, QString* error)
    {
        CadUi::ILaserJobService* jobs = jobService();
        if (!m_jobTransport && (!jobs || !jobs->isAvailable()))
        {
            if (error)
                *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        // documentId 由 Services 的多文档宿主提供；场景/图层解析在 UiCad 内部完成。
        const QString documentId = activeDocumentId();
        if (documentId.isEmpty())
        {
            if (error)
                *error = QStringLiteral("CAD document is not available.");
            return false;
        }
        CadUi::LaserJobRequest request;
        request.documentId = documentId;
        request.spec = makeSpec(params, false);
        QString jobError;
        const bool started = m_jobTransport
            ? m_jobTransport->startJob(request, jobError)
            : jobs->startJob(request, jobError);
        if (!started && error)
            *error = jobError.isEmpty() ? QStringLiteral("Failed to start laser job.") : jobError;
        return started;
    }

    bool CadLaserProcessPort::pauseJob(QString* error)
    {
        CadUi::ILaserJobService* jobs = jobService();
        if (!m_jobTransport && (!jobs || !jobs->isAvailable()))
        {
            if (error) *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        QString err;
        const bool ok = m_jobTransport ? m_jobTransport->pauseJob(err) : jobs->pauseJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::resumeJob(QString* error)
    {
        CadUi::ILaserJobService* jobs = jobService();
        if (!m_jobTransport && (!jobs || !jobs->isAvailable()))
        {
            if (error) *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        QString err;
        const bool ok = m_jobTransport ? m_jobTransport->resumeJob(err) : jobs->resumeJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::stopJob(QString* error)
    {
        CadUi::ILaserJobService* jobs = jobService();
        if (!m_jobTransport && (!jobs || !jobs->isAvailable()))
        {
            if (error) *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        QString err;
        const bool ok = m_jobTransport ? m_jobTransport->abortJob(err) : jobs->abortJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::emergencyStop(QString* error)
    {
        // 安全优先：即使加工传输不可用或只接通一部分，也要触发硬件急停与控制器锁存。
        bool ok = true;
        QString err;
        if (m_services)
        {
            // SafetyAdapter 内部：请求 DeviceHost 关光/停机 -> 中止作业 -> 锁存急停状态机。
            m_services->safety().triggerEmergencyStop();
        }
        if (m_jobTransport)
        {
            QString abortErr;
            if (m_jobTransport->isRunning() || m_jobTransport->isPaused())
                ok = m_jobTransport->abortJob(abortErr);
            if (!abortErr.isEmpty())
                err = abortErr;
        }
        else if (CadUi::ILaserJobService* jobs = jobService())
        {
            QString abortErr;
            if (jobs->isRunning() || jobs->isPaused())
                ok = jobs->abortJob(abortErr);
            if (!abortErr.isEmpty())
                err = abortErr;
        }
        if (!ok && error)
            *error = err.isEmpty() ? QStringLiteral("Emergency stop requested, but job abort was not acknowledged.") : err;
        return ok;
    }

    bool CadLaserProcessPort::previewJob(const LaserParams& params, QString* error)
    {
        // 预览使用与正式加工相同的参数/编译来源，只执行编译检查，
        // 不产生设备运动，也不启动 ProcessingJobService。
        if (!m_services && !m_previewCompiler)
        {
            if (error)
                *error = QStringLiteral("CAD scene is not connected or is closing for preview.");
            return false;
        }
        if (!params.isValid())
        {
            if (error)
                *error = QStringLiteral("Invalid laser parameters.");
            return false;
        }
        // documentId 由 Services 的多文档宿主提供；场景/图层解析在 UiCad 内部完成。
        const QString documentId = activeDocumentId();
        if (documentId.isEmpty())
        {
            if (error)
                *error = QStringLiteral("CAD scene is not connected or is closing for preview.");
            return false;
        }
        const CadUi::LaserJobSpec spec = makeSpec(params, true);
        if (m_previewCompiler)
        {
            QString compileError;
            const bool compiled = m_previewCompiler(documentId, spec, compileError);
            if (!compiled && error)
                *error = compileError.isEmpty() ? QStringLiteral("CAM compile failed.") : compileError;
            return compiled;
        }
        QString compileError;
        const bool compiled = CadUi::compileLaserPreview(documentId, spec, compileError);
        if (!compiled && error)
            *error = compileError;
        return compiled;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
