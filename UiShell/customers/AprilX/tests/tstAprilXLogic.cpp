#include <QtTest/QtTest>

#include "bridge/AprilXBridge.h"
#include "commands/Commands.h"
#include "laser/LaserJobController.h"
#include "UiCad/src/MultiDoc/DocumentLifecycle.h"
#include "UiCad/src/MultiDoc/DocumentIdentity.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/ILaserProcessPort.h"
#include "ports/ISceneBindingPort.h"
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

    class FakeCloseGuard final : public CadUi::IDocumentCloseGuard
    {
    public:
        QString reason;
        int checks = 0;

        QString closeBlockReason(const QString&) const override
        {
            ++const_cast<FakeCloseGuard*>(this)->checks;
            return reason;
        }
    };

    class FakeSink final : public AprX::ICommandSink
    {
    public:
        QStringList dispatched;
        void dispatch(const QString& commandId, const QVariantMap&) override { dispatched.append(commandId); }
        bool isRegistered(const QString&) const override { return true; }
    };

    // 场景端口替身：桥接只依赖 ISceneBindingPort 接口，测试据此验证模型填充与选择透传。
    class FakeScenePort final : public AprX::ISceneBindingPort
    {
    public:
        QStringList selected;
        QString lastSelectRequest;
        ChangeHandler changeHandler;

        bool isConnected() const override { return true; }
        void setChangeHandler(ChangeHandler handler) override { changeHandler = std::move(handler); }
        QVariantList sceneItems() const override
        {
            const QVariantList rows{
                QVariantMap{
                    { QStringLiteral("id"), QStringLiteral("1") },
                    { QStringLiteral("name"), QStringLiteral("Line A") },
                    { QStringLiteral("type"), QStringLiteral("Line") },
                    { QStringLiteral("layer"), QStringLiteral("Layer1") },
                    { QStringLiteral("visible"), true },
                    { QStringLiteral("locked"), false },
                },
                QVariantMap{
                    { QStringLiteral("id"), QStringLiteral("2") },
                    { QStringLiteral("name"), QStringLiteral("Circle B") },
                    { QStringLiteral("type"), QStringLiteral("Circle") },
                    { QStringLiteral("layer"), QStringLiteral("Layer2") },
                    { QStringLiteral("visible"), true },
                    { QStringLiteral("locked"), false },
                },
            };
            QVariantList out = rows;
            for (QVariant& value : out)
            {
                QVariantMap row = value.toMap();
                row.insert(QStringLiteral("selected"), selected.contains(row.value(QStringLiteral("id")).toString()));
                value = row;
            }
            return out;
        }

        QVariantList propertyItems() const override
        {
            if (selected.isEmpty())
                return {};
            return {
                QVariantMap{
                    { QStringLiteral("category"), QStringLiteral("General") },
                    { QStringLiteral("name"), QStringLiteral("Type") },
                    { QStringLiteral("value"), QStringLiteral("Circle") },
                    { QStringLiteral("editable"), false },
                },
                QVariantMap{
                    { QStringLiteral("category"), QStringLiteral("Geometry") },
                    { QStringLiteral("name"), QStringLiteral("Radius") },
                    { QStringLiteral("value"), QStringLiteral("12.5") },
                    { QStringLiteral("editable"), true },
                },
            };
        }

        int selectedCount() const override { return selected.size(); }
        QString selectionSummary() const override
        {
            return selected.isEmpty() ? QString() : QStringLiteral("%1 selected").arg(selected.size());
        }

        void select(const QString& id, bool) override
        {
            lastSelectRequest = id;
            selected = { id };
            if (changeHandler)
                changeHandler();
        }

        void setVisible(const QString&, bool) override {}
        void setLocked(const QString&, bool) override {}
        void rename(const QString&, const QString&) override {}
        bool setProperty(const QString&, const QVariant&) override { return true; }
        void refresh() override {}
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

    void closeIdentityMatrix()
    {
        AprX::DocumentManager docs;
        QSignalSpy activeSpy(&docs, &AprX::DocumentManager::activeChanged);
        const QString a = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString b = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString c = docs.createDocument(AprX::DocumentKind::TwoD);
        activeSpy.clear();

        // 关闭非活动文档不改变活动身份，也不发活动变化。
        QVERIFY(docs.activateDocument(a));
        activeSpy.clear();
        QVERIFY(docs.closeDocument(c));
        QCOMPARE(docs.activeDocumentId(), a);
        QCOMPARE(activeSpy.count(), 0);

        // 关闭中间活动标签后，后继仍位于同一行，但活动身份已经改变。
        const QString d = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString e = docs.createDocument(AprX::DocumentKind::TwoD);
        QVERIFY(docs.activateDocument(d));
        activeSpy.clear();
        QVERIFY(docs.closeDocument(d));
        QCOMPARE(docs.activeDocumentId(), e);
        QCOMPARE(docs.activeIndex(), 2);
        QCOMPARE(activeSpy.count(), 1);

        // 关闭末位活动标签时回退前驱；继续关闭直到删空，每次身份变化都要通知。
        QCOMPARE(docs.activeDocumentId(), e);
        activeSpy.clear();
        QVERIFY(docs.closeDocument(e));
        QCOMPARE(docs.activeDocumentId(), b);
        QCOMPARE(docs.activeIndex(), 1);
        QCOMPARE(activeSpy.count(), 1);
        activeSpy.clear();
        QVERIFY(docs.closeDocument(b));
        QCOMPARE(docs.activeDocumentId(), a);
        QCOMPARE(activeSpy.count(), 1);
        activeSpy.clear();
        QVERIFY(docs.closeDocument(a));
        QVERIFY(docs.activeDocumentId().isEmpty());
        QCOMPARE(docs.activeIndex(), -1);
        QCOMPARE(activeSpy.count(), 1);
    }

    void closeApprovalChecksBusyStateAndConfirmation()
    {
        AprX::DocumentManager docs;
        AprX::AprilXBridge bridge;
        FakeCloseGuard guard;
        bridge.setDocumentManager(&docs);
        bridge.setCloseGuard([&guard](const QString& id) { return guard.closeBlockReason(id); });
        const QString a = docs.createDocument(AprX::DocumentKind::TwoD);

        guard.reason = QStringLiteral("Import in progress");
        QVERIFY(!bridge.closeDocument(a));
        QCOMPARE(docs.count(), 1);
        QVERIFY(bridge.pendingCloseId().isEmpty());
        QCOMPARE(bridge.statusText(), guard.reason);

        guard.reason.clear();
        docs.markDirty(a, true);
        QVERIFY(!bridge.closeDocument(a));
        QCOMPARE(bridge.pendingCloseId(), a);
        guard.reason = QStringLiteral("Import started while confirmation was open");
        bridge.confirmClose();
        QCOMPARE(docs.count(), 1);
        QVERIFY(bridge.pendingCloseId().isEmpty());

        guard.reason.clear();
        bridge.requestClose(a);
        QVERIFY(!bridge.pendingCloseId().isEmpty());
        QVERIFY(docs.closeDocument(a));
        bridge.confirmClose();
        QCOMPARE(docs.count(), 0);
        QVERIFY(bridge.pendingCloseId().isEmpty());

        // 应用退出先处理忙碌状态，不允许绕过守卫直接关闭。
        const QString b = docs.createDocument(AprX::DocumentKind::TwoD);
        QVERIFY(!b.isEmpty());
        guard.reason = QStringLiteral("Export snapshot in progress");
        QVERIFY(!bridge.prepareApplicationClose());
        QCOMPARE(docs.count(), 1);
        guard.reason.clear();
        docs.markDirty(b, true);
        QVERIFY(!bridge.prepareApplicationClose());
        QCOMPARE(bridge.pendingCloseId(), b);
        bridge.cancelClose();
        QVERIFY(bridge.pendingCloseId().isEmpty());
    }

    void applicationCloseConfirmsEachDirtyDocumentBeforeShutdown()
    {
        AprX::DocumentManager docs;
        AprX::AprilXBridge bridge;
        FakeCloseGuard guard;
        bridge.setDocumentManager(&docs);
        bridge.setCloseGuard([&guard](const QString& id) { return guard.closeBlockReason(id); });
        QSignalSpy confirmed(&bridge, &AprX::AprilXBridge::applicationCloseConfirmed);

        const QString a = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString b = docs.createDocument(AprX::DocumentKind::TwoD);
        docs.markDirty(a, true);
        docs.markDirty(b, true);

        QVERIFY(!bridge.prepareApplicationClose());
        QCOMPARE(bridge.pendingCloseId(), a);
        bridge.confirmClose();
        QCOMPARE(docs.count(), 1);
        QVERIFY(docs.documentById(a) == nullptr);
        QCOMPARE(bridge.pendingCloseId(), b);
        QCOMPARE(confirmed.count(), 0);

        // 第二份取消后不得发出退出确认；再次关闭应用会从仍存在的脏文档重新开始。
        bridge.cancelClose();
        QVERIFY(bridge.pendingCloseId().isEmpty());
        QCOMPARE(confirmed.count(), 0);
        QVERIFY(!bridge.prepareApplicationClose());
        QCOMPARE(bridge.pendingCloseId(), b);
        bridge.confirmClose();
        QCOMPARE(docs.count(), 0);
        QVERIFY(bridge.pendingCloseId().isEmpty());
        QCOMPARE(confirmed.count(), 1);
        QVERIFY(bridge.isApplicationCloseConfirmed());
    }

    void applicationCloseWaitsForSceneShutdownPermission()
    {
        AprX::DocumentManager docs;
        AprX::AprilXBridge bridge;
        FakeCloseGuard guard;
        bridge.setDocumentManager(&docs);
        bridge.setCloseGuard([&guard](const QString& id) { return guard.closeBlockReason(id); });
        QSignalSpy confirmed(&bridge, &AprX::AprilXBridge::applicationCloseConfirmed);

        QVERIFY(bridge.prepareApplicationClose());
        QCOMPARE(confirmed.count(), 1);
        QVERIFY(bridge.isApplicationCloseConfirmed());
        QVERIFY(!bridge.applicationCloseAllowed());
        QVERIFY(!bridge.prepareApplicationClose());
        bridge.completeApplicationClose();
        QVERIFY(bridge.applicationCloseAllowed());
        QVERIFY(!bridge.isApplicationCloseConfirmed());
        QVERIFY(bridge.prepareApplicationClose());
        QCOMPARE(confirmed.count(), 1);

        // 脏文档确认期间取消，不应留下“正在退出”状态；已放行的 Bridge 不复用。
        AprX::DocumentManager cancelDocs;
        AprX::AprilXBridge cancelBridge;
        FakeCloseGuard cancelGuard;
        cancelBridge.setDocumentManager(&cancelDocs);
        cancelBridge.setCloseGuard([&cancelGuard](const QString& id) { return cancelGuard.closeBlockReason(id); });
        const QString id = cancelDocs.createDocument(AprX::DocumentKind::TwoD);
        cancelDocs.markDirty(id, true);
        QVERIFY(!cancelBridge.prepareApplicationClose());
        QCOMPARE(cancelBridge.pendingCloseId(), id);
        cancelBridge.cancelClose();
        QVERIFY(!cancelBridge.isApplicationCloseConfirmed());
        QVERIFY(!cancelBridge.applicationCloseAllowed());
    }

    void lifecycleReleasesOnlyAfterViewportAndTasksFinish()
    {
        CadUi::DocumentLifecycleHost host;
        QSignalSpy released(&host, &CadUi::DocumentLifecycleHost::releaseConfirmed);
        CadUi::DocumentLifecycle* item = host.registerDocument(QStringLiteral("doc-1"), 7);
        QVERIFY(item != nullptr);
        QCOMPARE(item->generation(), quint64(7));

        // 未关闭、仅拆除视口时不释放；重建后的新视口会重新标记 attached。
        host.setViewportAttached(QStringLiteral("doc-1"), true);
        host.markViewportDetached(QStringLiteral("doc-1"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        host.setViewportAttached(QStringLiteral("doc-1"), true);

        QVERIFY(host.beginAlgorithmTask(QStringLiteral("doc-1")));
        QVERIFY(host.beginAlgorithmTask(QStringLiteral("doc-1")));
        host.closeDocument(QStringLiteral("doc-1"));
        host.closeDocument(QStringLiteral("doc-1"));
        QVERIFY(!host.beginAlgorithmTask(QStringLiteral("doc-1")));
        QVERIFY(!host.beginSynchronousOperation(QStringLiteral("doc-1")));
        QVERIFY(host.isClosing(QStringLiteral("doc-1")));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);

        // 视口已拆除但仍有任务时不能释放；每次计数结束只尝试一次排队。
        host.markViewportDetached(QStringLiteral("doc-1"));
        host.endAlgorithmTask(QStringLiteral("doc-1"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        host.endAlgorithmTask(QStringLiteral("doc-1"));
        host.endAlgorithmTask(QStringLiteral("doc-1"));  // 多余结束通知必须幂等。
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QCOMPARE(released.at(0).at(0).toString(), QStringLiteral("doc-1"));
        QCOMPARE(released.at(0).at(1).toULongLong(), quint64(7));

        host.releaseLifecycle(QStringLiteral("doc-1"), 999);
        QVERIFY(host.contains(QStringLiteral("doc-1")));
        host.releaseLifecycle(QStringLiteral("doc-1"), 7);
        QVERIFY(!host.contains(QStringLiteral("doc-1")));
        host.releaseLifecycle(QStringLiteral("doc-1"), 7);
        QCOMPARE(released.count(), 1);
        QVERIFY(!host.beginAlgorithmTask(QStringLiteral("doc-1")));
    }

    void lifecycleAllowsCloseWithoutViewportAndTracksSyncOperations()
    {
        CadUi::DocumentLifecycleHost host;
        QSignalSpy released(&host, &CadUi::DocumentLifecycleHost::releaseConfirmed);
        host.registerDocument(QStringLiteral("doc-2"), 1);

        QVERIFY(host.beginSynchronousOperation(QStringLiteral("doc-2")));
        QVERIFY(host.beginSynchronousOperation(QStringLiteral("doc-2")));
        QVERIFY(!host.closeBlockReason(QStringLiteral("doc-2")).isEmpty());
        host.endSynchronousOperation(QStringLiteral("doc-2"));
        QVERIFY(!host.closeBlockReason(QStringLiteral("doc-2")).isEmpty());
        host.endSynchronousOperation(QStringLiteral("doc-2"));
        QVERIFY(host.closeBlockReason(QStringLiteral("doc-2")).isEmpty());
        host.endSynchronousOperation(QStringLiteral("doc-2"));

        host.closeDocument(QStringLiteral("doc-2"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QCOMPARE(host.closeBlockReason(QStringLiteral("missing")), QString());

        // 已移除条目收到迟到任务结束通知时不得重新创建。
        host.endAlgorithmTask(QStringLiteral("missing"));
        QVERIFY(!host.contains(QStringLiteral("missing")));
    }

    void lifecycleQueuedReleaseRejectsStaleGeneration()
    {
        CadUi::DocumentLifecycleHost host;
        QSignalSpy released(&host, &CadUi::DocumentLifecycleHost::releaseConfirmed);
        host.registerDocument(QStringLiteral("doc-generation"), 3);
        host.closeDocument(QStringLiteral("doc-generation"));

        // 排队释放尚未执行时，旧代次必须失效；同名新文档不能被旧任务误删。
        host.releaseLifecycle(QStringLiteral("doc-generation"), 3);
        host.registerDocument(QStringLiteral("doc-generation"), 4);
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        QVERIFY(host.contains(QStringLiteral("doc-generation")));

        host.closeDocument(QStringLiteral("doc-generation"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QCOMPARE(released.at(0).at(1).toULongLong(), quint64(4));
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

    void bridgeToolNotificationsAreScopedToActiveDocument()
    {
        AprX::DocumentManager docs;
        AprX::AprilXBridge bridge;
        bridge.setDocumentManager(&docs);
        const QString a = docs.createDocument(AprX::DocumentKind::TwoD);
        const QString b = docs.createDocument(AprX::DocumentKind::TwoD);
        QVERIFY(!a.isEmpty() && !b.isEmpty());
        QVERIFY(docs.activateDocument(a));

        QSignalSpy docSpy(&bridge, &AprX::AprilXBridge::activeDocumentChanged);
        QSignalSpy toolSpy(&bridge, &AprX::AprilXBridge::activeToolChanged);
        docs.documentById(a)->setActiveTool(QStringLiteral("tool.line"));
        QCOMPARE(bridge.activeTool(), QStringLiteral("tool.line"));
        QCOMPARE(toolSpy.count(), 1);
        // 文档信号仍用于标题/脏状态；工具变化不触发场景快照重建由 scene flow 端口单独覆盖。
        QCOMPARE(docSpy.count(), 1);

        // 后台文档的工具变化不能刷新前台桥接属性。
        docs.documentById(b)->setActiveTool(QStringLiteral("tool.circle"));
        QCOMPARE(toolSpy.count(), 1);
        QCOMPARE(docSpy.count(), 1);

        QVERIFY(docs.activateDocument(b));
        QCOMPARE(bridge.activeTool(), QStringLiteral("tool.circle"));
        QVERIFY(docSpy.count() >= 1);
        QVERIFY(toolSpy.count() >= 2);

        docs.documentById(b)->setActiveTool(QStringLiteral("tool.line"));
        QVERIFY(docs.setKind(b, AprX::DocumentKind::ThreeD));
        QCOMPARE(docs.documentById(b)->activeTool(), QStringLiteral("tool.select"));
        QVERIFY(docs.setKind(b, AprX::DocumentKind::TwoD));
        QCOMPARE(docs.documentById(b)->activeTool(), QStringLiteral("tool.line"));
    }

    void bridgeSceneFlow()
    {
        FakeScenePort port;
        AprX::AprilXBridge bridge;
        bridge.setSceneBindingPort(&port);

        QVERIFY(bridge.sceneAvailable());
        QCOMPARE(bridge.sceneItems().size(), 2);
        QCOMPARE(bridge.sceneItems().at(1).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("Circle B"));
        QCOMPARE(bridge.selectedCount(), 0);

        bridge.selectSceneItem(QStringLiteral("2"), false);
        QCOMPARE(port.lastSelectRequest, QStringLiteral("2"));
        QCOMPARE(bridge.selectedCount(), 1);
        QCOMPARE(bridge.selectedTypeName(), QStringLiteral("Circle"));
        QVERIFY(bridge.sceneItems().at(1).toMap().value(QStringLiteral("selected")).toBool());
        QCOMPARE(bridge.propertyItems().size(), 2);
        QCOMPARE(bridge.propertyItems().at(0).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("Type"));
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
