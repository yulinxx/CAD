#include <QtTest/QtTest>

#include "bridge/AprilXBridge.h"
#include "commands/Commands.h"
#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/ILaserProcessPort.h"
#include "ports/NullLaserProcessPort.h"
#include "ports/ICommandSink.h"

namespace
{
    // 可控的激光端口替身：记录调用并按开关返回成功——证明控制器逻辑
    // 不依赖真实硬件（DIP），也验证 Null 端口与真实端口的契约可替换性（LSP）。
    class FakeLaserPort final : public AprX::ILaserProcessPort
    {
    public:
        bool connected = true;
        int starts = 0;
        int pauses = 0;
        int stops = 0;

        bool isConnected() const override { return connected; }
        bool startJob(const AprX::LaserParams&, QString*) override { ++starts; return connected; }
        bool pauseJob(QString*) override { ++pauses; return connected; }
        bool resumeJob(QString*) override { ++pauses; return connected; }
        bool stopJob(QString*) override { ++stops; return connected; }
        bool emergencyStop(QString*) override { ++stops; return connected; }
        bool previewJob(const AprX::LaserParams&, QString*) override { ++previews; return connected; }
        int previews = 0;
    };

    class FakeSink final : public AprX::ICommandSink
    {
    public:
        QStringList dispatched;
        void dispatch(const QString& commandId, const QVariantMap&) override { dispatched.append(commandId); }
        bool isRegistered(const QString&) const override { return true; }
    };
}  // namespace

class TstAprilXLogic final : public QObject
{
    Q_OBJECT

private slots:
    void documentLifecycle()
    {
        AprX::DocumentManager docs;
        QCOMPARE(docs.activeIndex(), -1);

        const QString first = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString second = docs.createDocument(AprX::DocumentKind::ThreeD);
        QCOMPARE(docs.count(), 2);
        QCOMPARE(docs.activeIndex(), 1);
        QCOMPARE(docs.documentById(first)->displayTitle(), QStringLiteral("Untitled-1"));
        QCOMPARE(docs.documentById(second)->displayTitle(), QStringLiteral("Untitled3D-1"));
        QVERIFY(docs.activeDocument()->threeD());

        QVERIFY(docs.activateDocument(first));
        QCOMPARE(docs.activeIndex(), 0);

        // 维度切换是文档级的：不影响另一文档。
        QVERIFY(docs.setKind(first, AprX::DocumentKind::ThreeD));
        QVERIFY(docs.documentById(first)->threeD());
        QVERIFY(docs.documentById(second)->threeD() == true);

        // 模型角色可读，供 QML 列表/标签页绑定。
        const QVariant title = docs.model()->data(docs.model()->index(0), AprX::DocumentListModel::TitleRole);
        QCOMPARE(title.toString(), QStringLiteral("Untitled-1"));
        QCOMPARE(docs.model()->data(docs.model()->index(0), AprX::DocumentListModel::KindRole).toString(),
                 QStringLiteral("3D"));
    }

    void documentCloseActivatesNeighbour()
    {
        AprX::DocumentManager docs;
        const QString a = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString b = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString c = docs.createDocument(AprX::DocumentKind::TwoD);
        QVERIFY(docs.activateDocument(b));

        QVERIFY(docs.closeDocument(b));
        const AprX::DocumentSession* active = docs.activeDocument();
        QVERIFY(active != nullptr);
        QCOMPARE(active->id(), c);

        QVERIFY(docs.closeDocument(c));
        QCOMPARE(docs.activeDocument()->id(), a);

        QVERIFY(docs.closeDocument(a));
        QCOMPARE(docs.activeIndex(), -1);
        QCOMPARE(docs.count(), 0);
    }

    void laserStateMachineWithFakePort()
    {
        FakeLaserPort port;
        AprX::LaserJobController job(&port);
        QCOMPARE(job.state(), AprX::LaserJobState::Ready);
        QVERIFY(job.canStart());
        QVERIFY(!job.canPause());

        QVERIFY(job.start());
        QCOMPARE(job.state(), AprX::LaserJobState::Running);
        QVERIFY(job.canPause());
        QVERIFY(!job.canStart());

        QVERIFY(job.pause());
        QCOMPARE(job.state(), AprX::LaserJobState::Paused);
        QVERIFY(job.canResume());

        QVERIFY(job.resume());
        QCOMPARE(job.state(), AprX::LaserJobState::Running);

        QVERIFY(job.stop());
        QCOMPARE(job.state(), AprX::LaserJobState::Stopped);
        QCOMPARE(port.starts, 1);
        QCOMPARE(port.stops, 1);
    }

    void laserNullPortGoesToErrorAndLocks()
    {
        AprX::NullLaserProcessPort port;
        AprX::LaserJobController job(&port);

        QVERIFY(!job.start());
        QCOMPARE(job.state(), AprX::LaserJobState::Error);
        QVERIFY(!job.errorText().isEmpty());
        QVERIFY(!job.canStart());

        job.resetError();
        QCOMPARE(job.state(), AprX::LaserJobState::Ready);

        QVERIFY(!job.canPause());
        QVERIFY(!job.pause());
        QCOMPARE(job.state(), AprX::LaserJobState::Ready);
    }

    void laserParamsClamped()
    {
        FakeLaserPort port;
        AprX::LaserJobController job(&port);
        job.setPowerPercent(500);
        QCOMPARE(job.powerPercent(), 100);
        job.setSpeedMmPerSec(0.0);
        QVERIFY(job.speedMmPerSec() >= 1.0);
        job.setPasses(0);
        QCOMPARE(job.passes(), 1);
        QVERIFY(job.params().isValid());
    }

    void bridgeDocumentFlow()
    {
        AprX::DocumentManager docs;
        AprX::Commands commands;
        FakeSink sink;
        commands.setSink(&sink);

        AprX::AprilXBridge bridge;
        bridge.setDocumentManager(&docs);
        bridge.setCommandInvoker(&commands);

        QVERIFY(bridge.newDocument("2D"));
        QVERIFY(bridge.newDocument("3D"));
        QCOMPARE(docs.count(), 2);
        QVERIFY(bridge.isThreeD());
        QCOMPARE(bridge.activeKind(), QStringLiteral("3D"));

        // 经桥接切回 2D 必须走到命令链（内部链路），而不是直接改模型。
        QVERIFY(bridge.switchActiveKind("2D"));
        QVERIFY(sink.dispatched.contains(QStringLiteral("view.switch_to_2d")));

        // 脏文档关闭先进入确认态，confirmClose 后才真正关闭。
        docs.markDirty(bridge.activeDocumentId(), true);
        QVERIFY(!bridge.closeDocument(bridge.activeDocumentId()));
        QVERIFY(!bridge.pendingCloseId().isEmpty());
        bridge.confirmClose();
        QCOMPARE(docs.count(), 1);
        QVERIFY(bridge.pendingCloseId().isEmpty());
    }

    void commandsRegisterFromProfile()
    {
        AprX::Commands commands;
        FakeSink sink;
        commands.setSink(&sink);
        const QByteArray profile = R"JSON({
            "menus": [
                { "id": "file", "type": "submenu", "titleKey": "File", "children": [
                    { "type": "command", "commandId": "doc.new_2d", "titleKey": "New 2D", "shortcut": "Ctrl+N" }
                ] }
            ]
        })JSON";
        QCOMPARE(commands.addCommandsFromProfile(profile), 1);
        const AA::CommandView* view = commands.find(QStringLiteral("doc.new_2d"));
        QVERIFY(view != nullptr);
        QCOMPARE(view->strShortcut, QStringLiteral("Ctrl+N"));

        commands.invoke(QStringLiteral("doc.new_2d"));
        QCOMPARE(sink.dispatched, QStringList{ QStringLiteral("doc.new_2d") });
    }
};

QTEST_GUILESS_MAIN(TstAprilXLogic)
#include "tstAprilXLogic.moc"
