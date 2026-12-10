#pragma once

#include <QList>
#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>

#include "UiShell/Export.h"

class OperationBus;
class OperationBus3D;
class QtLayerManagerBridge;
class SceneMonitor;
class SceneMonitor3D;

namespace Eg
{
    class SceneManager;
}

namespace Apr
{
    class ISelectionServices;
    class ISelectionSubscription;

    // 命令状态需要订阅的编辑侧事件源。全部允许为空：缺失的源不接线。
    struct CommandStateSources
    {
        OperationBus* bus2D = nullptr;              // 撤销栈 + 操作完成
        QtLayerManagerBridge* layerBridge = nullptr;  // 图层锁定/显隐/删除
        Eg::SceneManager* scene2D = nullptr;         // 场景/选择变更
        ISelectionServices* selection = nullptr;     // 2D/3D 统一选择通知
        OperationBus3D* bus3D = nullptr;             // 3D 撤销栈 + 操作完成
        SceneMonitor3D* monitor3D = nullptr;         // 3D 场景变更
    };

    // 把 2D/3D 的编辑状态变化（撤销栈、操作完成、场景/选择/图层变更）
    // 汇总成一次命令状态刷新，驱动菜单、顶部工具栏、右键菜单和面板按钮的启用态。
    //
    // 旧 WorkbenchWindow 由 UiStateBridge2D/3D 承担这件事；UiShell 迁移后
    // 命令动作归 ShellRuntime 所有，但 2D/3D 总线仍由客户层持有，因此桥接放在客户侧。
    class UI_CUSTOMER_API CommandStateBridge final : public QObject
    {
        Q_OBJECT

    public:
        explicit CommandStateBridge(QObject* parent = nullptr);
        ~CommandStateBridge() override;

        // refresh 通常绑定到 IShellRuntime::refreshCommands()。
        // 重复 attach 会先断开旧连线，可安全用于运行时回绑。
        void attach(std::function<void()> refresh, const CommandStateSources& sources);
        void detach();

    private:
        void requestRefresh();
        void refreshNow();

        std::function<void()> m_refresh;
        QTimer m_refreshTimer;
        QList<QMetaObject::Connection> m_connections;
        std::unique_ptr<SceneMonitor> m_sceneMonitor2D;
        std::unique_ptr<ISelectionSubscription> m_selectionSubscription;
    };
}  // namespace Apr
