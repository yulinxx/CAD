#include "SceneTreeDataSource.h"

#include "UiCad/Ports/CompositionPorts.h"
#include "UiCad/Services.h"

#include "UiCad/Document.h"
#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "UiCad/Kit/SceneTree.h"
#include "../../../../UiCad/src/UI/Documents/SceneTreeBuilder2D.h"
#include "../../../../UiCad/src/UI/Documents/SceneTreeBuilder3D.h"
#include "panels/SceneTreePanel.h"

#if BUILD_UI3D
#include "UI3D/Service/SceneMonitor3D.h"
#endif

#include <QMetaObject>
#include <QPointer>
#include <QVector>

#include <cstddef>
#include <cstdint>

namespace Apr
{
    namespace
    {
        // 2D 数据源：拓扑 + 行元数据 + 群组懒加载，增量只处理纯新增。
        class Source2D final : public SceneTreeDataSource
        {
        public:
            Source2D(Eg::SceneManager* scene, LayerManager* layers, CadUi::IDocumentChangeStream* changes)
                : m_scene(scene)
                , m_layers(layers)
                , m_changes(changes)
            {
                syncRevisions();
            }

            ~Source2D() override
            {
                unsubscribe();
                *m_alive = false;
            }

            bool isValid() const override
            {
                return m_scene != nullptr;
            }

            void subscribe() override
            {
                if (!m_scene || m_observer)
                    return;
                m_observer = std::make_unique<Observer>(*this);
                m_scene->addObserver(m_observer.get());
            }

            void unsubscribe() override
            {
                if (m_scene && m_observer)
                    m_scene->removeObserver(m_observer.get());
                m_observer.reset();
            }

            void refresh(SceneTreePanel& panel) override
            {
                if (!m_scene)
                    return;

                Eg::SceneManager* scene = m_scene;
                LayerManager* layers = m_layers;
                // 面板可能比数据源活得更久：回调里先确认数据源仍在，
                // 避免解绑/销毁后仍解引用已销毁的场景。
                const auto alive = m_alive;
                panel.setMode2D(SceneTreeBuilder2D::buildTopology(scene),
                    [alive, scene, layers](qint64 id, bool isGroup) {
                        if (!*alive)
                            return SceneTreeRowMeta2D{};
                        return SceneTreeBuilder2D::rowMeta(
                            scene, layers, SceneTreeRow2D{ id, isGroup });
                    },
                    [alive, scene](qint64 groupId) {
                        if (!*alive)
                            return QVector<SceneTreeRow2D>{};
                        return SceneTreeBuilder2D::groupMembers(scene, groupId);
                    });

                syncRevisions();
            }

            bool applyIncremental(SceneTreePanel& panel) override
            {
                if (!m_scene)
                    return true;

                Eg::SceneManager* scene = m_scene;
                if (scene->groupManager().topologyRevision() != m_topologyRevision)
                    return false;

                CadUi::DocumentChangeSet changes;
                if (!m_changes || !m_changes->readChanges(m_cursor, changes))
                {
                    m_cursor = m_changes ? m_changes->currentRevision() : 0;
                    return false;
                }
                m_cursor = changes.toRevision;

                if (changes.changes.empty())
                {
                    return scene->getEntityCount() == m_entityCount
                        && scene->structureRevision() == m_structureRevision;
                }

                bool treeRelevant = false;
                for (const CadUi::DocumentChange& change : changes.changes)
                {
                    if (CadUi::hasDocumentChangeKind(change.kinds, CadUi::DocumentChangeKind::Added)
                        || CadUi::hasDocumentChangeKind(change.kinds, CadUi::DocumentChangeKind::Removed)
                        || CadUi::hasDocumentChangeKind(change.kinds, CadUi::DocumentChangeKind::StructureChanged)
                        || CadUi::hasDocumentChangeKind(change.kinds, CadUi::DocumentChangeKind::LayerChanged)
                        || CadUi::hasDocumentChangeKind(change.kinds, CadUi::DocumentChangeKind::VisibilityChanged)
                        || CadUi::hasDocumentChangeKind(change.kinds, CadUi::DocumentChangeKind::LockChanged))
                    {
                        treeRelevant = true;
                        break;
                    }
                }
                if (!treeRelevant)
                    return true;

                QVector<SceneTreeRow2D> added;
                added.reserve(static_cast<int>(changes.changes.size()));
                bool fullRefresh = false;
                for (const CadUi::DocumentChange& change : changes.changes)
                {
                    // Added 位会随图元记录并集累积（可见性/图层等变更后仍带着 Added），
                    // 不能只看"有 Added"就判定纯新增；必须整条记录只有 Added 才是真正的新行。
                    const bool pureAdd = change.kinds == CadUi::DocumentChangeKind::Added;
                    if (!pureAdd || !scene->findEntityById(change.entityId))
                    {
                        fullRefresh = true;
                        break;
                    }
                    added.append(SceneTreeRow2D{ static_cast<qint64>(change.entityId), false });
                }

                if (fullRefresh)
                    return false;

                if (!added.isEmpty())
                    panel.appendTopLevelRows(added);

                m_entityCount = scene->getEntityCount();
                m_structureRevision = scene->structureRevision();
                m_topologyRevision = scene->groupManager().topologyRevision();
                return true;
            }

        private:
            class Observer final : public Eg::SceneNotifier::IObserver
            {
            public:
                explicit Observer(Source2D& owner)
                    : m_owner(owner)
                {
                }

                int observerPriority() const override
                {
                    return Eg::ObserverPriority::SceneTree;
                }

                void onSceneChanged() override
                {
                    m_owner.notifyChanged();
                }

            private:
                Source2D& m_owner;
            };

            void syncRevisions()
            {
                if (!m_scene)
                    return;
                m_cursor = m_changes ? m_changes->currentRevision() : m_scene->currentRevision();
                m_entityCount = m_scene->getEntityCount();
                m_structureRevision = m_scene->structureRevision();
                m_topologyRevision = m_scene->groupManager().topologyRevision();
            }

            Eg::SceneManager* m_scene = nullptr;
            LayerManager* m_layers = nullptr;
            CadUi::IDocumentChangeStream* m_changes = nullptr;
            std::unique_ptr<Observer> m_observer;
            std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

            std::uint64_t m_cursor = 0;
            std::size_t m_entityCount = 0;
            std::uint64_t m_structureRevision = 0;
            std::uint64_t m_topologyRevision = 0;
        };

        // 3D 数据源：整树重建；监视器只订阅 Qt 信号，销毁后自动失联。
        class Source3D final : public SceneTreeDataSource
        {
        public:
            Source3D(Eg::SceneManager3D* scene, SceneMonitor3D* monitor)
                : m_scene(scene)
            {
#if BUILD_UI3D
                m_monitor = monitor;
#else
                Q_UNUSED(monitor);
#endif
            }

            ~Source3D() override
            {
                unsubscribe();
            }

            bool isValid() const override
            {
                return m_scene != nullptr;
            }

            void subscribe() override
            {
#if BUILD_UI3D
                if (m_connection)
                    return;
                auto* monitor = qobject_cast<SceneMonitor3D*>(m_monitor.data());
                if (!monitor)
                    return;
                // 以监视器为上下文：监视器销毁时连接自动断开，不会回调到已释放的数据源。
                m_connection = QObject::connect(monitor, &SceneMonitor3D::sceneChanged,
                    monitor, [this]() { notifyChanged(); });
#endif
            }

            void unsubscribe() override
            {
#if BUILD_UI3D
                if (m_connection)
                {
                    QObject::disconnect(m_connection);
                    m_connection = {};
                }
#endif
            }

            void refresh(SceneTreePanel& panel) override
            {
#if BUILD_UI3D
                panel.setMode3D(SceneTreeBuilder3D::build(m_scene));
#else
                panel.setMode3D(SceneTreeModel3D{});
#endif
            }

        private:
            Eg::SceneManager3D* m_scene = nullptr;
#if BUILD_UI3D
            QPointer<QObject> m_monitor;
            QMetaObject::Connection m_connection;
#endif
        };
    }  // namespace

    std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource2D(CadUi::Services& services)
    {
        auto* ports = dynamic_cast<CadUi::CompositionPorts*>(&services);
        if (!ports)
            return std::make_unique<Source2D>(nullptr, nullptr, nullptr);

        SceneEditService* edit = ports->sceneEditService2D();
        Eg::SceneManager* scene = edit ? edit->sceneManager() : nullptr;
        return std::make_unique<Source2D>(scene, ports->layerManager(),
                                         services.documents().changeStream());
    }

    std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource3D(Eg::SceneManager3D* scene,
                                                                  SceneMonitor3D* monitor)
    {
        return std::make_unique<Source3D>(scene, monitor);
    }
}  // namespace Apr
