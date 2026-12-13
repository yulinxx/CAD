#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadLaserProcessPort.h"

#include "model/DocumentLifecycle.h"
#include "DocumentSceneStore.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "Hardware/DeviceHost.h"
#include "Hardware/ProcessingJobService.h"
#include "Hardware/ToolpathJobSpec.h"
#include "UI/Safety/EmergencyStopController.h"
#include "laser/LaserParams.h"

#if defined(BUILD_CAM)
#include "CAM/CamCore.h"
#include "CAM/CamInputBridge.h"
#include "Engine2D/Interaction/LayerManager.h"
#endif

namespace AprX
{
    namespace
    {
        ToolpathJobSpec makeSpec(const LaserParams& params, bool preview)
        {
            ToolpathJobSpec spec;
            spec.jobId = preview ? QStringLiteral("aprilx-preview") : QStringLiteral("aprilx-job");
            spec.defaultParams.powerPercent = static_cast<double>(params.powerPercent);
            spec.defaultParams.speedMmPerSec = params.speedMmPerSec;
            spec.defaultParams.passes = params.passes;
            spec.defaultParams.focusOffsetMm = params.focusMm;
            // 气辅目前只是 AprilX 激光参数中的 UI 字段，尚未进入 Eg::ProcessParams；
            // 保留 UI 层校验，不在此虚构硬件映射。
            return spec;
        }
    }

    void CadLaserProcessPort::attach(ApplicationCompositionRoot* root)
    {
        m_root = root;
    }

    bool CadLaserProcessPort::isConnected() const
    {
        if (m_jobTransport)
            return true;
        return m_root && m_root->isBuilt() && m_root->deviceHost() != nullptr
            && m_root->processingJobService() != nullptr;
    }

    bool CadLaserProcessPort::startJob(const LaserParams& params, QString* error)
    {
        if (!isConnected())
        {
            if (error)
                *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        auto* job = m_root ? m_root->processingJobService() : nullptr;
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
        if ((!job && !m_jobTransport) || !scene)
        {
            if (error)
                *error = QStringLiteral("Processing service or scene is unavailable.");
            return false;
        }
        ToolpathJobSpec spec = makeSpec(params, false);
        QString err;
        const bool ok = m_jobTransport
            ? m_jobTransport->startJob(*scene, layers, spec, err)
            : job->startJob(*scene, layers, spec, err);
        if (!ok && error)
            *error = err.isEmpty() ? QStringLiteral("Failed to start laser job.") : err;
        return ok;
    }

    bool CadLaserProcessPort::pauseJob(QString* error)
    {
        if (!isConnected())
        {
            if (error) *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        QString err;
        auto* job = m_root ? m_root->processingJobService() : nullptr;
        const bool ok = m_jobTransport ? m_jobTransport->pauseJob(err) : job->pauseJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::resumeJob(QString* error)
    {
        if (!isConnected())
        {
            if (error) *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        QString err;
        auto* job = m_root ? m_root->processingJobService() : nullptr;
        const bool ok = m_jobTransport ? m_jobTransport->resumeJob(err) : job->resumeJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::stopJob(QString* error)
    {
        if (!isConnected())
        {
            if (error) *error = QStringLiteral("CAD/Hardware services are not connected.");
            return false;
        }
        QString err;
        auto* job = m_root ? m_root->processingJobService() : nullptr;
        const bool ok = m_jobTransport ? m_jobTransport->abortJob(err) : job->abortJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::emergencyStop(QString* error)
    {
        // 安全优先：即使加工服务不可用或只接通一部分，也要触发硬件急停与控制器锁存。
        bool ok = true;
        QString err;
        if (m_root && m_root->deviceHost())
            m_root->deviceHost()->requestEmergencyStop();
        if (m_root && m_root->emergencyStopController())
            m_root->emergencyStopController()->triggerEmergencyStop();
        if (m_jobTransport)
        {
            QString abortErr;
            if (m_jobTransport->isRunning() || m_jobTransport->isPaused())
                ok = m_jobTransport->abortJob(abortErr);
            if (!abortErr.isEmpty())
                err = abortErr;
        }
        else if (m_root && m_root->processingJobService())
        {
            auto* job = m_root->processingJobService();
            QString abortErr;
            if (job->isRunning() || job->isPaused())
                ok = job->abortJob(abortErr);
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
        const bool rootReady = m_root && m_root->isBuilt();
        if ((!rootReady && !m_previewCompiler) || !ctx || !ctx->scene2D || !ctx->lifecycle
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
        const ToolpathJobSpec spec = makeSpec(params, true);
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
#if defined(BUILD_CAM)
        if (!CamBridge::abiCompatible())
        {
            if (error)
                *error = QStringLiteral("CAM ABI is incompatible.");
            return false;
        }
        const Cam::ToolpathJobInput input = CamBridge::buildJobInput(
            *ctx->scene2D, ctx->layerManager2D.get(), spec);
        Cam::CamPlan plan;
        Cam::CamResult result = Cam::compile(input, plan, nullptr);
        if (!result.ok)
        {
            if (error)
                *error = QString::fromStdString(result.message.empty()
                    ? std::string("CAM compile failed.")
                    : result.message);
            return false;
        }
        if (error)
            error->clear();
        return true;
#else
        (void)spec;
        if (error)
            *error = QStringLiteral("CAM module is not available in this build.");
        return false;
#endif
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
