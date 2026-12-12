#pragma once

#include <QString>
#include <QVariant>
#include <QVariantList>
#include <functional>

namespace AprX
{
    // 场景/属性绑定端口：桥接 QML 与引擎场景/选择服务。
    // Phase 2b：CadSceneBindingPort 连接真实 SceneManager/SelectionService；
    // 无 CAD 时由空实现返回空模型。
    class ISceneBindingPort
    {
    public:
        virtual ~ISceneBindingPort() = default;

        virtual bool isConnected() const = 0;

        using ChangeHandler = std::function<void()>;
        virtual void setChangeHandler(ChangeHandler handler) = 0;

        virtual void setActiveDocument(const QString& documentId, bool isThreeD) = 0;
        virtual QVariantList sceneItems(bool threeD) const = 0;
        virtual QVariantList propertyItems(bool threeD) const = 0;
        virtual QString selectionSummary(bool threeD) const = 0;

        virtual void select(const QString& id, bool additive, bool threeD) = 0;
        virtual void setVisible(const QString& id, bool visible, bool threeD) = 0;
        virtual void setLocked(const QString& id, bool locked, bool threeD) = 0;
        virtual void rename(const QString& id, const QString& name, bool threeD) = 0;
        virtual bool setProperty(const QString& name, const QVariant& value, bool threeD) = 0;
        virtual void refresh() = 0;
    };
}  // namespace AprX
