#include "Services/ProductInfoStore.h"

namespace CadUi
{
namespace
{
ProductInfo neutralDefaults()
{
    ProductInfo info;
    info.applicationName = QStringLiteral("CAD");
    info.organizationName = QStringLiteral("CAD");
    info.fileFilterName = QStringLiteral("CAD File");
    info.screenshotsSubdir = QStringLiteral("Screenshots");
    return info;
}

ProductInfo& storage()
{
    static ProductInfo info = neutralDefaults();
    return info;
}
} // namespace

const ProductInfo& productInfo()
{
    return storage();
}

void setProductInfo(const ProductInfo& info)
{
    storage() = info;
}
} // namespace CadUi
