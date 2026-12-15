#pragma once

class QWidget;

namespace AA
{
class IShellHost;
}

namespace CadUi
{
class Services;
struct ProductInfo;

// 客户可见的 CAD 运行时：拥有标准组合根，向客户暴露窄接口服务。
// 生命周期由客户管理（createRuntime/destroyRuntime），构造后先 build()，
// 退出前 shutdown()。公共头不返回 std 类型，避免跨 DLL 边界。
class Runtime
{
public:
    virtual ~Runtime() = default;

    // 用宿主主窗口装配运行时；hostWindow 必须是 QMainWindow，否则失败。
    // 成功后 services() 可用；重复调用幂等。
    virtual bool build(QWidget* hostWindow, const ProductInfo& productInfo) = 0;

    // 注入外壳宿主（命令调用出口）；可在 build() 前后调用。
    virtual void setShellHost(AA::IShellHost* shellHost) = 0;

    // 当前服务聚合；未 build() 或已 shutdown() 时返回空实现，引用始终有效。
    virtual Services& services() = 0;

    // 释放服务与组合根；可重复调用。
    virtual void shutdown() = 0;
};

Runtime* createRuntime();
void destroyRuntime(Runtime* runtime);
} // namespace CadUi
