#pragma once

#include <QString>

#include "UiCad/ProductInfo.h"

namespace Apr
{
    inline QString customerDisplayName()
    {
        return QStringLiteral("April");
    }

    inline CadUi::ProductInfo makeProductInfo()
    {
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("April");
        info.organizationName = QStringLiteral("April");
        info.fileFilterName = QStringLiteral("April 2D File");
        info.screenshotsSubdir = QStringLiteral("April/Screenshots");
        return info;
    }
}  // namespace Apr
