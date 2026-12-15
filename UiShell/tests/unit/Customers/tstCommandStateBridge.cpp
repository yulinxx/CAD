/**
 * @file tstCommandStateBridge.cpp
 * @brief 编辑状态 → 菜单/工具栏命令启用态的桥接回归。
 *
 * 覆盖：
 *  - 绑定后立即同步一次；
 *  - 撤销栈变化、操作成功完成、选择变化、图层变化都会请求刷新；
 *  - 同一轮事件循环内的多次信号合并为一次刷新；
 *  - detach 之后不再刷新。
 */

#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QStringList>

#include <functional>
#include <memory>

#include "ports/CommandStateBridge.h"
#include "ports/ISelectionServices.h"

#include "UI2D/Edit/QtLayerManagerBridge.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"

namespace
{
    class FakeSelectionServices final : public Apr::ISelectionServices
    {
    public:
        class Subscription final : public Apr::ISelectionSubscription
        {
        public:
            explicit Subscription(FakeSelectionServices* owner) : m_owner(owner) {}
            ~Subscription() override
            {
                if (m_owner)
                    m_owner->handler = nullptr;
            }
        private:
            FakeSelectionServices* m_owner;
        };

        std::unique_ptr<Apr::ISelectionSubscription> subscribeSelectionChanged(
            std::function<void()> newHandler) override
        {
            handler = std::move(newHandler);
            return std::make_unique<Subscription>(this);
        }

        QStringList selectedEntityIds() const override { return {}; }
        void setSelectedEntityIds(const QStringList&) override {}

        void notify() const
        {
            if (handler)
                handler();
        }

        std::function<void()> handler;
    };
}  // namespace

class CommandStateBridgeTest : public QObject
{
    Q_OBJECT

private slots:
    void attachRefreshesImmediately();
    void undoStateChangeRefreshes();
    void successfulOperationRefreshesOnlyOnSuccess();
    void selectionChangeRefreshes();
    void layerChangeRefreshes();
    void burstsCoalesceIntoOneRefresh();
    void detachStopsRefreshing();
};

void CommandStateBridgeTest::attachRefreshesImmediately()
{
    OperationBus bus;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.bus2D = &bus;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);

    QCOMPARE(refreshes, 1);
}

void CommandStateBridgeTest::undoStateChangeRefreshes()
{
    OperationBus bus;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.bus2D = &bus;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);
    const int before = refreshes;

    emit bus.undoStateChanged();
    QTRY_COMPARE(refreshes, before + 1);
}

void CommandStateBridgeTest::successfulOperationRefreshesOnlyOnSuccess()
{
    OperationBus bus;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.bus2D = &bus;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);
    const int before = refreshes;

    emit bus.operationCompleted(OperationId::Edit_Undo, false, QString());
    QTest::qWait(10);
    QCOMPARE(refreshes, before);

    emit bus.operationCompleted(OperationId::Edit_Undo, true, QString());
    QTRY_COMPARE(refreshes, before + 1);
}

void CommandStateBridgeTest::selectionChangeRefreshes()
{
    FakeSelectionServices selection;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.selection = &selection;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);
    const int before = refreshes;

    selection.notify();
    QTRY_COMPARE(refreshes, before + 1);
}

void CommandStateBridgeTest::layerChangeRefreshes()
{
    QtLayerManagerBridge layerBridge;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.layerBridge = &layerBridge;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);
    const int before = refreshes;

    emit layerBridge.sigLayerChanged(7);
    QTRY_COMPARE(refreshes, before + 1);
}

void CommandStateBridgeTest::burstsCoalesceIntoOneRefresh()
{
    OperationBus bus;
    FakeSelectionServices selection;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.bus2D = &bus;
    sources.selection = &selection;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);
    const int before = refreshes;

    emit bus.undoStateChanged();
    emit bus.operationCompleted(OperationId::Edit_Undo, true, QString());
    selection.notify();

    QTRY_COMPARE(refreshes, before + 1);
    QTest::qWait(10);
    QCOMPARE(refreshes, before + 1);
}

void CommandStateBridgeTest::detachStopsRefreshing()
{
    OperationBus bus;
    FakeSelectionServices selection;
    Apr::CommandStateBridge bridge;

    int refreshes = 0;
    Apr::CommandStateSources sources;
    sources.bus2D = &bus;
    sources.selection = &selection;
    bridge.attach([&refreshes]() { ++refreshes; }, sources);
    bridge.detach();
    const int before = refreshes;

    emit bus.undoStateChanged();
    selection.notify();
    QTest::qWait(10);

    QCOMPARE(refreshes, before);
}

QTEST_MAIN(CommandStateBridgeTest)

#include "tstCommandStateBridge.moc"
