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
        void setSceneEditService3D(SceneEditService3D* service) { m_sceneEdit3D = service; }
        void setSceneStore(DocumentSceneStore* store) { m_store = store; }

        bool isConnected() const override;
        void setChangeHandler(ChangeHandler handler) override { m_onChanged = std::move(handler); }
        void setActiveDocument(const QString& documentId, bool isThreeD) override;
        QVariantList sceneItems(bool threeD) const override;
        QVariantList propertyItems(bool threeD) const override;
        QString selectionSummary(bool threeD) const override;
        void select(const QString& id, bool additive, bool threeD) override;
        void setVisible(const QString& id, bool visible, bool threeD) override;
        void setLocked(const QString& id, bool locked, bool threeD) override;
        void rename(const QString& id, const QString& name, bool threeD) override;
        bool setProperty(const QString& name, const QVariant& value, bool threeD) override;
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
        SceneEditService3D* m_sceneEdit3D = nullptr;
        std::unique_ptr<SceneObserver2D> m_observer2D;
        QPointer<SceneMonitor3D> m_monitor3D;
        QMetaObject::Connection m_scene3DConnection;
        ChangeHandler m_onChanged;
        QString m_activeDocumentId;
        bool m_activeThreeD = false;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
