#pragma once

#include "UiCad/ArrayAlgorithm.h"

#include <memory>

class QObject;

namespace UiDialogs
{
    class SchemaParameterDialog;
}

namespace CadUi
{
    class ArrayResultApplier;
    class ArrayCommandController;
    class ArrayCommandInterceptor;
}

namespace CadUi
{
    // 阵列算法纵切片的装配实现：持有全部对象，随 Registration 销毁而释放。
    class ArrayAlgorithmImpl final : public ArrayAlgorithmRegistration
    {
    public:
        ArrayAlgorithmImpl();
        ~ArrayAlgorithmImpl() override;

        bool attach(Services& services, AA::IShellRuntime* shell, QWidget* dialogParent,
            ArrayCommandHook commandHook) override;
        bool dispatch(const QString& commandId, const QVariantMap& params) override;

    private:
        std::unique_ptr<CadUi::ArrayResultApplier> m_applier;
        std::unique_ptr<CadUi::ArrayCommandController> m_controller;
        std::unique_ptr<CadUi::ArrayCommandInterceptor> m_interceptor;
    };
} // namespace CadUi
