#include "UiCad/Client/CommandStateBridge.h"

#include "UiCad/Services.h"

#include <utility>

namespace CadUi
{
namespace
{
// 一次操作成功常在同一轮事件循环里连发撤销栈 + 操作完成 + 场景变更。
// 全部收敛到一个 0ms 单发定时器，避免重复遍历整份命令表。
constexpr int kRefreshCoalesceMs = 0;
} // namespace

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

void CommandStateBridge::attach(std::function<void()> refresh, Services& services)
{
    detach();
    m_refresh = std::move(refresh);
    if (!m_refresh)
        return;

    const auto cb = [this]() { requestRefresh(); };
    m_historySub = services.history().subscribeChanged(cb);
    m_layerSub = services.layers().subscribeChanged(cb);
    m_documentSub = services.documents().subscribeSceneChanged(cb);
    m_selectionSub = services.selectionEvents().subscribeSelectionChanged(cb);

    // 回绑时先同步一次，避免打开界面后按钮停留在默认禁用态。
    refreshNow();
}

void CommandStateBridge::detach()
{
    m_refreshTimer.stop();
    m_historySub.reset();
    m_layerSub.reset();
    m_documentSub.reset();
    m_selectionSub.reset();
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
} // namespace CadUi
