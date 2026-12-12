#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadLaserProcessPort.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "Hardware/DeviceHost.h"
#include "Hardware/ProcessingJobService.h"
#include "Hardware/ToolpathJobSpec.h"
#include "UI/Safety/EmergencyStopController.h"
#include "laser/LaserParams.h"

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
            // airAssist is currently a UI-side parameter in AprilX LaserParams;
            // it is not yet part of Eg::ProcessParams. Keep it validated at UI
            // level and do not fabricate a hardware mapping here.
            return spec;
        }
    }

    void CadLaserProcessPort::attach(ApplicationCompositionRoot* root)
    {
        m_root = root;
    }

    bool CadLaserProcessPort::isConnected() const
    {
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
        auto* job = m_root->processingJobService();
        auto* scene = m_root->sceneManager();
        auto* layers = m_root->layerManager();
        if (!job || !scene)
        {
            if (error)
                *error = QStringLiteral("Processing service or scene is unavailable.");
            return false;
        }
        ToolpathJobSpec spec = makeSpec(params, false);
        QString err;
        const bool ok = job->startJob(*scene, layers, spec, err);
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
        const bool ok = m_root->processingJobService()->pauseJob(err);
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
        const bool ok = m_root->processingJobService()->resumeJob(err);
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
        const bool ok = m_root->processingJobService()->abortJob(err);
        if (!ok && error) *error = err;
        return ok;
    }

    bool CadLaserProcessPort::emergencyStop(QString* error)
    {
        // Safety-first: trigger hardware emergency stop and controller latch even if
        // processing service is unavailable/partially connected.
        bool ok = true;
        QString err;
        if (m_root && m_root->deviceHost())
            m_root->deviceHost()->requestEmergencyStop();
        if (m_root && m_root->emergencyStopController())
            m_root->emergencyStopController()->triggerEmergencyStop();
        if (m_root && m_root->processingJobService())
        {
            QString abortErr;
            if (m_root->processingJobService()->isRunning() || m_root->processingJobService()->isPaused())
                ok = m_root->processingJobService()->abortJob(abortErr);
            if (!abortErr.isEmpty())
                err = abortErr;
        }
        if (!ok && error)
            *error = err.isEmpty() ? QStringLiteral("Emergency stop requested, but job abort was not acknowledged.") : err;
        return ok;
    }

    bool CadLaserProcessPort::previewJob(const LaserParams& params, QString* error)
    {
        // Preview uses the same CAM compilation inputs as a real job.
        // We compile/validate by starting a dry-run style request is not exposed;
        // instead we validate service readiness and parameters here and rely on
        // the same ProcessingJobService compilation path when execution is requested.
        // For safety, preview never starts device motion.
        if (!m_root || !m_root->isBuilt() || !m_root->sceneManager())
        {
            if (error)
                *error = QStringLiteral("CAD scene is not connected for preview.");
            return false;
        }
        if (!params.isValid())
        {
            if (error)
                *error = QStringLiteral("Invalid laser parameters.");
            return false;
        }
        (void)makeSpec(params, true);
        if (error)
            *error = QString();
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
