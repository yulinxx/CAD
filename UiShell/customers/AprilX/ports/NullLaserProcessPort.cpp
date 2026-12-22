#include "NullLaserProcessPort.h"

namespace AprX
{
    bool NullLaserProcessPort::reject(QString* error)
    {
        if (error)
            *error = QStringLiteral("Laser device is not available in this build.");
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
