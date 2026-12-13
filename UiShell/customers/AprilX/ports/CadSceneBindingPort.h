#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

#include <memory>
#include <vector>

#include "ISceneBindingPort.h"
#include "Engine/EntityIdGenerator.h"

namespace AprX { class DocumentSceneStore; struct DocumentSceneContext; }

class ApplicationCompositionRoot;
class SceneMonitor3D;
class SceneEditService3D;

namespace Eg
{
    class SceneManager;
    class SceneManager3D;
    struct AprEntity;
}  // namespace Eg

namespace AprX
{
    class CadSceneBindingPort final : public QObject, public ISceneBindingPort
    {
    public:
        CadSceneBindingPort();
        ~CadSceneBindingPort() override;

        void attach(ApplicationCompositionRoot* root);
        // 活动文档/维度变化或 context 释放后，重新绑定观察者并失效快照。
        void refreshActiveContext();
        void setSceneStore(DocumentSceneStore* store) { m_store = store; }

        bool isConnected() const override;
        void setChangeHandler(ChangeHandler handler) override { m_onChanged = std::move(handler); }
        QVariantList sceneItems() const override;
        QVariantList propertyItems() const override;
        int selectedCount() const override;
        QString selectionSummary() const override;
        void select(const QString& id, bool additive) override;
        void setVisible(const QString& id, bool visible) override;
        void setLocked(const QString& id, bool locked) override;
        void rename(const QString& id, const QString& name) override;
        bool setProperty(const QString& name, const QVariant& value) override;
        void refresh() override;

    private:
        class SceneObserver2D;
        void notifyChanged();
        void hook2D();
        void unhook2D();
        void hook3D();
        void unhook3D();
        std::vector<Eg::EntityId> selectedIds2D() const;
        std::vector<Eg::EntityId> selectedIds3D() const;

        ApplicationCompositionRoot* m_root = nullptr;
        DocumentSceneStore* m_store = nullptr;
        Eg::SceneManager* m_scene2D = nullptr;
        Eg::SceneManager3D* m_scene3D = nullptr;
        std::unique_ptr<SceneObserver2D> m_observer2D;
        QMetaObject::Connection m_scene3DConnection;
        ChangeHandler m_onChanged;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
