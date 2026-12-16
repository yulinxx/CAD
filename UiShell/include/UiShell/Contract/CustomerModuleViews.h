#pragma once

#include "UiShell/Contract/CustomerModule.h"

namespace AA
{
    // C6: narrow read-only views over CustomerModule.
    // Compatible layer: existing code can keep using CustomerModule,
    // new code can depend on a smaller capability surface.

    class ICustomerCommandView
    {
    public:
        virtual const ICommandCatalog* commandCatalog() const = 0;
        virtual ICommandInvoker* commandInvoker() const = 0;
        virtual ICommandProfileRegistrar* commandProfileRegistrar() const = 0;
        virtual const ICommandState* commandState() const = 0;

    protected:
        ~ICustomerCommandView() = default;
    };

    class ICustomerViewProviderView
    {
    public:
        virtual ICenterViewProvider* centerView() const = 0;
        virtual ITitleBarFactory* titleBar() const = 0;
        virtual IStatusBarFactory* statusBar() const = 0;
        virtual const QString& styleSeries() const = 0;

    protected:
        ~ICustomerViewProviderView() = default;
    };

    class ICustomerAlgorithmView
    {
    public:
        virtual IAlgorithmService* algorithmService() const = 0;
        virtual const AlgorithmCatalog* algorithmCatalog() const = 0;

    protected:
        ~ICustomerAlgorithmView() = default;
    };

    class ICustomerLifecycleView
    {
    public:
        virtual ApplicationHook afterBootstrap() const = 0;
        virtual ApplicationHook onApplicationShutdown() const = 0;
        virtual IRuntimeBinding* runtimeBinding() const = 0;
        virtual const QString& profilePath() const = 0;

    protected:
        ~ICustomerLifecycleView() = default;
    };

    // 装配期只读视图：面板/对话框工厂与命令→对话框绑定。
    // 装配器不再需要看到 CustomerModule 的其余字段（owner、owner 内部实现等）。
    class ICustomerAssemblyView
    {
    public:
        virtual const QString& moduleId() const = 0;
        virtual const QList<WidgetFactoryBinding>& widgetFactories() const = 0;
        virtual const QList<DlgFactoryBinding>& dialogFactories() const = 0;
        virtual const QList<DialogCmdBinding>& dialogBindings() const = 0;

    protected:
        ~ICustomerAssemblyView() = default;
    };

    // Read-only adapter: exposes narrow views without changing CustomerModule ownership.
    class CustomerModuleViews final
        : public ICustomerCommandView
        , public ICustomerViewProviderView
        , public ICustomerAlgorithmView
        , public ICustomerLifecycleView
        , public ICustomerAssemblyView
    {
    public:
        explicit CustomerModuleViews(const CustomerModule& module)
            : m_module(module)
        {
        }

        const ICommandCatalog* commandCatalog() const override { return m_module.cmdCatalog; }
        ICommandInvoker* commandInvoker() const override { return m_module.cmdInvoker; }
        ICommandProfileRegistrar* commandProfileRegistrar() const override { return m_module.cmdProfileRegistrar; }
        const ICommandState* commandState() const override { return m_module.cmdState; }

        ICenterViewProvider* centerView() const override { return m_module.centerView; }
        ITitleBarFactory* titleBar() const override { return m_module.titleBar; }
        IStatusBarFactory* statusBar() const override { return m_module.statusBar; }
        const QString& styleSeries() const override { return m_module.strStyleSeries; }

        IAlgorithmService* algorithmService() const override { return m_module.algorithmService; }
        const AlgorithmCatalog* algorithmCatalog() const override { return m_module.algorithmCatalog; }

        ApplicationHook afterBootstrap() const override { return m_module.afterBootstrap; }
        ApplicationHook onApplicationShutdown() const override { return m_module.onApplicationShutdown; }
        IRuntimeBinding* runtimeBinding() const override { return m_module.runtimeBinding; }
        const QString& profilePath() const override { return m_module.strProfilePath; }

        const QString& moduleId() const override { return m_module.strId; }
        const QList<WidgetFactoryBinding>& widgetFactories() const override { return m_module.listWidgetFactoriesBind; }
        const QList<DlgFactoryBinding>& dialogFactories() const override { return m_module.listDlgFactoriesBind; }
        const QList<DialogCmdBinding>& dialogBindings() const override { return m_module.listDialogBind; }

        const CustomerModule& module() const { return m_module; }

    private:
        const CustomerModule& m_module;
    };
}  // namespace AA
