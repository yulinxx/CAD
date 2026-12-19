#include <QtTest/QtTest>

#include <QApplication>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QUrl>
#include <QWidget>

#include "Assembly/Runtime/DropEventRouter.h"
#include "UiShell/Contract/IFileDropHandler.h"

using namespace AA;

namespace
{
    // 记录调用次数、按配置返回消费与否的 handler 替身。
    class FakeDropHandler final : public IFileDropHandler
    {
    public:
        int enters = 0;
        int moves = 0;
        int leaves = 0;
        int drops = 0;
        bool verdict = true;

        bool handleDragEnter(QDragEnterEvent*) override
        {
            ++enters;
            return verdict;
        }
        bool handleDragMove(QDragMoveEvent*) override
        {
            ++moves;
            return verdict;
        }
        void handleDragLeave(QDragLeaveEvent*) override
        {
            ++leaves;
        }
        bool handleDrop(QDropEvent*) override
        {
            ++drops;
            return verdict;
        }
    };

    // 记录是否收到事件的接收目标替身（拖放四类 + 鼠标移动）。
    class EventRecorder final : public QObject
    {
    public:
        int dragEnters = 0;
        int dragMoves = 0;
        int dragLeaves = 0;
        int drops = 0;
        int mouseMoves = 0;

    protected:
        bool event(QEvent* event) override
        {
            switch (event->type())
            {
            case QEvent::DragEnter:
                ++dragEnters;
                return false;
            case QEvent::DragMove:
                ++dragMoves;
                return false;
            case QEvent::DragLeave:
                ++dragLeaves;
                return false;
            case QEvent::Drop:
                ++drops;
                return false;
            case QEvent::MouseMove:
                ++mouseMoves;
                return false;
            default:
                return QObject::event(event);
            }
        }
    };

    // 事件构造把 mimeData 借给事件（Qt 不持有也不释放），测试进程退出即回收。
    QMimeData* mimeWithFile()
    {
        auto* mime = new QMimeData;
        mime->setUrls({ QUrl::fromLocalFile(QStringLiteral("/tmp/sample.dxf")) });
        return mime;
    }
}

// shell 拖放路由器：全应用唯一过滤器，只做转发；accept/ignore 由 handler 内部完成。
// 全部用例经 QApplication::sendEvent 走真实过滤器链路（与生产安装方式一致）。
class DropEventRouterTest : public QObject
{
    Q_OBJECT

private slots:
    void passthroughWithoutHandler();
    void handlerVerdictDrivesConsumption();
    void dragLeaveReachesHandlerWithoutConsumption();
    void stopForwardingAfterReset();
    void nonDragEventsPassThrough();
    void routerIsNotOwningHandler();
};

void DropEventRouterTest::passthroughWithoutHandler()
{
    EventRecorder target;
    DropEventRouter router;  // 构造期把过滤器装到 QApplication 上

    QDragEnterEvent enter(QPointF(0, 0), Qt::CopyAction, mimeWithFile(), Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &enter);
    QCOMPARE(target.dragEnters, 1);  // 无 handler：事件透达目标
}

void DropEventRouterTest::handlerVerdictDrivesConsumption()
{
    EventRecorder target;
    FakeDropHandler handler;
    DropEventRouter router;
    router.setHandler(&handler);

    QDragEnterEvent enter(QPointF(0, 0), Qt::CopyAction, mimeWithFile(), Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &enter);
    QCOMPARE(handler.enters, 1);
    QCOMPARE(target.dragEnters, 0);  // handler 消费后不再下发给目标

    handler.verdict = false;
    QDragEnterEvent ignored(QPointF(0, 0), Qt::CopyAction, mimeWithFile(), Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &ignored);
    QCOMPARE(handler.enters, 2);
    QCOMPARE(target.dragEnters, 1);  // handler 不消费时正常透发

    handler.verdict = true;
    QDragMoveEvent move(QPointF(0, 0), Qt::CopyAction, mimeWithFile(), Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &move);
    QCOMPARE(handler.moves, 1);
    QCOMPARE(target.dragMoves, 0);  // handler 消费后不再下发给目标

    handler.verdict = true;
    QDropEvent drop(QPointF(0, 0), Qt::CopyAction, mimeWithFile(), Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &drop);
    QCOMPARE(handler.drops, 1);
    QCOMPARE(target.drops, 0);
}

void DropEventRouterTest::dragLeaveReachesHandlerWithoutConsumption()
{
    EventRecorder target;
    FakeDropHandler handler;
    DropEventRouter router;
    router.setHandler(&handler);

    QDragLeaveEvent leave;
    QApplication::sendEvent(&target, &leave);
    QCOMPARE(handler.leaves, 1);
    QCOMPARE(target.dragLeaves, 1);  // Leave 无消费语义，恒透发
}

void DropEventRouterTest::stopForwardingAfterReset()
{
    EventRecorder target;
    FakeDropHandler handler;
    DropEventRouter router;
    router.setHandler(&handler);
    router.setHandler(nullptr);

    QDragEnterEvent enter(QPointF(0, 0), Qt::CopyAction, mimeWithFile(), Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &enter);
    QCOMPARE(handler.enters, 0);
    QCOMPARE(target.dragEnters, 1);
}

void DropEventRouterTest::nonDragEventsPassThrough()
{
    EventRecorder target;
    FakeDropHandler handler;
    DropEventRouter router;
    router.setHandler(&handler);

    QMouseEvent mouse(QEvent::MouseMove, QPointF(1, 1), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&target, &mouse);
    QCOMPARE(target.mouseMoves, 1);
    QCOMPARE(handler.enters + handler.moves + handler.leaves + handler.drops, 0);
}

void DropEventRouterTest::routerIsNotOwningHandler()
{
    auto* handler = new FakeDropHandler;
    {
        DropEventRouter router;
        router.setHandler(handler);
    }  // 路由器析构不得 delete handler
    QVERIFY(handler != nullptr);
    delete handler;
}

QTEST_MAIN(DropEventRouterTest)

#include "tstDropEventRouter.moc"
