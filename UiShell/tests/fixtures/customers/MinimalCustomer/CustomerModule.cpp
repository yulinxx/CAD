#include "UiShell/Contract/CustomerModule.h"
#include "UiShell/Contract/BuildFingerprint.h"

#include <QString>

// 静态链接时 qrc 资源对象需要被显式引用一次，否则可能被链接器丢弃。
// Q_INIT_RESOURCE 会就地声明资源初始化函数，必须在全局命名空间里调用，
// 因此这个函数不放进客户命名空间。
static void UiInitMinimalCustomerResources()
{
    Q_INIT_RESOURCE(UiMinimalCustomerProfile);  // 内嵌 profile（ui.json），见 cmake/UiCustomerProfile.cmake
}

namespace
{
    // 客户显示名：固定为工程名，不翻译。
    QString customerDisplayName()
    {
        return QStringLiteral("Minimal");
    }

    // 最小客户没有额外部件；owner 仍需一个在客户库内释放的对象。
    class ModuleParts final : public AA::IApiObject
    {
    public:
        void destroy() override
        {
            delete this;  // 在客户库内释放，不跨 CRT
        }
    };
}  // namespace

namespace AA
{
    const char* customerBuildFingerprint() noexcept
    {
        return UI_BUILD_FINGERPRINT;
    }

    CustomerModule createCustomerModule()
    {
        UiInitMinimalCustomerResources();

        auto* parts = new ModuleParts();

        CustomerModule module;
        module.owner = parts;
        module.strId = QStringLiteral("minimal");
        module.strDisplayName = customerDisplayName();
        module.displayNameFn = &customerDisplayName;

        // 只读 ui.json 声明面板与区域；中心视图、命令目录、算法服务等
        // 可选指针全部保持为空，由 shell 的默认行为兜底。
        module.strProfilePath = QString::fromUtf8(UI_CUSTOMER_PROFILE);
        module.strStyleSeries = QStringLiteral("minimal");
        return module;
    }
}  // namespace AA
