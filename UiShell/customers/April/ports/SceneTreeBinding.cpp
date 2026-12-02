#include "SceneTreeBinding.h"

#include "CompositionRootAdapter.h"

#include "UiShell/Assembly/IRegionContainer.h"
#include "UiShell/Assembly/IShellRuntime.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine/Scene/SceneChangeSet.h"
#include "UI/Documents/SceneTreeBuilder2D.h"
#include "UI/Documents/SceneTreeModel2D.h"
#include "UI/Documents/SceneTreeModel3D.h"
#include "UI/Widgets/UiSceneTreePanel.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI/Documents/SceneTreeBuilder3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#endif

#include <QTimer>
#include <QVector>

#include <vector>

namespace Apr
{
    class SceneTreeBinding::Observer final : public Eg::SceneNotifier::IObserver
    {
    public:
        explicit Observer(SceneTreeBinding& owner)
            : m_owner(owner)
        {
        }

        int observerPriority() const override
        {
            return Eg::ObserverPriority::SceneTree;
        }

        void onSceneChanged() override
        {
            m_owner.scheduleRefresh();
        }

    private:
        SceneTreeBinding& m_owner;
    };

    SceneTreeBinding::SceneTreeBinding(QObject* parent)
        : QObject(parent)
    {
    }

    SceneTreeBinding::~SceneTreeBinding()
    {
        detach();
    }

    void SceneTreeBinding::attach(ApplicationCompositionRoot* root,
                                  CompositionRootAdapter* adapter,
                                  AA::IShellRuntime* runtime)
    {
        detach();
        if (!root || !runtime || !root->isBuilt())
            return;

        SceneEditService* editService = root->sceneEditService();
        Eg::SceneManager* scene = editService ? editService->sceneManager() : nullptr;
        if (!scene)
            return;

        m_root = root;
        m_adapter = adapter;
        m_scene = scene;
        m_layers = root->layerManager();
        m_cursor = scene->currentRevision();
#if BUILD_UI3D
        m_scene3D = adapter ? adapter->sceneManager3D() : nullptr;
#endif

        m_refreshTimer = new QTimer(this);
        m_refreshTimer->setSingleShot(true);
        m_refreshTimer->setInterval(16);
        connect(m_refreshTimer, &QTimer::timeout, this, &SceneTreeBinding::applyIncremental);

        m_observer = std::make_unique<Observer>(*this);
        scene->addObserver(m_observer.get());

        // bindRuntime() runs before the profile mounts panels. Defer the lookup
        // until AppBootstrap has loaded ui.json and attached the shell.
        QMetaObject::invokeMethod(this, [this, runtime]() {
            attachPanel(runtime);
        }, Qt::QueuedConnection);
    }

    void SceneTreeBinding::detach()
    {
        if (m_scene && m_observer)
            m_scene->removeObserver(m_observer.get());
        m_observer.reset();

        detach3DMonitor();

        if (m_refreshTimer)
        {
            m_refreshTimer->stop();
            delete m_refreshTimer;
            m_refreshTimer = nullptr;
        }

        m_panel.clear();
        m_root = nullptr;
        m_adapter = nullptr;
        m_scene = nullptr;
        m_scene3D = nullptr;
        m_layers = nullptr;
        m_cursor = 0;
        m_entityCount = 0;
        m_structureRevision = 0;
        m_topologyRevision = 0;
        // m_threeD 保留：视口形态由 workbench 持有，重新 attach 后继续沿用。
    }

    SceneTreePanel* SceneTreeBinding::findPanel(AA::IShellRuntime* runtime) const
    {
        static const char* ids[] = { "scene", "sceneTree", "sceneTreePanel" };
        for (const char* id : ids)
        {
            const QString panelId = QString::fromLatin1(id);
            AA::IRegionContainer* container = runtime->regionContainerForPanel(panelId);
            QWidget* widget = container ? container->panelWidget(panelId) : nullptr;
            if (auto* panel = qobject_cast<SceneTreePanel*>(widget))
                return panel;
        }
        return nullptr;
    }

    void SceneTreeBinding::attachPanel(AA::IShellRuntime* runtime)
    {
        if (!m_root || !m_scene || !runtime)
            return;

        SceneTreePanel* panel = findPanel(runtime);
        if (!panel)
            return;

        m_panel = panel;
        connect(panel, &QObject::destroyed, this, [this]() {
            m_panel.clear();
        });

        // Vis 列勾选：面板只上报意图，显隐落到场景编辑服务（可撤销），
        // 场景随后广播 VisibilityChanged，回流成行刷新与画布重绘。
        // 行 id 也可能是群组：群组的眼睛=整组成员，逐一按图元设置不可撤销且会漏隐藏成员。
        connect(panel, &SceneTreePanel::visibilityToggled, this,
            [this](const QString& id, bool visible) {
                if (m_threeD)
                {
#if BUILD_UI3D
                    if (!m_adapter)
                        return;
                    SceneEditService3D* edit = m_adapter->sceneEditService3D();
                    if (!edit)
                        return;
                    bool ok = false;
                    const qlonglong value = id.toLongLong(&ok);
                    if (!ok)
                        return;
                    edit->setEntitiesVisible({ static_cast<Eg::EntityId>(value) }, visible);
#endif
                    return;
                }

                if (!m_root || !m_scene)
                    return;
                bool ok = false;
                const qlonglong value = id.toLongLong(&ok);
                if (!ok)
                    return;
                SceneEditService* edit = m_root->sceneEditService();
                if (!edit)
                    return;

                std::vector<Eg::EntityId> targets;
                if (Eg::AprGroup* group = m_scene->groupManager().findGroup(static_cast<Eg::EntityId>(value)))
                {
                    for (Eg::AprEntity* member : group->flatten())
                    {
                        if (member)
                            targets.push_back(member->id);
                    }
                }
                else
                {
                    targets.push_back(static_cast<Eg::EntityId>(value));
                }
                if (!targets.empty())
                    edit->setEntitiesVisible(targets, visible);
            });

        if (m_threeD)
        {
            attach3DMonitor();
            refresh3D();
        }
        else
        {
            // The panel starts with no model; install the 2D model before any
            // appendTopLevelRows() call, otherwise pure-add updates are dropped.
            refresh();
        }
    }

    void SceneTreeBinding::setThreeD(bool is3D)
    {
        if (m_threeD == is3D)
        {
            if (is3D && m_panel)
            {
                attach3DMonitor();
                refresh3D();
            }
            return;
        }

        m_threeD = is3D;
        if (!m_panel)
            return;

        if (is3D)
        {
            attach3DMonitor();
            refresh3D();
        }
        else
        {
            detach3DMonitor();
            refresh();
        }
    }

    void SceneTreeBinding::attach3DMonitor()
    {
#if BUILD_UI3D
        if (!m_adapter)
            return;
        SceneMonitor3D* monitor = m_adapter->sceneMonitor3D();
        if (!monitor)
            return;
        if (m_monitor3D == monitor && m_monitor3DConnection)
            return;

        detach3DMonitor();
        m_monitor3D = monitor;
        m_monitor3DConnection = connect(
            m_monitor3D, &SceneMonitor3D::sceneChanged, this, &SceneTreeBinding::scheduleRefresh);
#endif
    }

    void SceneTreeBinding::detach3DMonitor()
    {
        if (m_monitor3DConnection)
        {
            disconnect(m_monitor3DConnection);
            m_monitor3DConnection = {};
        }
        m_monitor3D = nullptr;
    }

    void SceneTreeBinding::scheduleRefresh()
    {
        if (!m_refreshTimer)
            return;

        QMetaObject::invokeMethod(this, [this]() {
            if (m_refreshTimer)
                m_refreshTimer->start();
        }, Qt::QueuedConnection);
    }

    void SceneTreeBinding::refresh()
    {
        if (!m_panel || !m_scene)
            return;

        Eg::SceneManager* scene = m_scene;
        LayerManager* layers = m_layers;
        const SceneTreeTopology2D topology = SceneTreeBuilder2D::buildTopology(scene);
        // 面板可能比本绑定活得更久（绑定随客户模块销毁，面板归外壳窗口）。
        // 懒加载回调里用弱引用确认绑定仍在，避免解绑/销毁后回调仍解引用已销毁的场景。
        QPointer<SceneTreeBinding> alive(this);
        m_panel->setMode2D(topology,
            [alive, scene, layers](qint64 id, bool isGroup) {
                if (!alive || !scene)
                    return SceneTreeRowMeta2D{};
                return SceneTreeBuilder2D::rowMeta(
                    scene, layers, SceneTreeRow2D{ id, isGroup });
            },
            [alive, scene](qint64 groupId) {
                if (!alive || !scene)
                    return QVector<SceneTreeRow2D>{};
                return SceneTreeBuilder2D::groupMembers(scene, groupId);
            });

        m_cursor = scene->currentRevision();
        m_entityCount = scene->getEntityCount();
        m_structureRevision = scene->structureRevision();
        m_topologyRevision = scene->groupManager().topologyRevision();
    }

    void SceneTreeBinding::refresh3D()
    {
        if (!m_panel)
            return;

#if BUILD_UI3D
        Eg::SceneManager3D* scene = m_adapter ? m_adapter->sceneManager3D() : nullptr;
        if (!scene)
        {
            m_panel->setMode3D(SceneTreeModel3D{});
            return;
        }
        m_panel->setMode3D(SceneTreeBuilder3D::build(scene));
#else
        m_panel->setMode3D(SceneTreeModel3D{});
#endif
    }

    void SceneTreeBinding::applyIncremental()
    {
        // 3D 场景变更先整树重建；3D 场景规模远小于 2D，暂不需要增量。
        if (m_threeD)
        {
            refresh3D();
            return;
        }

        if (!m_panel || !m_scene || !m_root || !m_root->isBuilt())
            return;

        Eg::SceneManager* scene = m_scene;
        if (scene->groupManager().topologyRevision() != m_topologyRevision)
        {
            refresh();
            return;
        }

        Eg::SceneChangeSet changes;
        if (!scene->readChanges(m_cursor, changes))
        {
            m_cursor = scene->currentRevision();
            refresh();
            return;
        }
        m_cursor = changes.toRevision;

        if (changes.changes.empty())
        {
            if (scene->getEntityCount() != m_entityCount
                || scene->structureRevision() != m_structureRevision)
            {
                refresh();
            }
            return;
        }

        bool treeRelevant = false;
        for (const Eg::SceneChange& change : changes.changes)
        {
            if (Eg::hasSceneChangeKind(change.kinds, Eg::SceneChangeKind::Added)
                || Eg::hasSceneChangeKind(change.kinds, Eg::SceneChangeKind::Removed)
                || Eg::hasSceneChangeKind(change.kinds, Eg::SceneChangeKind::StructureChanged)
                || Eg::hasSceneChangeKind(change.kinds, Eg::SceneChangeKind::LayerChanged)
                || Eg::hasSceneChangeKind(change.kinds, Eg::SceneChangeKind::VisibilityChanged)
                || Eg::hasSceneChangeKind(change.kinds, Eg::SceneChangeKind::LockChanged))
            {
                treeRelevant = true;
                break;
            }
        }
        if (!treeRelevant)
            return;

        QVector<SceneTreeRow2D> added;
        added.reserve(static_cast<int>(changes.changes.size()));
        bool fullRefresh = false;
        for (const Eg::SceneChange& change : changes.changes)
        {
            // Added 位会随图元记录并集累积（可见性/图层等变更后仍带着 Added），
            // 不能只看"有 Added"就判定纯新增；必须整条记录只有 Added 才是真正的新行。
            const bool pureAdd = change.kinds == Eg::SceneChangeKind::Added;
            if (!pureAdd || !scene->findEntityById(change.entityId))
            {
                fullRefresh = true;
                break;
            }
            added.append(SceneTreeRow2D{ static_cast<qint64>(change.entityId), false });
        }

        if (fullRefresh)
        {
            refresh();
            return;
        }

        if (!added.isEmpty())
            m_panel->appendTopLevelRows(added);

        m_entityCount = scene->getEntityCount();
        m_structureRevision = scene->structureRevision();
        m_topologyRevision = scene->groupManager().topologyRevision();
    }
}  // namespace Apr
