#pragma once

#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <QWidget>

#include <functional>
#include <memory>

namespace AA
{
class IShellRuntime;
}

namespace CadUi
{
class Services;

using ArrayCommandHook = std::function<bool(const QString& commandId, const QVariantMap& params,
                                            std::function<void(const QJsonObject&)> submit,
                                            QWidget* dialogParent)>;

class ArrayAlgorithmRegistration
{
public:
    virtual ~ArrayAlgorithmRegistration() = default;
    virtual bool attach(Services& services, AA::IShellRuntime* shell, QWidget* dialogParent,
                        ArrayCommandHook commandHook = {}) = 0;

    // 命令目录收到命令时调用：属于阵列命令则完成参数解析/对话框/提交并返回 true，
    // 否则返回 false，由调用方继续原分派。未装配时返回 false。
    virtual bool dispatch(const QString& commandId, const QVariantMap& params) = 0;
};

std::unique_ptr<ArrayAlgorithmRegistration> createArrayAlgorithm();
} // namespace CadUi
