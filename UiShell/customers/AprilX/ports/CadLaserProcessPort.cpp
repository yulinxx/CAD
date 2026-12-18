#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadLaserProcessPort.h"

#include "model/DocumentLifecycle.h"
#include "DocumentSceneStore.h"
#include "UiCad/Ports/CompositionPorts.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UI2D/Operation/OperationBus.h"
#include "UiCad/Safety.h"
#include "../../../../UiCad/src/UI/Safety/EmergencyStopController.h"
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
        return m_services != nullptr && m_services->laserJobs().isAvailable();
    }

    bool CadLaserJobTransport::startJob(const Eg::SceneManager& scene, const LayerManager* layers,
                                        const CadUi::LaserJobSpec& spec, QString& error)
    {
        if (!m_services)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return m_services->laserJobs().startJob(scene, layers, spec, error);
    }

    bool CadLaserJobTransport::pauseJob(QString& error)
    {
        if (!m_services)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return m_services->laserJobs().pauseJob(error);
    }

    bool CadLaserJobTransport::resumeJob(QString& error)
    {
        if (!m_services)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return m_services->laserJobs().resumeJob(error);
    }

    bool CadLaserJobTransport::abortJob(QString& error)
    {
        if (!m_services)
        {
            error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        return m_services->laserJobs().abortJob(error);
    }

    bool CadLaserJobTransport::isRunning() const
    {
        return m_services != nullptr && m_services->laserJobs().isRunning();
    }

    bool CadLaserJobTransport::isPaused() const
    {
        return m_services != nullptr && m_services->laserJobs().isPaused();
    }

    void CadLaserProcessPort::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
    }

    CadUi::ILaserJobService* CadLaserProcessPort::jobService() const
    {
        return m_services ? &m_services->laserJobs() : nullptr;
    }

    bool CadLaserProcessPort::isConnected() const
    {
        // 测试可注入传输桩；生产由 CustomerModule 注入 CadLaserJobTransport，
        // 直接 attach(Runtime) 时也认 Services 的加工作业域（未 build 时不可用）。
        if (m_jobTransport)
            return true;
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
        DocumentSceneContext* ctx = m_sceneStore ? m_sceneStore->activeContext() : nullptr;
        auto* scene = ctx ? ctx->scene2D.get() : nullptr;
        auto* layers = ctx ? ctx->layerManager2D.get() : nullptr;
        if (!ctx || !ctx->lifecycle || !ctx->lifecycle->beginSynchronousOperation())
        {
            if (error)
                *error = QStringLiteral("The target document is closing or unavailable.");
            return false;
        }
        struct CloseGuard
        {
            DocumentLifecycle* lifecycle;
            ~CloseGuard() { lifecycle->endSynchronousOperation(); }
        } closeGuard{ctx->lifecycle};
        if (!scene)
        {
            if (error)
                *error = QStringLiteral("Processing service or scene is unavailable.");
            return false;
        }
        CadUi::LaserJobSpec spec = makeSpec(params, false);
        QString err;
        const bool ok = m_jobTransport
            ? m_jobTransport->startJob(*scene, layers, spec, err)
            : jobs->startJob(*scene, layers, spec, err);
        if (!ok && error)
            *error = err.isEmpty() ? QStringLiteral("Failed to start laser job.") : err;
        return ok;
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
        CadUi::ILaserJobService* jobs = jobService();
        if (jobs)
        {
            // UiCad 端口内部先请求 DeviceHost 关光/停机，再锁存急停状态机。
            jobs->requestEmergencyStop();
        }
        else if (auto* ports = m_services ? dynamic_cast<CadUi::CompositionPorts*>(m_services) : nullptr)
        {
            if (EmergencyStopController* safety = ports->emergencyStopController())
                safety->triggerEmergencyStop();
            // 组合根注册的 Laser_EmergencyStop 负责请求 DeviceHost 停光停机并中止根作业；
            // 客户端口不持有组合根，只能经过渡窄口的总线执行同一动作。
            if (OperationBus* bus = ports->operationBus2D())
                bus->run(OperationId::Laser_EmergencyStop);
        }
        if (m_jobTransport)
        {
            QString abortErr;
            if (m_jobTransport->isRunning() || m_jobTransport->isPaused())
                ok = m_jobTransport->abortJob(abortErr);
            if (!abortErr.isEmpty())
                err = abortErr;
        }
        else if (jobs)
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
        // 预览使用与真实加工相同的 CAM 输入和参数，只执行编译检查，
        // 不产生设备运动，也不启动 ProcessingJobService。
        DocumentSceneContext* ctx = m_sceneStore ? m_sceneStore->activeContext() : nullptr;
        const bool runtimeReady = m_services != nullptr;
        if ((!runtimeReady && !m_previewCompiler) || !ctx || !ctx->scene2D || !ctx->lifecycle
            || !ctx->lifecycle->beginSynchronousOperation())
        {
            if (error)
                *error = QStringLiteral("CAD scene is not connected or is closing for preview.");
            return false;
        }
        struct CloseGuard
        {
            DocumentLifecycle* lifecycle;
            ~CloseGuard() { lifecycle->endSynchronousOperation(); }
        } closeGuard{ctx->lifecycle};
        if (!params.isValid())
        {
            if (error)
                *error = QStringLiteral("Invalid laser parameters.");
            return false;
        }
        const CadUi::LaserJobSpec spec = makeSpec(params, true);
        if (m_previewCompiler)
        {
            QString compileError;
            const bool compiled = m_previewCompiler(*ctx->scene2D, ctx->layerManager2D.get(), spec, compileError);
            if (!compiled)
            {
                if (error)
                    *error = compileError.isEmpty() ? QStringLiteral("CAM compile failed.") : compileError;
                return false;
            }
            if (error)
                error->clear();
            return true;
        }
        QString compileError;
        if (!CadUi::compileLaserPreview(*ctx->scene2D, ctx->layerManager2D.get(), spec, compileError))
        {
            if (error)
                *error = compileError;
            return false;
        }
        if (error)
            error->clear();
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
