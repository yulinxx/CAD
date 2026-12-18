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

#include "UiCad/Ports/CompositionPorts.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/Ports/EntityId.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UiCad/Kit/Properties.h"
#include "UiCad/Kit/SceneTree.h"
#include "UiCad/src/UI/Documents/SceneTreeBuilder2D.h"
#include "UiCad/src/UI/Documents/SceneTreeBuilder3D.h"
#include "UiCad/src/UI/Services/SelectionService.h"
#include "UiCad/Selection.h"
#include "UI2D/Service/EntityPropertyEditSession2D.h"
#include "UI2D/Service/EntityPropertyModel2D.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UiCad/ports/Viewport3DServices.h"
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

        std::vector<CadUi::EntityId> parseIds(const QString& id)
        {
            std::vector<CadUi::EntityId> out;
            bool ok = false;
            const qlonglong v = id.toLongLong(&ok);
            if (ok)
                out.push_back(static_cast<CadUi::EntityId>(v));
            return out;
        }

        void collectSelectedId2D(const char* id, void* context)
        {
            auto* ids = static_cast<std::vector<CadUi::EntityId>*>(context);
            if (!id)
                return;
            auto parsed = CadUi::parseEntityId(std::string(id));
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
        m_onChanged = {};
        if (m_store)
            m_store->contextReleasing = {};
        unhook2D();
        unhook3D();
    }

    void CadSceneBindingPort::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
        refreshActiveContext();
    }

    bool CadSceneBindingPort::isConnected() const
    {
        // NullServices 也满足 Services 接口：只有真实装配的聚合才提供组合根出口。
        return m_services != nullptr && dynamic_cast<CadUi::CompositionPorts*>(m_services) != nullptr;
    }

    void CadSceneBindingPort::refreshActiveContext()
    {
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        const bool threeD = m_store && m_store->activeIsThreeD();
        Eg::SceneManager* nextScene2D = (!threeD && ctx) ? ctx->scene2D.get() : nullptr;
        if (m_scene2D != nextScene2D)
        {
            unhook2D();
            m_scene2D = nextScene2D;
            hook2D();
        }
#if BUILD_UI3D
        Eg::SceneManager3D* nextScene3D = (threeD && ctx) ? ctx->scene3D.get() : nullptr;
        if (m_scene3D != nextScene3D)
        {
            unhook3D();
            m_scene3D = nextScene3D;
            hook3D();
        }
#endif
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
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        SceneMonitor3D* monitor = ctx && ctx->services3D ? ctx->services3D->sceneMonitor() : nullptr;
        if (!monitor)
            return;
        // 只订阅本文档 Viewport3DServices 已有的监视器，不抢占 SceneManager3D 的单槽回调。
        m_scene3DConnection = connect(monitor, &SceneMonitor3D::sceneChanged, this, [this]() { notifyChanged(); });
#endif
    }

    void CadSceneBindingPort::unhook3D()
    {
#if BUILD_UI3D
        QObject::disconnect(m_scene3DConnection);
        m_scene3DConnection = {};
#endif
    }

    std::vector<CadUi::EntityId> CadSceneBindingPort::selectedIds2D() const
    {
        std::vector<CadUi::EntityId> ids;
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        if (!ctx || !ctx->selectionService2D)
            return ids;
        ctx->selectionService2D->visitSelectedIds(&collectSelectedId2D, &ids);
        return ids;
    }

    std::vector<CadUi::EntityId> CadSceneBindingPort::selectedIds3D() const
    {
        std::vector<CadUi::EntityId> ids;
#if BUILD_UI3D
        if (!m_scene3D)
            return ids;
        m_scene3D->forEachSelectedEntityId([](CadUi::EntityId id, void* ctx) {
            static_cast<std::vector<CadUi::EntityId>*>(ctx)->push_back(id);
            return true;
        }, &ids);
#else
        Q_UNUSED(m_scene3D);
#endif
        return ids;
    }

    QVariantList CadSceneBindingPort::sceneItems() const
    {
        QVariantList out;
        const bool threeD = m_store && m_store->activeIsThreeD();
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

        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        Eg::SceneManager* scene2D = ctx ? ctx->scene2D.get() : nullptr;
        LayerManager* layers = ctx ? ctx->layerManager2D.get() : nullptr;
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

    QVariantList CadSceneBindingPort::propertyItems() const
    {
        QVariantList out;
        const bool threeD = m_store && m_store->activeIsThreeD();
        if (threeD)
        {
#if BUILD_UI3D
            auto ids = selectedIds3D();
            if (ids.empty())
                return out;
            // 属性读写使用活动文档自己的 3D 编辑/撤销服务。
            DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
            SceneEditService3D* edit3D = ctx && ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
            EntityPropertyEditSession3D session(m_scene3D, ids, edit3D);
            const PropertyModel model = session.buildModel();
            for (const auto& item : model.items)
            {
                QVariantMap row = propertyToMap(item);
                row.insert(QStringLiteral("typeName"), model.typeName);
                out.push_back(row);
            }
#endif
            return out;
        }

        auto ids = selectedIds2D();
        if (ids.empty())
            return out;
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        SceneEditService* edit = ctx ? ctx->sceneEdit2D.get() : nullptr;
        if (!edit)
            return out;
        EntityPropertyEditSession2D session(edit, ids);
        const PropertyModel model = session.buildModel();
        for (const auto& item : model.items)
        {
            QVariantMap row = propertyToMap(item);
            row.insert(QStringLiteral("typeName"), model.typeName);
            out.push_back(row);
        }
        return out;
    }

    int CadSceneBindingPort::selectedCount() const
    {
        const bool threeD = m_store && m_store->activeIsThreeD();
        return threeD ? static_cast<int>(selectedIds3D().size())
                      : static_cast<int>(selectedIds2D().size());
    }

    QString CadSceneBindingPort::selectionSummary() const
    {
        const int n = selectedCount();
        if (n == 0)
            return QString();
        return QStringLiteral("%1 selected").arg(n);
    }

    void CadSceneBindingPort::select(const QString& id, bool additive)
    {
        const bool threeD = m_store && m_store->activeIsThreeD();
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
            for (CadUi::EntityId eid : ids)
            {
                if (auto* mesh = m_scene3D->findMeshById(eid))
                    m_scene3D->selectionManager().select(mesh);
            }
#endif
            return;
        }

        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        ISelectionService* sel = ctx ? ctx->selectionService2D.get() : nullptr;
        if (!sel)
            return;
        if (!additive)
            sel->clear();
        const QByteArray utf8 = id.toUtf8();
        const char* c = utf8.constData();
        sel->select(c);
    }

    void CadSceneBindingPort::setVisible(const QString& id, bool visible)
    {
        auto ids = parseIds(id);
        const bool threeD = m_store && m_store->activeIsThreeD();
        if (ids.empty())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
            SceneEditService3D* edit3D = ctx && ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
            if (!edit3D)
                return;
            edit3D->setEntitiesVisible(ids, visible);
#endif
            return;
        }
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        SceneEditService* edit = ctx ? ctx->sceneEdit2D.get() : nullptr;
        if (edit)
            edit->setEntitiesVisible(ids, visible);
    }

    void CadSceneBindingPort::setLocked(const QString& id, bool locked)
    {
        auto ids = parseIds(id);
        const bool threeD = m_store && m_store->activeIsThreeD();
        if (ids.empty())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
            SceneEditService3D* edit3D = ctx && ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
            if (!edit3D)
                return;
            edit3D->setEntitiesLocked(ids, locked);
#endif
            return;
        }
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        SceneEditService* edit = ctx ? ctx->sceneEdit2D.get() : nullptr;
        if (edit)
            edit->setEntitiesLocked(ids, locked);
    }

    void CadSceneBindingPort::rename(const QString& id, const QString& name)
    {
        auto ids = parseIds(id);
        const bool threeD = m_store && m_store->activeIsThreeD();
        if (ids.empty())
            return;
        if (threeD)
        {
#if BUILD_UI3D
            DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
            SceneEditService3D* edit3D = ctx && ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
            if (!edit3D)
                return;
            const std::string utf8Name = name.toStdString();
            for (CadUi::EntityId eid : ids)
                edit3D->renameEntity(eid, utf8Name);
#endif
            return;
        }
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        SceneEditService* edit = ctx ? ctx->sceneEdit2D.get() : nullptr;
        if (!edit)
            return;
        for (CadUi::EntityId eid : ids)
            edit->renameEntity(eid, name.toStdString());
    }

    bool CadSceneBindingPort::setProperty(const QString& name, const QVariant& value)
    {
        const bool threeD = m_store && m_store->activeIsThreeD();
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
            DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
            SceneEditService3D* edit3D = ctx && ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
            EntityPropertyEditSession3D session(m_scene3D, ids, edit3D);
            return session.editValue(item, value);
#else
            return false;
#endif
        }

        auto ids = selectedIds2D();
        if (ids.empty())
            return false;
        DocumentSceneContext* ctx = m_store ? m_store->activeContext() : nullptr;
        SceneEditService* edit = ctx ? ctx->sceneEdit2D.get() : nullptr;
        if (!edit)
            return false;
        EntityPropertyEditSession2D session(edit, ids);
        return session.editValue(item, value);
    }

    void CadSceneBindingPort::refresh()
    {
        notifyChanged();
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
