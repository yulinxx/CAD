#include "LaserJobController.h"

#include <algorithm>
#include <cmath>

namespace AprX
{
    LaserJobController::LaserJobController(ILaserProcessPort* port, QObject* parent)
        : QObject(parent)
        , m_port(port)
    {
    }

    void LaserJobController::setPowerPercent(int value)
    {
        const int clamped = qBound(1, value, 100);
        if (m_params.powerPercent == clamped)
            return;
        m_params.powerPercent = clamped;
        emit paramsChanged();
    }

    void LaserJobController::setSpeedMmPerSec(double value)
    {
        const double clamped = qBound(1.0, value, 10000.0);
        if (qFuzzyCompare(m_params.speedMmPerSec, clamped))
            return;
        m_params.speedMmPerSec = clamped;
        emit paramsChanged();
    }

    void LaserJobController::setPasses(int value)
    {
        const int clamped = qBound(1, value, 99);
        if (m_params.passes == clamped)
            return;
        m_params.passes = clamped;
        emit paramsChanged();
    }

    void LaserJobController::setFocusMm(double value)
    {
        const double clamped = qBound(-50.0, value, 50.0);
        if (qFuzzyCompare(m_params.focusMm, clamped))
            return;
        m_params.focusMm = clamped;
        emit paramsChanged();
    }

    void LaserJobController::setAirAssist(bool value)
    {
        if (m_params.airAssist == value)
            return;
        m_params.airAssist = value;
        emit paramsChanged();
    }

    bool LaserJobController::callPort(bool (ILaserProcessPort::*method)(QString*), const char* action)
    {
        if (!m_port)
        {
            m_errorText = QStringLiteral("Laser port is not installed.");
            emit errorTextChanged();
            return false;
        }
        QString error;
        const bool ok = (m_port->*method)(&error);
        if (!ok)
        {
            m_errorText = error.isEmpty()
                ? QStringLiteral("Laser action %1 was rejected.").arg(QString::fromLatin1(action))
                : error;
            emit errorTextChanged();
        }
        return ok;
    }

    bool LaserJobController::start()
    {
        if (!canStart())
        {
            emit statusMessage(QStringLiteral("Current state (%1) cannot start a job.").arg(stateText()));
            return false;
        }
        if (!m_params.isValid())
        {
            m_state = LaserJobState::Error;
            m_errorText = QStringLiteral("Invalid laser parameters.");
            emit errorTextChanged();
            emit stateChanged();
            return false;
        }
        QString error;
        const bool ok = m_port && m_port->startJob(m_params, &error);
        if (!ok)
        {
            m_state = LaserJobState::Error;
            m_errorText = error.isEmpty() ? QStringLiteral("Laser device is not connected.") : error;
            emit errorTextChanged();
            emit stateChanged();
            emit statusMessage(m_errorText);
            return false;
        }
        m_errorText.clear();
        emit errorTextChanged();
        m_state = LaserJobState::Running;
        emit stateChanged();
        emit statusMessage(QStringLiteral("Laser job started."));
        return true;
    }

    bool LaserJobController::pause()
    {
        if (!canPause() || !callPort(&ILaserProcessPort::pauseJob, "pause"))
            return false;
        m_state = LaserJobState::Paused;
        emit stateChanged();
        emit statusMessage(QStringLiteral("Laser job paused."));
        return true;
    }

    bool LaserJobController::resume()
    {
        if (!canResume() || !callPort(&ILaserProcessPort::resumeJob, "resume"))
            return false;
        m_state = LaserJobState::Running;
        emit stateChanged();
        emit statusMessage(QStringLiteral("Laser job resumed."));
        return true;
    }

    bool LaserJobController::stop()
    {
        if (!canStop() || !callPort(&ILaserProcessPort::stopJob, "stop"))
            return false;
        m_state = LaserJobState::Stopped;
        emit stateChanged();
        emit statusMessage(QStringLiteral("Laser job stopped."));
        return true;
    }

    bool LaserJobController::emergencyStop()
    {
        // 安全语义优先于回执：先锁存 Error 态并上报，端口回执失败也不能恢复为可运行态。
        QString error;
        const bool acknowledged = m_port && m_port->emergencyStop(&error);
        m_state = LaserJobState::Error;
        m_errorText = acknowledged
            ? QStringLiteral("Emergency stop engaged.")
            : (error.isEmpty() ? QStringLiteral("Emergency stop engaged (port unacknowledged).") : error);
        emit errorTextChanged();
        emit stateChanged();
        emit statusMessage(m_errorText);
        return acknowledged;
    }

    bool LaserJobController::preview()
    {
        if (!m_params.isValid())
        {
            emit statusMessage(QStringLiteral("Invalid laser parameters."));
            return false;
        }
        QString error;
        const bool ok = m_port && m_port->previewJob(m_params, &error);
        if (!ok)
        {
            emit statusMessage(error.isEmpty()
                ? QStringLiteral("Laser preview is not available.")
                : error);
            return false;
        }
        emit statusMessage(QStringLiteral("Laser preview ready (same CAM parameters)."));
        return true;
    }

    void LaserJobController::resetError()
    {
        if (m_state != LaserJobState::Error)
            return;
        m_state = LaserJobState::Ready;
        m_errorText.clear();
        emit errorTextChanged();
        emit stateChanged();
    }

    double LaserJobController::estimatedSeconds(double pathLengthMm) const
    {
        if (pathLengthMm <= 0.0 || m_params.speedMmPerSec <= 0.0)
            return 0.0;
        return pathLengthMm * static_cast<double>(m_params.passes) / m_params.speedMmPerSec;
    }
}  // namespace AprX
