#pragma once

#include <QString>

namespace CadUi
{
// 客户产品标识。共享层只读取这些值，不再硬编码具体产品名。
struct ProductInfo
{
    QString applicationName;
    QString organizationName;
    QString fileFilterName;
    QString screenshotsSubdir;
    QString dataRoot;
};
} // namespace CadUi
