#include "ArrayAlgorithmImpl.h"

#include "ArrayAlgorithmSlice.h"
#include "ArrayRevisionSource.h"
#include "ArrayCommandController.h"
#include "ArrayCommandInterceptor.h"

#include "Services/CadServices.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "UiCad/Services.h"
#include "UiCad/ProductInfo.h"

#include "UiShell/Assembly/IShellRuntime.h"
#include "UiDialogs/SchemaParameterDialog.h"

#include <Engine2D/Edit/SceneEditService.h>
#include <Engine2D/Core/SceneManager.h>

#include <QCoreApplication>
#include <QDialog>

namespace CadUi
{
    ArrayAlgorithmImpl::ArrayAlgorithmImpl() = default;
    ArrayAlgorithmImpl::~ArrayAlgorithmImpl() = default;

    bool ArrayAlgorithmImpl::attach(Services& services, AA::IShellRuntime* shell,
        QWidget* dialogParent, ArrayCommandHook commandHook)
    {
        // 只接受真实装配后的 CadServices；空实现（NullServices）不装配。
        auto* cadServices = dynamic_cast<CadServices*>(&services);
        if (!cadServices)
            return false;

        ApplicationCompositionRoot& root = cadServices->root();
        SceneEditService* edit = root.sceneEditService();
        Eg::SceneManager* scene = edit ? edit->sceneManager() : nullptr;
        if (!scene)
            return false;

        IAlgorithmHost& host = services.algorithms();

        // 结果落库 + 文档修订号来源（与旧 CustomerModule 一致）。
        m_applier = std::make_unique<Apr::ArrayResultApplier>(edit);
        m_revision = std::make_unique<Apr::ArrayRevisionSource>(scene);
        host.setResultApplier(Apr::kArrayAlgorithmId, m_applier.get());
        host.setDocumentRevisionSource(Apr::kArrayAlgorithmId, m_revision.get());
        host.setCallbackGuard(QCoreApplication::instance());

        // 提交控制器：构造时注册纯计算（带取消/进度）。
        m_controller = std::make_unique<Apr::ArrayCommandController>(&host, scene);
        m_controller->setStatusSink(QCoreApplication::instance(),
            [shell](const QString& message, bool error) {
                Q_UNUSED(error);
                if (shell)
                    shell->showMessage(message);
            });

        // descriptor 登记到客户可见的目录（外壳对话框据此生成表单）。
        host.catalog().add(Apr::createArrayAlgorithmDescriptor());

        // 命令拦截：由外壳提供的 hook 决定参数来源与对话框，提交转给控制器。
        m_interceptor = std::make_unique<Apr::ArrayCommandInterceptor>();
        m_interceptor->setDescriptor(Apr::createArrayAlgorithmDescriptor());
        m_interceptor->setSubmit([this](const QJsonObject& values) {
            if (m_controller)
                m_controller->submit(values);
        });
        m_interceptor->setErrorSink([shell](const QString& message) {
            if (shell)
                shell->showMessage(message);
        });
        if (commandHook)
        {
            // 客户注入的 hook 负责在非显式参数时弹窗；这里把控制器提交包装成 submit 回调。
            m_interceptor->setDialogFactory([dialogParent, commandHook](
                const AA::AlgorithmDescriptor& descriptor, const QJsonObject& initial, bool* accepted) {
                    QJsonObject values;
                    const bool ok = commandHook(descriptor.id, initial.toVariantMap(),
                        [&values](const QJsonObject& v) { values = v; }, dialogParent);
                    if (accepted)
                        *accepted = ok;
                    return ok ? values : QJsonObject();
                });
        }
        else
        {
            // 无 hook 时用共享的 schema 对话框兜底。
            m_interceptor->setDialogFactory([dialogParent](
                const AA::AlgorithmDescriptor& descriptor, const QJsonObject& initial, bool* accepted) {
                    UiDialogs::SchemaParameterDialog dialog(descriptor, initial, dialogParent);
                    const bool ok = dialog.exec() == QDialog::Accepted;
                    if (accepted)
                        *accepted = ok;
                    return ok ? dialog.values() : QJsonObject();
                });
        }
        m_interceptor->setEnabled(true);
        return true;
    }

    bool ArrayAlgorithmImpl::dispatch(const QString& commandId, const QVariantMap& params)
    {
        return m_interceptor && m_interceptor->dispatch(commandId, params);
    }

    std::unique_ptr<ArrayAlgorithmRegistration> createArrayAlgorithm()
    {
        return std::make_unique<ArrayAlgorithmImpl>();
    }
} // namespace CadUi
