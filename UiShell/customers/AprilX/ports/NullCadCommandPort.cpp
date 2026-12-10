#include "NullCadCommandPort.h"

namespace AprX
{
    bool NullCadCommandPort::dispatch(const QString& commandId, const QVariantMap&)
    {
        m_lastRejected = commandId;
        return false;
    }
}  // namespace AprX
