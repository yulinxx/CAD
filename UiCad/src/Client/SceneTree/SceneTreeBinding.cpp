#include "UiCad/Client/SceneTreeBinding.h"

#include "UiCad/Client/SceneTreeDataSource.h"

#include "UiShell/Assembly/IRegionContainer.h"
#include "UiShell/Assembly/IShellRuntime.h"

#include "UiCad/Kit/SceneTreePanel.h"
#include "UiCad/Ports/EntityId.h"
#include "UiCad/Services.h"

#include <QTimer>

#include <string>

namespace CadUi
{
SceneTreeBinding::SceneTreeBinding(QObject* parent)
    : QObject(parent)
{
}

SceneTreeBinding::~SceneTreeBinding()
{
    detach();
}

void SceneTreeBinding::attach(Services& services, AA::IShellRuntime* runtime)
{
    detach();
    if (!runtime)
        return;

    if (services.sceneTree2D().isAvailable())
        m_source2D = makeSceneTreeDataSource2D(services);
    if (services.sceneTree3D().isAvailable())
        m_source3D = makeSceneTreeDataSource3D(services);
    if (!m_source2D && !m_source3D)
        return;

    m_alive = std::make_shared<bool>(true);
    m_services = &services;
    const auto onChange = [this]() { scheduleRefresh(); };
    if (m_source2D)
        m_events2D = services.sceneTreeEvents2D().subscribeChanged(onChange);
    if (m_source3D)
        m_events3D = services.sceneTreeEvents3D().subscribeChanged(onChange);

    startRefreshTimer(runtime);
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
    if (!m_source2D && !m_source3D)
        return;

    m_alive = std::make_shared<bool>(true);
    startRefreshTimer(runtime);
}

void SceneTreeBinding::startRefreshTimer(AA::IShellRuntime* runtime)
{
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
    // 先让模型里的懒加载回调失效，再释放数据源；面板可能比绑定活得更久。
    if (m_alive)
        *m_alive = false;
    m_alive.reset();

    // 先释放订阅句柄再释放数据源（句柄回调捕获 this，回调里只碰刷新定时器）。
    m_events2D.reset();
    m_events3D.reset();
    m_source2D.reset();
    m_source3D.reset();

    if (m_refreshTimer)
    {
        m_refreshTimer->stop();
        delete m_refreshTimer;
        m_refreshTimer = nullptr;
    }

    m_panel.clear();
    m_services = nullptr;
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

    // Vis 列勾选：面板只上报意图，显隐落到 UiCad 场景树能力（可撤销），
    // 群组展开由 UiCad 实现内部完成。
    connect(panel, &SceneTreePanel::visibilityToggled, this,
        [this](const QString& id, bool visible) {
            if (!m_services)
                return;
            const auto entityId = parseEntityId(id.toStdString());
            if (!entityId)
                return;
            if (m_threeD)
                m_services->sceneTree3D().setVisible(*entityId, visible);
            else
                m_services->sceneTree2D().setVisible(*entityId, visible);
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

    // 面板/模型可能比本绑定活得久：懒加载回调通过共享存活标记防护。
    const std::shared_ptr<bool> alive = m_alive ? m_alive : std::make_shared<bool>(false);
    m_source2D->refreshGuarded(*m_panel, [alive]() { return *alive; });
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
    // 3D 场景优先走修订日志增量；失败（cursor 过旧/结构不一致）整树重建。
    if (m_threeD)
    {
        if (!m_source3D || !m_source3D->applyIncremental(*m_panel))
            refresh3D();
        return;
    }

    if (!m_panel || !m_source2D)
        return;

    if (!m_source2D->applyIncremental(*m_panel))
        refresh();
}
} // namespace CadUi
