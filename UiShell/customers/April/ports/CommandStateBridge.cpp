#include "CommandStateBridge.h"

#include "ports/ISelectionServices.h"

#include "Engine2D/Core/SceneManager.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Service/SceneMonitor.h"

#if BUILD_UI3D
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#endif

#include <utility>

namespace Apr
{
    namespace
    {
        // 一次操作成功常在同一轮事件循环里连发 undoStateChanged + operationCompleted
        // + sceneChanged。全部收敛到一个 0ms 单发定时器，避免重复遍历整份命令表。
        constexpr int kRefreshCoalesceMs = 0;
    }  // namespace

    CommandStateBridge::CommandStateBridge(QObject* parent)
        : QObject(parent)
    {
        m_refreshTimer.setSingleShot(true);
        m_refreshTimer.setInterval(kRefreshCoalesceMs);
        connect(&m_refreshTimer, &QTimer::timeout, this, &CommandStateBridge::refreshNow);
    }

    CommandStateBridge::~CommandStateBridge()
    {
        detach();
    }

    void CommandStateBridge::attach(std::function<void()> refresh, const CommandStateSources& sources)
    {
        detach();
        m_refresh = std::move(refresh);
        if (!m_refresh)
            return;

        // ---- 2D：撤销栈 + 操作完成 + 场景/选择变更 ----
        if (sources.bus2D)
        {
            m_connections.append(connect(sources.bus2D, &OperationBus::undoStateChanged,
                this, &CommandStateBridge::requestRefresh));
            m_connections.append(connect(sources.bus2D, &OperationBus::operationCompleted,
                this, [this](OperationId, bool success, const QString&) {
                    if (success)
                        requestRefresh();
                }));
        }

        if (sources.layerBridge)
        {
            m_connections.append(connect(sources.layerBridge, &QtLayerManagerBridge::sigLayerChanged,
                this, [this](int) { requestRefresh(); }));
            m_connections.append(connect(sources.layerBridge, &QtLayerManagerBridge::sigLayerVisibilityChanged,
                this, [this](int, bool) { requestRefresh(); }));
            m_connections.append(connect(sources.layerBridge, &QtLayerManagerBridge::sigLayerRemoved,
                this, [this](int) { requestRefresh(); }));
        }

        if (sources.scene2D)
        {
            m_sceneMonitor2D = std::make_unique<SceneMonitor>();
            m_sceneMonitor2D->watch(sources.scene2D);
            m_connections.append(connect(m_sceneMonitor2D.get(), &SceneMonitor::sceneChanged,
                this, &CommandStateBridge::requestRefresh));
            m_connections.append(connect(m_sceneMonitor2D.get(), &SceneMonitor::selectionChanged,
                this, &CommandStateBridge::requestRefresh));
        }

        // 选择集统一通知：2D 场景选择与 3D 视口选择都会走到这里。
        if (sources.selection)
            m_selectionSubscription = sources.selection->subscribeSelectionChanged(
                [this]() { requestRefresh(); });

        // ---- 3D：撤销栈 + 操作完成 + 场景变更 ----
#if BUILD_UI3D
        if (sources.bus3D)
        {
            m_connections.append(connect(sources.bus3D, &OperationBus3D::undoStateChanged,
                this, &CommandStateBridge::requestRefresh));
            m_connections.append(connect(sources.bus3D, &OperationBus3D::operationCompleted,
                this, [this](OperationId3D, bool success, const QString&) {
                    if (success)
                        requestRefresh();
                }));
        }
        if (sources.monitor3D)
        {
            m_connections.append(connect(sources.monitor3D, &SceneMonitor3D::sceneChanged,
                this, &CommandStateBridge::requestRefresh));
        }
#else
        Q_UNUSED(sources.bus3D);
        Q_UNUSED(sources.monitor3D);
#endif

        // 回绑时先同步一次，避免打开界面后按钮停留在默认禁用态。
        refreshNow();
    }

    void CommandStateBridge::detach()
    {
        m_refreshTimer.stop();
        for (const QMetaObject::Connection& connection : m_connections)
            disconnect(connection);
        m_connections.clear();

        m_selectionSubscription.reset();
        m_sceneMonitor2D.reset();
        m_refresh = nullptr;
    }

    void CommandStateBridge::requestRefresh()
    {
        if (!m_refresh)
            return;
        if (!m_refreshTimer.isActive())
            m_refreshTimer.start();
    }

    void CommandStateBridge::refreshNow()
    {
        if (m_refresh)
            m_refresh();
    }
}  // namespace Apr
