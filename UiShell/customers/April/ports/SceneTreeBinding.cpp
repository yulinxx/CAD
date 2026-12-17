#include "SceneTreeBinding.h"

#include "CompositionRootAdapter.h"
#include "SceneTreeDataSource.h"

#include "UiShell/Assembly/IRegionContainer.h"
#include "UiShell/Assembly/IShellRuntime.h"

#include "UiCad/Ports/CompositionPorts.h"
#include "UiCad/Services.h"

#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "UiCad/Kit/SceneTree.h"
#include "panels/SceneTreePanel.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#endif

#include <QTimer>

#include <vector>

namespace Apr
{
    SceneTreeBinding::SceneTreeBinding(QObject* parent)
        : QObject(parent)
    {
    }

    SceneTreeBinding::~SceneTreeBinding()
    {
        detach();
    }

    void SceneTreeBinding::attach(CadUi::Services* services,
                                  CompositionRootAdapter* adapter,
                                  AA::IShellRuntime* runtime)
    {
        if (!runtime)
            return;

        std::unique_ptr<SceneTreeDataSource> source2D;
        std::unique_ptr<SceneTreeDataSource> source3D;
        Eg::SceneManager* scene = nullptr;
        LayerManager* layers = nullptr;
        CadUi::CompositionPorts* ports =
            services ? dynamic_cast<CadUi::CompositionPorts*>(services) : nullptr;

        // 2D 数据源缺席不应阻止 attach：3D-only 工作台仍需要场景树。
        if (ports)
        {
            SceneEditService* editService = ports->sceneEditService2D();
            scene = editService ? editService->sceneManager() : nullptr;
            if (scene)
            {
                layers = ports->layerManager();
                source2D = makeSceneTreeDataSource2D(*services);
            }
        }

#if BUILD_UI3D
        if (adapter)
        {
            if (Eg::SceneManager3D* scene3D = adapter->sceneManager3D())
                source3D = makeSceneTreeDataSource3D(scene3D, adapter->sceneMonitor3D());
        }
#endif

        attach(std::move(source2D), std::move(source3D), runtime);

        m_ports = ports;
        m_adapter = adapter;
        m_scene = scene;
        m_layers = layers;
    }

    void SceneTreeBinding::attach(std::unique_ptr<SceneTreeDataSource> source2D,
                                  std::unique_ptr<SceneTreeDataSource> source3D,
                                  AA::IShellRuntime* runtime)
    {
        detach();
        if (!runtime)
            return;

        m_source2D = std::move(source2D);
        m_source3D = std::move(source3D);

        // 订阅只发生在 attach：切换 2D/3D 只改刷新路径，不重复注册观察者。
        if (m_source2D)
        {
            m_source2D->setChangeHandler([this]() { scheduleRefresh(); });
            m_source2D->subscribe();
        }
        if (m_source3D)
        {
            m_source3D->setChangeHandler([this]() { scheduleRefresh(); });
            m_source3D->subscribe();
        }

        if (!m_source2D && !m_source3D)
            return;

        m_refreshTimer = new QTimer(this);
        m_refreshTimer->setSingleShot(true);
        m_refreshTimer->setInterval(16);
        connect(m_refreshTimer, &QTimer::timeout, this, &SceneTreeBinding::applyIncremental);

        // bindRuntime() runs before the profile mounts panels. Defer the lookup
        // until AppBootstrap has loaded ui.json and attached the shell.
        QMetaObject::invokeMethod(this, [this, runtime]() {
            attachPanel(runtime);
        }, Qt::QueuedConnection);
    }

    void SceneTreeBinding::detach()
    {
        if (m_source2D)
        {
            m_source2D->setChangeHandler({});
            m_source2D->unsubscribe();
        }
        if (m_source3D)
        {
            m_source3D->setChangeHandler({});
            m_source3D->unsubscribe();
        }
        m_source2D.reset();
        m_source3D.reset();

        if (m_refreshTimer)
        {
            m_refreshTimer->stop();
            delete m_refreshTimer;
            m_refreshTimer = nullptr;
        }

        m_panel.clear();
        m_ports = nullptr;
        m_adapter = nullptr;
        m_scene = nullptr;
        m_layers = nullptr;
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
        if (!runtime || (!m_source2D && !m_source3D))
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

                if (!m_ports || !m_scene)
                    return;
                bool ok = false;
                const qlonglong value = id.toLongLong(&ok);
                if (!ok)
                    return;
                SceneEditService* edit = m_ports->sceneEditService2D();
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
            refresh3D();
        else
            refresh();
    }

    void SceneTreeBinding::setThreeD(bool is3D)
    {
        if (m_threeD == is3D)
        {
            if (m_panel)
            {
                if (is3D)
                    refresh3D();
                else
                    refresh();
            }
            return;
        }

        m_threeD = is3D;
        if (!m_panel)
            return;

        if (is3D)
            refresh3D();
        else
            refresh();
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
        if (!m_panel || !m_source2D || !m_source2D->isValid())
            return;

        m_source2D->refresh(*m_panel);
    }

    void SceneTreeBinding::refresh3D()
    {
        if (!m_panel)
            return;

        if (m_source3D && m_source3D->isValid())
        {
            m_source3D->refresh(*m_panel);
            return;
        }

        // 3D 场景/监视器可以随视口销毁；树保留为空模型即可，不能因此崩溃。
        m_panel->setMode3D(SceneTreeModel3D{});
    }

    void SceneTreeBinding::applyIncremental()
    {
        // 3D 场景变更先整树重建；3D 场景规模远小于 2D，暂不需要增量。
        if (m_threeD)
        {
            refresh3D();
            return;
        }

        if (!m_panel || !m_source2D)
            return;

        if (!m_source2D->applyIncremental(*m_panel))
            refresh();
    }
}  // namespace Apr
