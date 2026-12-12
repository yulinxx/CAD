#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadSceneBindingPort.h"
#include "DocumentSceneStore.h"

#include <QMetaObject>
#include <QSet>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "Composition/ApplicationCompositionRoot.h"
#include "Engine/EntityIdUtils.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI/Documents/SceneTreeBuilder2D.h"
#include "UI/Documents/SceneTreeModel2D.h"
#include "UI/Services/ISelectionService.h"
#include "UI/Services/SelectionService.h"
#include "UI2D/Service/EntityPropertyEditSession2D.h"
#include "UI2D/Service/EntityPropertyModel2D.h"
#include "UI/Dlg/PropertyItem.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UI/Documents/SceneTreeBuilder3D.h"
#include "UI/Documents/SceneTreeModel3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Service/EntityPropertyEditSession3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#endif

namespace AprX
{
    namespace
    {
        QString displayNameForRow(const SceneTreeRowMeta2D& meta)
        {
            if (!meta.displayName.isEmpty())
                return meta.displayName;
            return meta.typeName;
        }

        QVariantMap propertyToMap(const PropertyItem& item)
        {
            QVariantMap m;
            m.insert(QStringLiteral("category"), item.category);
            m.insert(QStringLiteral("name"), item.name);
            m.insert(QStringLiteral("value"), item.value);
            m.insert(QStringLiteral("tooltip"), item.tooltip);
            m.insert(QStringLiteral("editable"), item.editable);
            switch (item.editType)
            {
            case PropertyEditType::Text: m.insert(QStringLiteral("type"), QStringLiteral("text")); break;
            case PropertyEditType::Number: m.insert(QStringLiteral("type"), QStringLiteral("number")); break;
            case PropertyEditType::Integer: m.insert(QStringLiteral("type"), QStringLiteral("integer")); break;
            case PropertyEditType::CheckBox: m.insert(QStringLiteral("type"), QStringLiteral("bool")); break;
            case PropertyEditType::Color: m.insert(QStringLiteral("type"), QStringLiteral("color")); break;
            default: m.insert(QStringLiteral("type"), QStringLiteral("readonly")); break;
            }
            return m;
        }

        std::vector<Eg::EntityId> parseIds(const QString& id)
        {
            std::vector<Eg::EntityId> out;
            bool ok = false;
            const qlonglong v = id.toLongLong(&ok);
            if (ok)
                out.push_back(static_cast<Eg::EntityId>(v));
            return out;
        }

        void collectSelectedId2D(const char* id, void* context)
        {
            auto* ids = static_cast<std::vector<Eg::EntityId>*>(context);
            if (!id)
                return;
            auto parsed = Eg::parseEntityId(std::string(id));
            if (parsed)
                ids->push_back(*parsed);
        }
    }

    class CadSceneBindingPort::SceneObserver2D final : public Eg::SceneNotifier::IObserver
    {
    public:
        explicit SceneObserver2D(CadSceneBindingPort& owner) : m_owner(owner) {}
        int observerPriority() const override { return Eg::ObserverPriority::SceneTree; }
        void onSceneChanged() override { m_owner.notifyChanged(); }
        void onSelectionChanged() override { m_owner.notifyChanged(); }
        void onEntityAdded(Eg::AprEntity*) override { m_owner.notifyChanged(); }
        void onEntityRemoved() override { m_owner.notifyChanged(); }
        void onEntityReplaced(Eg::AprEntity*, Eg::AprEntity*) override { m_owner.notifyChanged(); }
    private:
        CadSceneBindingPort& m_owner;
    };

    CadSceneBindingPort::CadSceneBindingPort() = default;
    CadSceneBindingPort::~CadSceneBindingPort()
    {
        unhook2D();
        unhook3D();
    }

    void CadSceneBindingPort::attach(ApplicationCompositionRoot* root)
    {
        m_root = root;
        m_scene2D = (m_root && m_root->isBuilt()) ? m_root->sceneManager() : nullptr;
#if BUILD_UI3D
        m_scene3D = (m_root && m_root->isBuilt()) ? m_root->sceneManager3D() : nullptr;
#else
        m_scene3D = nullptr;
#endif
        hook2D();
        hook3D();
    }

    bool CadSceneBindingPort::isConnected() const
    {
        return m_root != nullptr && m_root->isBuilt();
    }

    void CadSceneBindingPort::setActiveDocument(const QString& documentId, bool isThreeD)
    {
        m_activeDocumentId = documentId;
        m_activeThreeD = isThreeD;
        // Per-document isolation (Phase 2b item 2): prefer the session's own
        // scene objects when a DocumentSceneStore is attached.
        if (m_store)
        {
            if (auto* ctx = m_store->find(documentId))
            {
                if (ctx->scene2D)
                {
                    if (m_scene2D != ctx->scene2D.get())
                    {
                        unhook2D();
                        m_scene2D = ctx->scene2D.get();
                        hook2D();
                    }
                }
            }
        }
        notifyChanged();
    }

    void CadSceneBindingPort::notifyChanged()
    {
        if (m_onChanged)
            m_onChanged();
    }

    void CadSceneBindingPort::hook2D()
    {
        unhook2D();
        if (!m_scene2D)
            return;
        m_observer2D = std::make_unique<SceneObserver2D>(*this);
        m_scene2D->addObserver(m_observer2D.get());
    }

    void CadSceneBindingPort::unhook2D()
    {
        if (m_scene2D && m_observer2D)
            m_scene2D->removeObserver(m_observer2D.get());
        m_observer2D.reset();
    }

    void CadSceneBindingPort::hook3D()
    {
        unhook3D();
#if BUILD_UI3D
        if (!m_scene3D)
            return;
        auto* monitor = new SceneMonitor3D(this);
        monitor->watch(m_scene3D);
        m_monitor3D = monitor;
        m_scene3DConnection = connect(monitor, &SceneMonitor3D::sceneChanged, this, [this]() { notifyChanged(); });
        // Selection change notification: 3D selection callbacks are owned by existing
        // selection services; avoid overriding them here. Bridge refreshes after
        // explicit selection/property actions and on sceneChanged.
#endif
    }

    void CadSceneBindingPort::unhook3D()
    {
#if BUILD_UI3D
        if (m_monitor3D)
        {
            m_monitor3D->unwatch();
            m_monitor3D->deleteLater();
            m_monitor3D = nullptr;
        }
        m_scene3DConnection = {};
#endif
    }

    std::vector<Eg::EntityId> CadSceneBindingPort::selectedIds2D() const
    {
        std::vector<Eg::EntityId> ids;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
            {
                if (ctx->selectionService2D)
                {
                    ctx->selectionService2D->visitSelectedIds(&collectSelectedId2D, &ids);
                    return ids;
                }
            }
        }
        if (!m_root || !m_root->isBuilt())
            return ids;
        ISelectionService* sel = m_root->selectionService();
        if (!sel)
            return ids;
        sel->visitSelectedIds(&collectSelectedId2D, &ids);
        return ids;
    }

    std::vector<Eg::EntityId> CadSceneBindingPort::selectedIds3D() const
    {
        std::vector<Eg::EntityId> ids;
#if BUILD_UI3D
        if (!m_scene3D)
            return ids;
        m_scene3D->forEachSelectedEntityId([](Eg::EntityId id, void* ctx) {
            static_cast<std::vector<Eg::EntityId>*>(ctx)->push_back(id);
            return true;
        }, &ids);
#else
        Q_UNUSED(m_scene3D);
#endif
        return ids;
    }

    QVariantList CadSceneBindingPort::sceneItems(bool threeD) const
    {
        QVariantList out;
        if (!m_root || !m_root->isBuilt())
            return out;

        if (threeD)
        {
#if BUILD_UI3D
            if (!m_scene3D)
                return out;
            const auto model = SceneTreeBuilder3D::build(m_scene3D);
            for (const auto& node : model.nodes)
            {
                QVariantMap m;
                m.insert(QStringLiteral("id"), node.id);
                m.insert(QStringLiteral("name"), node.displayName.isEmpty() ? node.typeName : node.displayName);
                m.insert(QStringLiteral("type"), node.typeName);
                m.insert(QStringLiteral("visible"), node.visible);
                m.insert(QStringLiteral("locked"), node.locked);
                m.insert(QStringLiteral("selected"), node.selected);
                m.insert(QStringLiteral("depth"), 0);
                out.push_back(m);
            }
#endif
            return out;
        }

        Eg::SceneManager* scene2D = m_scene2D;
        LayerManager* layers = m_root ? m_root->layerManager() : nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
            {
                if (ctx->scene2D) scene2D = ctx->scene2D.get();
                if (ctx->layerManager2D) layers = ctx->layerManager2D.get();
            }
        }
        if (!scene2D)
            return out;
        const auto topo = SceneTreeBuilder2D::buildTopology(scene2D);
        const QSet<QString> selected = SceneTreeBuilder2D::selectedIds(scene2D);
        for (const auto& row : topo.topLevel)
        {
            const SceneTreeRowMeta2D meta = SceneTreeBuilder2D::rowMeta(scene2D, layers, row);
            QVariantMap m;
            m.insert(QStringLiteral("id"), QString::number(static_cast<qlonglong>(row.id)));
            m.insert(QStringLiteral("name"), displayNameForRow(meta));
            m.insert(QStringLiteral("type"), meta.typeName);
            m.insert(QStringLiteral("layer"), meta.layerName);
            m.insert(QStringLiteral("visible"), meta.visible);
            m.insert(QStringLiteral("locked"), meta.locked);
            m.insert(QStringLiteral("selected"), selected.contains(QString::number(static_cast<qlonglong>(row.id))));
            m.insert(QStringLiteral("isGroup"), row.isGroup);
            m.insert(QStringLiteral("depth"), 0);
            out.push_back(m);
            if (row.isGroup)
            {
                const auto children = SceneTreeBuilder2D::groupMembers(scene2D, row.id);
                for (const auto& child : children)
                {
                    const SceneTreeRowMeta2D cm = SceneTreeBuilder2D::rowMeta(scene2D, layers, child);
                    QVariantMap c;
                    c.insert(QStringLiteral("id"), QString::number(static_cast<qlonglong>(child.id)));
                    c.insert(QStringLiteral("name"), displayNameForRow(cm));
                    c.insert(QStringLiteral("type"), cm.typeName);
                    c.insert(QStringLiteral("layer"), cm.layerName);
                    c.insert(QStringLiteral("visible"), cm.visible);
                    c.insert(QStringLiteral("locked"), cm.locked);
                    c.insert(QStringLiteral("selected"), selected.contains(QString::number(static_cast<qlonglong>(child.id))));
                    c.insert(QStringLiteral("isGroup"), child.isGroup);
                    c.insert(QStringLiteral("depth"), 1);
                    out.push_back(c);
                }
            }
        }
        return out;
    }

    QVariantList CadSceneBindingPort::propertyItems(bool threeD) const
    {
        QVariantList out;
        if (!m_root || !m_root->isBuilt())
            return out;

        if (threeD)
        {
#if BUILD_UI3D
            auto ids = selectedIds3D();
            if (ids.empty())
                return out;
            SceneEditService3D* edit = m_root ? /* no direct getter in header we saw? */ nullptr : nullptr;
            // Composition root does not expose sceneEditService3D(); use adapter/service path not available here.
            // Use session with edit service when available through viewport3D services in future; for now read-only model.
            Q_UNUSED(edit);
            EntityPropertyEditSession3D session(m_scene3D, ids, nullptr);
            const PropertyModel model = session.buildModel();
            for (const auto& item : model.items)
                out.push_back(propertyToMap(item));
#endif
            return out;
        }

        auto ids = selectedIds2D();
        if (ids.empty())
            return out;
        SceneEditService* edit = nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
                edit = ctx->sceneEdit2D.get();
        }
        if (!edit && m_root && m_root->isBuilt())
            edit = m_root->sceneEditService();
        EntityPropertyEditSession2D session(edit, ids);
        const PropertyModel model = session.buildModel();
        for (const auto& item : model.items)
            out.push_back(propertyToMap(item));
        return out;
    }

    QString CadSceneBindingPort::selectionSummary(bool threeD) const
    {
        const size_t n = threeD ? selectedIds3D().size() : selectedIds2D().size();
        if (n == 0)
            return QString();
        return QStringLiteral("%1 selected").arg(static_cast<qulonglong>(n));
    }

    void CadSceneBindingPort::select(const QString& id, bool additive, bool threeD)
    {
        if (!m_root || !m_root->isBuilt())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            if (!m_scene3D)
                return;
            auto ids = parseIds(id);
            if (ids.empty())
                return;
            if (!additive)
                m_scene3D->clearSelection();
            for (Eg::EntityId eid : ids)
            {
                if (auto* mesh = m_scene3D->findMeshById(eid))
                    m_scene3D->selectionManager().select(mesh);
            }
#endif
            return;
        }

        ISelectionService* sel = nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
                sel = ctx->selectionService2D.get();
        }
        if (!sel && m_root && m_root->isBuilt())
            sel = m_root->selectionService();
        if (!sel)
            return;
        if (!additive)
            sel->clear();
        const QByteArray utf8 = id.toUtf8();
        const char* c = utf8.constData();
        sel->select(c);
    }

    void CadSceneBindingPort::setVisible(const QString& id, bool visible, bool threeD)
    {
        auto ids = parseIds(id);
        if (ids.empty() || !m_root || !m_root->isBuilt())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            if (!m_scene3D)
                return;
            for (Eg::EntityId eid : ids)
            {
                if (auto* mesh = m_scene3D->findMeshById(eid))
                    mesh->setVisible(visible);
            }
#endif
            return;
        }
        SceneEditService* edit = nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
                edit = ctx->sceneEdit2D.get();
        }
        if (!edit && m_root && m_root->isBuilt())
            edit = m_root->sceneEditService();
        if (edit)
            edit->setEntitiesVisible(ids, visible);
    }

    void CadSceneBindingPort::setLocked(const QString& id, bool locked, bool threeD)
    {
        auto ids = parseIds(id);
        if (ids.empty() || !m_root || !m_root->isBuilt())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            if (!m_scene3D)
                return;
            for (Eg::EntityId eid : ids)
            {
                if (auto* mesh = m_scene3D->findMeshById(eid))
                    mesh->setLocked(locked);
            }
#endif
            return;
        }
        SceneEditService* edit = nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
                edit = ctx->sceneEdit2D.get();
        }
        if (!edit && m_root && m_root->isBuilt())
            edit = m_root->sceneEditService();
        if (edit)
            edit->setEntitiesLocked(ids, locked);
    }

    void CadSceneBindingPort::rename(const QString& id, const QString& name, bool threeD)
    {
        auto ids = parseIds(id);
        if (ids.empty() || !m_root || !m_root->isBuilt())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            if (!m_scene3D)
                return;
            for (Eg::EntityId eid : ids)
            {
                if (auto* mesh = m_scene3D->findMeshById(eid))
                {
                    mesh->setName(name.toUtf8().constData());
                }
            }
#endif
            return;
        }
        SceneEditService* edit = nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
                edit = ctx->sceneEdit2D.get();
        }
        if (!edit && m_root && m_root->isBuilt())
            edit = m_root->sceneEditService();
        if (!edit)
            return;
        for (Eg::EntityId eid : ids)
            edit->renameEntity(eid, name.toStdString());
    }

    bool CadSceneBindingPort::setProperty(const QString& name, const QVariant& value, bool threeD)
    {
        if (!m_root || !m_root->isBuilt())
            return false;

        PropertyItem item;
        item.name = name;
        item.editable = true;
        if (name == QStringLiteral("Name") || name == QStringLiteral("Text") || name == QStringLiteral("Layer"))
            item.editType = PropertyEditType::Text;
        else if (name == QStringLiteral("Visible") || name == QStringLiteral("Locked"))
            item.editType = PropertyEditType::CheckBox;
        else
            item.editType = PropertyEditType::Number;

        if (threeD)
        {
#if BUILD_UI3D
            auto ids = selectedIds3D();
            if (ids.empty() || !m_scene3D)
                return false;
            EntityPropertyEditSession3D session(m_scene3D, ids, m_sceneEdit3D);
            return session.editValue(item, value);
#else
            return false;
#endif
        }

        auto ids = selectedIds2D();
        if (ids.empty())
            return false;
        SceneEditService* edit = nullptr;
        if (m_store)
        {
            if (auto* ctx = m_store->find(m_activeDocumentId))
                edit = ctx->sceneEdit2D.get();
        }
        if (!edit && m_root && m_root->isBuilt())
            edit = m_root->sceneEditService();
        EntityPropertyEditSession2D session(edit, ids);
        return session.editValue(item, value);
    }

    void CadSceneBindingPort::refresh()
    {
        notifyChanged();
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
