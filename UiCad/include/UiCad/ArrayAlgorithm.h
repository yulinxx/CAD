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
                        ArrayCommandHook commandHook) = 0;
};

std::unique_ptr<ArrayAlgorithmRegistration> createArrayAlgorithm();
} // namespace CadUi
