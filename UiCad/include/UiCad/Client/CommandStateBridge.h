#pragma once

#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>

#include "UiCad/Document.h"
#include "UiCad/Edit.h"
#include "UiCad/Layers.h"
#include "UiCad/Selection.h"

namespace CadUi
{
class Services;

// 把 2D/3D 的编辑状态变化（撤销栈、操作完成、场景/选择/图层变更）
// 汇总成一次命令状态刷新，驱动菜单、顶部工具栏、右键菜单和面板按钮的启用态。
// 事件源全部经 Services 域接口的 RAII 订阅取得，不接触 OperationBus / 场景监视器。
class CommandStateBridge final : public QObject
{
    Q_OBJECT

public:
    explicit CommandStateBridge(QObject* parent = nullptr);
    ~CommandStateBridge() override;

    // refresh 通常绑定到 IShellRuntime::refreshCommands()。
    // 重复 attach 会先断开旧订阅，可安全用于运行时回绑。
    void attach(std::function<void()> refresh, Services& services);
    void detach();

private:
    void requestRefresh();
    void refreshNow();

    std::function<void()> m_refresh;
    QTimer m_refreshTimer;
    std::unique_ptr<IEditHistorySubscription> m_historySub;
    std::unique_ptr<ILayerSubscription> m_layerSub;
    std::unique_ptr<IDocumentSubscription> m_documentSub;
    std::unique_ptr<ISelectionSubscription> m_selectionSub;
};
} // namespace CadUi
