#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadLaserProcessPort.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Interaction/LayerManager.h"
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
        // B2：经 Services 的活动场景访问口取能力，不再持有 DocumentSceneStore。
        m_sceneAccess = &m_services->activeSceneAccess();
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
        // B2：取活动场景 + lifecycle 守卫下沉到 IActiveSceneAccess；句柄按既有约定 cast 回引擎类型。
        CadUi::LaserJobSpec spec = makeSpec(params, false);
        QString sceneError;
        const bool ok = m_sceneAccess && m_sceneAccess->withActiveScene2D(
            [&](const CadUi::ActiveSceneHandle& handle) {
                auto* scene = static_cast<Eg::SceneManager*>(handle.scene);
                auto* layers = static_cast<LayerManager*>(handle.layers);
                if (!scene)
                    return false;
                QString err;
                const bool started = m_jobTransport
                    ? m_jobTransport->startJob(*scene, layers, spec, err)
                    : jobs->startJob(*scene, layers, spec, err);
                if (!started && error)
                    *error = err.isEmpty() ? QStringLiteral("Failed to start laser job.") : err;
                return started;
            }, &sceneError);
        if (!ok && error && error->isEmpty())
            *error = sceneError.isEmpty() ? QStringLiteral("The target document is closing or unavailable.") : sceneError;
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
        // 预览使用与真实加工相同的 CAM 输入和参数，只执行编译检查，
        // 不产生设备运动，也不启动 ProcessingJobService。
        const bool runtimeReady = m_services != nullptr;
        if ((!runtimeReady && !m_previewCompiler) || !m_sceneAccess)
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
        const CadUi::LaserJobSpec spec = makeSpec(params, true);
        QString sceneError;
        const bool ok = m_sceneAccess->withActiveScene2D(
            [&](const CadUi::ActiveSceneHandle& handle) {
                auto* scene = static_cast<Eg::SceneManager*>(handle.scene);
                auto* layers = static_cast<LayerManager*>(handle.layers);
                if (!scene)
                    return false;
                if (m_previewCompiler)
                {
                    QString compileError;
                    const bool compiled = m_previewCompiler(*scene, layers, spec, compileError);
                    if (!compiled && error)
                        *error = compileError.isEmpty() ? QStringLiteral("CAM compile failed.") : compileError;
                    return compiled;
                }
                QString compileError;
                const bool compiled = CadUi::compileLaserPreview(*scene, layers, spec, compileError);
                if (!compiled && error)
                    *error = compileError;
                return compiled;
            }, &sceneError);
        if (ok && error)
            error->clear();
        if (!ok && error && error->isEmpty())
            *error = sceneError.isEmpty() ? QStringLiteral("CAD scene is not connected or is closing for preview.") : sceneError;
        return ok;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
