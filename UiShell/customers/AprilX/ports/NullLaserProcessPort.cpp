#include "NullLaserProcessPort.h"

namespace AprX
{
    bool NullLaserProcessPort::reject(QString* error)
    {
        if (error)
            *error = QStringLiteral("Laser device is not connected (hardware port pending, Phase 2).");
        return false;
    }

    bool NullLaserProcessPort::startJob(const LaserParams&, QString* error)
    {
        return reject(error);
    }

    bool NullLaserProcessPort::pauseJob(QString* error)
    {
        return reject(error);
    }

    bool NullLaserProcessPort::resumeJob(QString* error)
    {
        return reject(error);
    }

    bool NullLaserProcessPort::stopJob(QString* error)
    {
        return reject(error);
    }

    bool NullLaserProcessPort::emergencyStop(QString* error)
    {
        return reject(error);
    }

    bool NullLaserProcessPort::previewJob(const LaserParams&, QString* error)
    {
        return reject(error);
    }
}  // namespace AprX
