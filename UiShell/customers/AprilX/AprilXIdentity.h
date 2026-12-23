#pragma once

#include <QString>

#include "UiCad/ProductInfo.h"

namespace AprX
{
    inline QString customerDisplayName()
    {
        return QStringLiteral("AprilX");
    }

    inline CadUi::ProductInfo makeProductInfo()
    {
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilX");
        info.organizationName = QStringLiteral("AprilX");
        info.fileFilterName = QStringLiteral("AprilX CAD File");
        info.screenshotsSubdir = QStringLiteral("AprilX/Screenshots");
        return info;
    }
}  // namespace AprX
