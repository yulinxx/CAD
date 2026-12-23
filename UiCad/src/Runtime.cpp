#include "UiCad/Runtime.h"

#include <memory>
#include <utility>

#include <QMainWindow>
#include <QWidget>

#include "Composition/ApplicationCompositionRoot.h"
#include "Log/AprLogger.h"
#include "Services/CadServices.h"
#include "Services/NullServices.h"
#include "Services/ProductInfoStore.h"
#include "UI/Interaction/UiInteractionGate.h"
#include "UI/Settings/SettingsService.h"

namespace CadUi
{
namespace
{
class RuntimeImpl final : public Runtime
{
public:
    ~RuntimeImpl() override
    {
        shutdown();
    }

    bool build(QWidget* hostWindow, const ProductInfo& productInfo) override
    {
        // 幂等：装配完成后重复调用直接返回当前状态。
        if (m_root)
            return m_root->isBuilt();

        auto* window = qobject_cast<QMainWindow*>(hostWindow);
        if (!window)
            return false;

        // 进程内只允许一个活动 Runtime：共享层仍持有进程级引擎单例，
        // 第二个装配中的产品会与其争用，因此在 Runtime 自身登记并拒绝。
        if (s_activeRuntime != nullptr)
        {
            APR_ERROR("[CadUi::Runtime] another runtime is already active; refusing to build a second one");
            return false;
        }

        // 组合根构造的服务（急停设置身份、截图目录、文件过滤器）在装配期就会读取产品标识，
        // 因此必须在创建 ApplicationCompositionRoot 之前注入。
        const ProductInfo previousInfo = CadUi::productInfo();
        CadUi::setProductInfo(productInfo);

        auto root = std::make_unique<ApplicationCompositionRoot>();
        root->setMainWindow(window);
        // 算法长任务期间由 UiInteractionGate 禁用主界面；必须在这里把根窗口交给 Gate，
        // 否则 lock() 只增加计数、界面实际不会禁用（进度框是独立窗口，不受影响）。
        UiInteractionGate::instance().setRootWidget(window);
        if (!root->build())
        {
            UiInteractionGate::instance().setRootWidget(nullptr);
            CadUi::setProductInfo(previousInfo);
            return false;
        }

        auto services = std::make_unique<CadServices>(*root);
        services->setShellHost(m_shellHost);

        m_root = std::move(root);
        m_services = std::move(services);
        s_activeRuntime = this;
        return true;
    }

    void setShellHost(AA::IShellHost* shellHost) override
    {
        m_shellHost = shellHost;
        if (m_services)
            m_services->setShellHost(shellHost);
    }

    Services& services() override
    {
        return m_services ? static_cast<Services&>(*m_services) : static_cast<Services&>(m_fallback);
    }

    void shutdown() override
    {
        // Runtime 是组合根的唯一 owner，退出保存必须发生在 root 销毁之前。
        // （历史上由 ProductStartup 的 aboutToQuit 钩子经进程级单例完成。）
        if (m_root)
        {
            if (auto* settings = m_root->settingsService())
                settings->saveCurrentCommonSettings();
        }

        // 先释放依赖组合根的服务，再销毁组合根。
        m_services.reset();
        m_root.reset();
        UiInteractionGate::instance().setRootWidget(nullptr);
        if (s_activeRuntime == this)
            s_activeRuntime = nullptr;
    }

private:
    static RuntimeImpl* s_activeRuntime;

    std::unique_ptr<ApplicationCompositionRoot> m_root;
    std::unique_ptr<CadServices> m_services;
    NullServices m_fallback;
    AA::IShellHost* m_shellHost{ nullptr };
};

RuntimeImpl* RuntimeImpl::s_activeRuntime = nullptr;
} // namespace

Runtime* createRuntime()
{
    return new RuntimeImpl();
}

void destroyRuntime(Runtime* runtime)
{
    delete runtime;
}
} // namespace CadUi
