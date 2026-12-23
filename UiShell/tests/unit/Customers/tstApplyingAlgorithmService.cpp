#include <QtTest/QtTest>

#include <QHash>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QWidget>

#include <atomic>
#include <QJsonObject>

#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Contract/IDocumentRevisionSource.h"
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "Algorithms/AlgorithmProgressHost.h"
#include "UI/Dlg/ProgressDialog.h"
#include "UI/Interaction/UiInteractionGate.h"

namespace
{
    struct RecordingApplier : AA::IResultApplier
    {
        int applyCalls = 0;
        int discardCalls = 0;
        AA::ApplyStatus forced = AA::ApplyStatus::Applied;
        AA::AlgorithmResult last;
        AA::ApplyContext lastCtx;

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override
        {
            ++applyCalls;
            last = result;
            lastCtx = context;
            AA::ApplyOutcome o;
            o.status = forced;
            return o;
        }

        void discard(const AA::AlgorithmResult&) override { ++discardCalls; }
    };

    struct StubRevisionSource : AA::IDocumentRevisionSource
    {
        quint64 rev = 0;
        quint64 currentRevision(const QString&) const override { return rev; }
    };

    AA::AlgorithmRequest makeRequest(const QString& taskId, const QString& algorithmId = QStringLiteral("x"))
    {
        AA::AlgorithmRequest req;
        req.taskId = taskId;
        req.algorithmId = algorithmId;
        req.workbenchId = QStringLiteral("3D");
        return req;
    }

    AA::AlgorithmResult succeed(const AA::AlgorithmRequest& req)
    {
        AA::AlgorithmResult r;
        r.taskId = req.taskId;
        r.state = AA::AlgorithmState::Succeeded;
        return r;
    }
}

class ApplyingAlgorithmServiceTest : public QObject
{
    Q_OBJECT

private slots:
    void submitToApplyClosedLoop();
    void rejectsUnknownAlgorithm();
    void rejectsEmptyTaskId();
    void rejectsDuplicateTaskIdWhileActive();
    void duplicateApplyAfterAppliedIsNotReapplied();
    void cancelIsSafe();
    void cancelBeforeComputeProducesCancelledNoProgress();
    void cancelFinishesImmediatelyWhileComputeBlocked();
    void progressIsCoalescedLatestWins();
    void applyFailureNotSwallowedAndDiscard();
    void duplicateApplyRejectedNotReapplied();
    void staleRevisionNotApplied();
    void typedPayloadSurvivesWorkerThread();
    void documentResolversPickPerDocumentTargets();
    void progressHostShowsDialogCancelsAndUnlocks();
    void documentTaskTrackerGatesSubmitAndAlwaysEnds();
    void progressHostUpdatesProgressAndCancelButtonCancels();
    void progressHostEscCancelsWithoutDialogFocus();
    void progressHostBlocksMainUiAndRestores();
    void progressHostLogicalLockOnlyWhenPolicyFalse();

private slots:
    void cleanup();
};

void ApplyingAlgorithmServiceTest::submitToApplyClosedLoop()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);

    service.registerAlgorithm(QStringLiteral("test.pure"), [](const AA::AlgorithmRequest& req) {
        AA::AlgorithmResult r;
        r.taskId = req.taskId;
        r.state = AA::AlgorithmState::Succeeded;
        r.payload = QJsonObject{ { QStringLiteral("echo"), req.taskId } };   // 可序列化，不带场景对象
        return r;
    });

    AA::ApplyContext ctx;
    ctx.workbenchId = QStringLiteral("3D");
    ctx.sourceCommandId = QStringLiteral("test.pure");
    service.setApplyContext(ctx);

    AA::AlgorithmRequest req;
    req.taskId = QStringLiteral("t1");
    req.algorithmId = QStringLiteral("test.pure");
    req.workbenchId = QStringLiteral("3D");
    req.documentRevision = 42;

    int finishedCalls = 0;
    int progressCalls = 0;
    AA::AlgorithmResult got;
    auto task = service.submit(req,
        [&progressCalls](const AA::AlgorithmProgress&) { ++progressCalls; },
        [&finishedCalls, &got](AA::AlgorithmResult r) { ++finishedCalls; got = std::move(r); });

    QTRY_COMPARE(finishedCalls, 1);                 // 恰好一次
    QTRY_COMPARE(applier.applyCalls, 1);            // submit→纯计算→apply 闭环
    QCOMPARE(progressCalls, 1);
    QCOMPARE(got.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(got.taskId, QStringLiteral("t1"));
    QCOMPARE(got.payload.value(QStringLiteral("echo")).toString(), QStringLiteral("t1"));
    QCOMPARE(applier.last.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(applier.lastCtx.sourceCommandId, QStringLiteral("test.pure"));
    QCOMPARE(applier.lastCtx.expectedRevision, quint64(42));
    QCOMPARE(applier.lastCtx.workbenchId, QStringLiteral("3D"));
    QVERIFY(task);
    QCOMPARE(task->id(), QStringLiteral("t1"));
}

void ApplyingAlgorithmServiceTest::rejectsUnknownAlgorithm()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);
    int calls = 0; AA::AlgorithmResult got;
    service.submit(makeRequest(QStringLiteral("t"), QStringLiteral("nope")), {},
        [&](AA::AlgorithmResult r){ ++calls; got = std::move(r); });
    QTRY_COMPARE(calls, 1);
    QCOMPARE(got.state, AA::AlgorithmState::Failed);
    QCOMPARE(applier.applyCalls, 0);            // 不落库
}

void ApplyingAlgorithmServiceTest::rejectsEmptyTaskId()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    int calls = 0;
    service.submit(makeRequest(QString(), QStringLiteral("x")), {}, [&](AA::AlgorithmResult){ ++calls; });
    QTRY_COMPARE(calls, 1);
    QCOMPARE(applier.applyCalls, 0);
}

void ApplyingAlgorithmServiceTest::rejectsDuplicateTaskIdWhileActive()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);

    // 第一个任务已 active；第二个同 taskId 立即拒绝。
    service.registerAlgorithm(QStringLiteral("x"), succeed);

    int first = 0, second = 0;
    auto task = service.submit(makeRequest(QStringLiteral("dup"), QStringLiteral("x")), {}, [&](AA::AlgorithmResult){ ++first; });
    // 同 taskId 在 active 时再提交：应被拒绝；不影响第一个任务。
    service.submit(makeRequest(QStringLiteral("dup"), QStringLiteral("x")), {}, [&](AA::AlgorithmResult r){
        ++second;
        QCOMPARE(r.errorCode, QStringLiteral("duplicate_task_id"));
    });

    QTRY_COMPARE(first, 1);
    QTRY_COMPARE(second, 1);
    QCOMPARE(applier.applyCalls, 1);   // 只有第一个落库
    QVERIFY(task);
}

void ApplyingAlgorithmServiceTest::duplicateApplyAfterAppliedIsNotReapplied()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    AA::AlgorithmRequest req = makeRequest(QStringLiteral("dup"), QStringLiteral("x"));

    int calls = 0;
    service.submit(req, {}, [&](AA::AlgorithmResult){ ++calls; });
    QTRY_COMPARE(calls, 1);
    QCOMPARE(applier.applyCalls, 1);

    int failedCalls = 0;
    AA::AlgorithmResult secondResult;
    service.submit(req, {}, [&](AA::AlgorithmResult result) {
        ++calls;
        if (result.state == AA::AlgorithmState::Failed)
            ++failedCalls;
        secondResult = std::move(result);
    });
    QTRY_COMPARE(calls, 2);
    QCOMPARE(failedCalls, 1);
    QCOMPARE(secondResult.state, AA::AlgorithmState::Failed);
    QCOMPARE(secondResult.errorCode, QStringLiteral("duplicate_task_id"));
    QCOMPARE(applier.applyCalls, 1);              // 没有第二次 apply
    QCOMPARE(applier.discardCalls, 1);            // 第二次计算产物被清理
}

void ApplyingAlgorithmServiceTest::applyFailureNotSwallowedAndDiscard()
{
    RecordingApplier applier;
    applier.forced = AA::ApplyStatus::Stale;     // applier 返回 Stale
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    AA::AlgorithmRequest req = makeRequest(QStringLiteral("s"), QStringLiteral("x"));

    int failedFinished = 0;
    AA::AlgorithmResult failedResult;
    service.submit(req, {}, [&](AA::AlgorithmResult result) {
        ++failedFinished;
        failedResult = std::move(result);
    });
    QTRY_COMPARE(applier.applyCalls, 1);
    QTRY_COMPARE(failedFinished, 1);
    QCOMPARE(failedResult.state, AA::AlgorithmState::Failed);
    QCOMPARE(failedResult.errorCode, QStringLiteral("stale"));
    QCOMPARE(applier.discardCalls, 1);           // 失败 discard，不算 applied
    // 失败不记 appliedTaskIds：同 taskId 可再试（applier 决定是否 Stale）
    service.submit(req, {}, {});
    QTRY_COMPARE(applier.applyCalls, 2);
}

void ApplyingAlgorithmServiceTest::staleRevisionNotApplied()
{
    RecordingApplier applier;
    StubRevisionSource rev;
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.setDocumentRevisionSource(&rev);
    service.registerAlgorithm(QStringLiteral("x"), succeed);

    AA::AlgorithmRequest req = makeRequest(QStringLiteral("s"), QStringLiteral("x"));
    req.documentRevision = 5;

    rev.rev = 5;                                   // 匹配
    service.submit(req, {}, {});
    QTRY_COMPARE(applier.applyCalls, 1);

    rev.rev = 6;                                   // 文档已变 → Stale，不应用
    service.submit(req, {}, {});                   // 同 taskId 但上次 Stale 未 applied，可再试
    QTRY_COMPARE(applier.applyCalls, 1);           // 没有第二次 apply
    QTRY_COMPARE(applier.discardCalls, 1);         // Stale discard 不触碰文档
}

void ApplyingAlgorithmServiceTest::duplicateApplyRejectedNotReapplied()
{
    RecordingApplier applier;                     // Applied
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    AA::AlgorithmRequest req = makeRequest(QStringLiteral("dup"), QStringLiteral("x"));

    int calls = 0;
    service.submit(req, {}, [&](AA::AlgorithmResult){ ++calls; });
    QTRY_COMPARE(calls, 1);
    QCOMPARE(applier.applyCalls, 1);

    service.submit(req, {}, [&](AA::AlgorithmResult){ ++calls; });
    QTRY_COMPARE(calls, 2);
    QCOMPARE(applier.applyCalls, 1);              // 没有第二次 apply
}

void ApplyingAlgorithmServiceTest::cancelIsSafe()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    AA::AlgorithmRequest req = makeRequest(QStringLiteral("c"), QStringLiteral("x"));
    auto task = service.submit(req, {}, {});
    QVERIFY(task);
    task->cancel();      // 不等待；重复安全
    task->cancel();
    QVERIFY(true);
}

void ApplyingAlgorithmServiceTest::cancelBeforeComputeProducesCancelledNoProgress()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    AA::AlgorithmRequest req = makeRequest(QStringLiteral("c"), QStringLiteral("x"));

    int progress = 0, finished = 0;
    AA::AlgorithmResult got;
    auto task = service.submit(req,
        [&](const AA::AlgorithmProgress&) { ++progress; },
        [&](AA::AlgorithmResult r) { ++finished; got = std::move(r); });

    QVERIFY(task);
    task->cancel();      // 取消后不再发进度
    task->cancel();

    QTRY_COMPARE(finished, 1);                    // 最终发一次 Cancelled；onFinished 恰好一次
    QCOMPARE(got.state, AA::AlgorithmState::Cancelled);
    QCOMPARE(got.taskId, QStringLiteral("c"));
    QCOMPARE(progress, 0);                        // 取消后不再发进度
    QCOMPARE(applier.applyCalls, 0);              // 取消后不落库
    QCOMPARE(applier.discardCalls, 0);           // 取消不触碰文档
}

void ApplyingAlgorithmServiceTest::cancelFinishesImmediatelyWhileComputeBlocked()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);

    std::atomic_bool started{ false };
    std::atomic_bool release{ false };
    service.registerAlgorithm(QStringLiteral("blocker"),
        [&](const AA::AlgorithmRequest& req, const CadPorts::ApplyingAlgorithmService::ComputeContext&) {
            started.store(true);
            // 故意不轮询 cancelRequested：模拟不可强杀的内核
            while (!release.load())
                QThread::msleep(5);
            AA::AlgorithmResult r;
            r.taskId = req.taskId;
            r.state = AA::AlgorithmState::Succeeded;
            return r;
        });

    AA::AlgorithmRequest req = makeRequest(QStringLiteral("blocked"), QStringLiteral("blocker"));
    int finished = 0;
    AA::AlgorithmResult got;
    auto task = service.submit(req, {}, [&](AA::AlgorithmResult r) {
        ++finished;
        got = std::move(r);
    });
    QVERIFY(task);
    QTRY_VERIFY(started.load());

    task->cancel();
    // 不等 compute 返回：取消应立即在主线程收尾为 Cancelled
    QTRY_COMPARE_WITH_TIMEOUT(finished, 1, 1000);
    QCOMPARE(got.state, AA::AlgorithmState::Cancelled);
    QCOMPARE(got.taskId, QStringLiteral("blocked"));

    // 放行被卡住的 compute：不得二次回调，也不得落库/清理
    release.store(true);
    QTest::qWait(150);
    QCOMPARE(finished, 1);
    QCOMPARE(applier.applyCalls, 0);
    QCOMPARE(applier.discardCalls, 0);

    // 取消已释放 active：同一 taskId 可以立即重新提交
    service.registerAlgorithm(QStringLiteral("blocker"), succeed);
    int againFinished = 0;
    AA::AlgorithmResult again;
    auto againTask = service.submit(makeRequest(QStringLiteral("blocked"), QStringLiteral("blocker")), {},
        [&](AA::AlgorithmResult r) {
            ++againFinished;
            again = std::move(r);
        });
    QVERIFY(againTask);
    QTRY_COMPARE(againFinished, 1);
    QCOMPARE(again.state, AA::AlgorithmState::Succeeded);
}

void ApplyingAlgorithmServiceTest::progressIsCoalescedLatestWins()
{
    RecordingApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);

    constexpr int reports = 500;
    service.registerAlgorithm(QStringLiteral("chatty"),
        [](const AA::AlgorithmRequest& req, const CadPorts::ApplyingAlgorithmService::ComputeContext& ctx) {
            for (int i = 1; i <= reports; ++i)
            {
                if (ctx.reportProgress)
                {
                    const int percent = 1 + (i * 99) / reports;
                    ctx.reportProgress(percent, QStringLiteral("step-%1").arg(i));
                }
            }
            AA::AlgorithmResult r;
            r.taskId = req.taskId;
            r.state = AA::AlgorithmState::Succeeded;
            return r;
        });

    QList<int> seen;
    int finished = 0;
    auto task = service.submit(makeRequest(QStringLiteral("chatty-1"), QStringLiteral("chatty")),
        [&](const AA::AlgorithmProgress& p) { seen.append(p.percent); },
        [&](AA::AlgorithmResult) { ++finished; });
    QVERIFY(task);
    QTRY_COMPARE(finished, 1);

    QVERIFY(!seen.isEmpty());
    // latest-wins：进度单调不回退（中间值被合并），并以最终 100 收尾
    for (int i = 1; i < seen.size(); ++i)
        QVERIFY2(seen.at(i) >= seen.at(i - 1), "progress must not regress after coalescing");
    QCOMPARE(seen.last(), 100);
    // 合并生效：不应把 500 次上报原样灌进主线程（否则 seen 长度会接近 reports + 1）
    QVERIFY2(seen.size() < reports, "progress events should be coalesced, not queued one-by-one");
}

void ApplyingAlgorithmServiceTest::typedPayloadSurvivesWorkerThread(){
    struct Payload : AA::AlgorithmPayload
    {
        int value = 41;
    };
    struct TypedApplier : AA::IResultApplier
    {
        int value = 0;
        int discardCalls = 0;
        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext&) override
        {
            const auto payload = std::dynamic_pointer_cast<Payload>(result.outputPayload);
            if (!payload)
                return { AA::ApplyStatus::Failed, "missing_payload", {} };
            value = payload->value;
            return { AA::ApplyStatus::Applied, {}, {} };
        }
        void discard(const AA::AlgorithmResult&) override { ++discardCalls; }
    };

    TypedApplier applier;
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("typed"),
        [](const AA::AlgorithmRequest& request, const CadPorts::ApplyingAlgorithmService::ComputeContext&) {
            const auto input = std::dynamic_pointer_cast<Payload>(request.inputPayload);
            AA::AlgorithmResult result;
            result.state = AA::AlgorithmState::Succeeded;
            auto output = std::make_shared<Payload>();
            output->value = input ? input->value + 1 : -1;
            result.outputPayload = output;
            return result;
        });

    AA::AlgorithmRequest request = makeRequest(QStringLiteral("typed-1"), QStringLiteral("typed"));
    auto input = std::make_shared<Payload>();
    request.inputPayload = input;
    int finished = 0;
    AA::AlgorithmResult result;
    service.submit(request, {}, [&](AA::AlgorithmResult value) {
        ++finished;
        result = std::move(value);
    });

    QTRY_COMPARE(finished, 1);
    QCOMPARE(result.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(applier.value, 42);
    QCOMPARE(applier.discardCalls, 0);
}

// 批 0：applier 与修订号可按 documentId 解析（多文档落库不串文档）。
void ApplyingAlgorithmServiceTest::documentResolversPickPerDocumentTargets()
{
    RecordingApplier globalApplier;
    RecordingApplier applierA;
    RecordingApplier applierB;
    CadPorts::ApplyingAlgorithmService service(&globalApplier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);

    QHash<QString, AA::IResultApplier*> appliers{
        { QStringLiteral("A"), &applierA }, { QStringLiteral("B"), &applierB } };
    service.setDocumentApplierResolver([&appliers](const QString& documentId, const QString&) {
        return appliers.value(documentId, nullptr);
    });
    QHash<QString, quint64> revisions{ { QStringLiteral("A"), 7 }, { QStringLiteral("B"), 9 } };
    service.setDocumentRevisionResolver([&revisions](const QString& documentId, const QString&) {
        return revisions.value(documentId, ~quint64(0));
    });

    // A、B 各自命中自己的 applier 与修订号；全局 applier 不参与。
    AA::AlgorithmRequest reqA = makeRequest(QStringLiteral("ta"), QStringLiteral("x"));
    reqA.documentId = QStringLiteral("A");
    reqA.documentRevision = 7;
    service.submit(reqA, {}, {});
    QTRY_COMPARE(applierA.applyCalls, 1);
    QCOMPARE(applierB.applyCalls, 0);
    QCOMPARE(globalApplier.applyCalls, 0);
    QCOMPARE(applierA.lastCtx.documentId, QStringLiteral("A"));

    AA::AlgorithmRequest reqB = makeRequest(QStringLiteral("tb"), QStringLiteral("x"));
    reqB.documentId = QStringLiteral("B");
    reqB.documentRevision = 9;
    service.submit(reqB, {}, {});
    QTRY_COMPARE(applierB.applyCalls, 1);
    QCOMPARE(applierA.applyCalls, 1);

    // 修订号不匹配 → Stale，不落库，只 discard 一次。
    AA::AlgorithmRequest stale = makeRequest(QStringLiteral("ts"), QStringLiteral("x"));
    stale.documentId = QStringLiteral("A");
    stale.documentRevision = 8;   // 文档 A 实际为 7
    service.submit(stale, {}, {});
    QTRY_COMPARE(applierA.discardCalls, 1);
    QCOMPARE(applierA.applyCalls, 1);

    // 未知文档：applier 回退全局，修订号未知 → Stale。
    AA::AlgorithmRequest unknown = makeRequest(QStringLiteral("tu"), QStringLiteral("x"));
    unknown.documentId = QStringLiteral("C");
    unknown.documentRevision = 1;
    service.submit(unknown, {}, {});
    QTRY_COMPARE(globalApplier.discardCalls, 1);
    QCOMPARE(globalApplier.applyCalls, 0);
}

// 批 0：命令层进度宿主——弹对话框、持交互锁、取消即 cancel、完成即解锁。
void ApplyingAlgorithmServiceTest::progressHostShowsDialogCancelsAndUnlocks()
{
    CadPorts::ApplyingAlgorithmService service;
    std::atomic_bool started{ false };
    service.registerAlgorithm(QStringLiteral("host.slow"),
        [&started](const AA::AlgorithmRequest&,
            const CadPorts::ApplyingAlgorithmService::ComputeContext& context) {
            started.store(true);
            while (!context.cancelRequested())
                QThread::msleep(5);
            AA::AlgorithmResult result;
            result.state = AA::AlgorithmState::Cancelled;
            return result;
        });

    QWidget parent;
    AA::AlgorithmRequest request = makeRequest(QStringLiteral("host-1"), QStringLiteral("host.slow"));
    int finished = 0;
    auto task = CadUi::AlgorithmProgressHost::submit(service, request, QStringLiteral("Host Test"),
        &parent, [&finished](AA::AlgorithmResult) { ++finished; });
    QVERIFY(task);
    QTRY_VERIFY(started.load());
    QVERIFY(UiInteractionGate::instance().isLocked());

    // 持锁期间第二次提交立即以 UiBusy 失败并返回空，不再弹对话框。
    AA::AlgorithmRequest second = makeRequest(QStringLiteral("host-2"), QStringLiteral("host.slow"));
    QString busyCode;
    auto busyTask = CadUi::AlgorithmProgressHost::submit(service, second, QStringLiteral("Second"),
        &parent, [&busyCode](AA::AlgorithmResult result) { busyCode = result.errorCode; });
    QVERIFY(!busyTask);
    QCOMPARE(busyCode, QStringLiteral("UiBusy"));

    ProgressDialog* dialog = nullptr;
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
        if (auto* candidate = qobject_cast<ProgressDialog*>(widget))
        {
            dialog = candidate;
            break;
        }
    }
    QVERIFY(dialog);

    QVERIFY(QMetaObject::invokeMethod(dialog, "taskCanceled", Qt::DirectConnection));
    QTRY_COMPARE(finished, 1);                       // 恰好一次
    QVERIFY(!UiInteractionGate::instance().isLocked());
}

namespace
{
    ProgressDialog* findVisibleProgressDialog()
    {
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            auto* dialog = qobject_cast<ProgressDialog*>(widget);
            if (dialog && dialog->isVisible())
                return dialog;
        }
        return nullptr;
    }

    void registerSlowCancellableAlgorithm(CadPorts::ApplyingAlgorithmService& service, const QString& id,
        std::atomic_bool& started)
    {
        service.registerAlgorithm(id,
            [&started](const AA::AlgorithmRequest& req,
                const CadPorts::ApplyingAlgorithmService::ComputeContext& context) {
                started.store(true);
                if (context.reportProgress)
                    context.reportProgress(25, QStringLiteral("phase-1"));
                for (int i = 0; i < 400 && !context.cancelRequested(); ++i)
                {
                    QThread::msleep(5);
                    if (i == 20 && context.reportProgress)
                        context.reportProgress(60, QStringLiteral("phase-2"));
                }
                AA::AlgorithmResult result;
                result.taskId = req.taskId;
                result.state = context.cancelRequested() ? AA::AlgorithmState::Cancelled
                                                         : AA::AlgorithmState::Succeeded;
                return result;
            });
    }
} // namespace

void ApplyingAlgorithmServiceTest::progressHostUpdatesProgressAndCancelButtonCancels()
{
    CadPorts::ApplyingAlgorithmService service;
    std::atomic_bool started{ false };
    registerSlowCancellableAlgorithm(service, QStringLiteral("host.progress"), started);

    QWidget parent;
    AA::AlgorithmRequest request = makeRequest(QStringLiteral("host-progress"), QStringLiteral("host.progress"));
    int finished = 0;
    AA::AlgorithmState finalState = AA::AlgorithmState::Queued;
    CadUi::AlgorithmProgressHost::submit(service, request, QStringLiteral("Host Progress"), &parent,
        [&finished, &finalState](AA::AlgorithmResult result) {
            ++finished;
            finalState = result.state;
        });
    QTRY_VERIFY(started.load());
    ProgressDialog* dialog = findVisibleProgressDialog();
    QVERIFY(dialog);
    auto* bar = dialog->findChild<QProgressBar*>();
    QVERIFY(bar);
    QTRY_VERIFY_WITH_TIMEOUT(bar->value() >= 25, 2000);
    QVERIFY(bar->value() < 100);

    auto* cancel = dialog->findChild<QPushButton*>();
    QVERIFY(cancel);
    QTRY_VERIFY(cancel->isEnabled());
    QTest::mouseClick(cancel, Qt::LeftButton);

    QTRY_COMPARE(finished, 1);
    QCOMPARE(finalState, AA::AlgorithmState::Cancelled);
    QVERIFY(!UiInteractionGate::instance().isLocked());
}

void ApplyingAlgorithmServiceTest::progressHostEscCancelsWithoutDialogFocus()
{
    CadPorts::ApplyingAlgorithmService service;
    std::atomic_bool started{ false };
    registerSlowCancellableAlgorithm(service, QStringLiteral("host.esc"), started);

    QWidget parent;
    parent.show();
    AA::AlgorithmRequest request = makeRequest(QStringLiteral("host-esc"), QStringLiteral("host.esc"));
    int finished = 0;
    CadUi::AlgorithmProgressHost::submit(service, request, QStringLiteral("Host Esc"), &parent,
        [&finished](AA::AlgorithmResult) { ++finished; });
    QTRY_VERIFY(started.load());
    QVERIFY(findVisibleProgressDialog());

    // 焦点在主窗口（不是进度框）时按 Esc，应用级快捷键仍应触发取消。
    QTest::keyClick(&parent, Qt::Key_Escape);
    QTRY_COMPARE(finished, 1);
    QVERIFY(!UiInteractionGate::instance().isLocked());
    parent.hide();
}

void ApplyingAlgorithmServiceTest::progressHostBlocksMainUiAndRestores()
{
    CadPorts::ApplyingAlgorithmService service;
    std::atomic_bool started{ false };
    registerSlowCancellableAlgorithm(service, QStringLiteral("host.block"), started);

    QWidget parent;
    auto* child = new QPushButton(QStringLiteral("child"), &parent);
    Q_UNUSED(child);
    UiInteractionGate::instance().setRootWidget(&parent);

    AA::AlgorithmRequest request = makeRequest(QStringLiteral("host-block"), QStringLiteral("host.block"));
    int finished = 0;
    auto task = CadUi::AlgorithmProgressHost::submit(service, request, QStringLiteral("Host Block"), &parent,
        [&finished](AA::AlgorithmResult) { ++finished; });
    QTRY_VERIFY(started.load());
    QVERIFY(UiInteractionGate::instance().isUiBlocked());
    QVERIFY(!parent.isEnabled());

    // 进度框是独立窗口，主界面禁用期间仍必须可操作。
    ProgressDialog* dialog = findVisibleProgressDialog();
    QVERIFY(dialog);
    QVERIFY(dialog->isEnabled());

    QVERIFY(QMetaObject::invokeMethod(dialog, "taskCanceled", Qt::DirectConnection));
    QTRY_COMPARE(finished, 1);
    QVERIFY(parent.isEnabled());
    QVERIFY(!UiInteractionGate::instance().isLocked());
}

void ApplyingAlgorithmServiceTest::progressHostLogicalLockOnlyWhenPolicyFalse()
{
    CadPorts::ApplyingAlgorithmService service;
    std::atomic_bool started{ false };
    registerSlowCancellableAlgorithm(service, QStringLiteral("host.noblock"), started);

    QWidget parent;
    UiInteractionGate::instance().setRootWidget(&parent);

    AA::AlgorithmRequest request = makeRequest(QStringLiteral("host-noblock"), QStringLiteral("host.noblock"));
    int finished = 0;
    auto task = CadUi::AlgorithmProgressHost::submit(service, request, QStringLiteral("Host NoBlock"), &parent,
        [&finished](AA::AlgorithmResult) { ++finished; }, /*blockMainUi=*/false);
    QTRY_VERIFY(started.load());
    QVERIFY(UiInteractionGate::instance().isLocked());
    QVERIFY(!UiInteractionGate::instance().isUiBlocked());
    QVERIFY(parent.isEnabled());

    // 逻辑忙锁仍阻止重入。
    QString busyCode;
    auto busyTask = CadUi::AlgorithmProgressHost::submit(service,
        makeRequest(QStringLiteral("host-noblock-2"), QStringLiteral("host.noblock")),
        QStringLiteral("Second"), &parent, [&busyCode](AA::AlgorithmResult result) { busyCode = result.errorCode; });
    QVERIFY(!busyTask);
    QCOMPARE(busyCode, QStringLiteral("UiBusy"));

    QVERIFY(task);
    task->cancel();
    QTRY_COMPARE(finished, 1);
    QVERIFY(!UiInteractionGate::instance().isLocked());
}

void ApplyingAlgorithmServiceTest::cleanup()
{
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
        if (auto* dialog = qobject_cast<ProgressDialog*>(widget))
        {
            dialog->close();
            dialog->deleteLater();
        }
    }
    QCoreApplication::processEvents();
    UiInteractionGate::instance().resetForTest();
}

// 批 7 回归：文档忙标记——begin 成功才运行，结束恰好一次；关闭中拒绝且不结束。
void ApplyingAlgorithmServiceTest::documentTaskTrackerGatesSubmitAndAlwaysEnds()
{
    CadPorts::ApplyingAlgorithmService service;
    service.registerAlgorithm(QStringLiteral("x"), succeed);

    QStringList begun;
    QStringList ended;
    bool allow = true;
    service.setDocumentTaskTracker(
        [&](const QString& documentId) { begun.append(documentId); return allow; },
        [&](const QString& documentId) { ended.append(documentId); });

    AA::AlgorithmRequest req = makeRequest(QStringLiteral("track-1"), QStringLiteral("x"));
    req.documentId = QStringLiteral("A");
    int calls = 0;
    AA::AlgorithmResult got;
    service.submit(req, {}, [&](AA::AlgorithmResult result) { ++calls; got = std::move(result); });
    QTRY_COMPARE(calls, 1);
    QCOMPARE(begun, QStringList{ QStringLiteral("A") });
    QCOMPARE(ended, QStringList{ QStringLiteral("A") });   // 成功收尾

    // 文档关闭中：拒绝且不进入运行（begin 失败 → 不配对 end）。
    allow = false;
    req.taskId = QStringLiteral("track-2");
    service.submit(req, {}, [&](AA::AlgorithmResult result) { ++calls; got = std::move(result); });
    QTRY_COMPARE(calls, 2);
    QCOMPARE(got.errorCode, QStringLiteral("document_closing"));
    QCOMPARE(ended.size(), 1);

    // 无文档上下文（根路径）：不触碰跟踪器。
    allow = true;
    req.taskId = QStringLiteral("track-3");
    req.documentId.clear();
    service.submit(req, {}, [&](AA::AlgorithmResult) { ++calls; });
    QTRY_COMPARE(calls, 3);
    QCOMPARE(begun.size(), 2);   // track-1 + 被拒的 track-2
    QCOMPARE(ended.size(), 1);   // 只有成功开始的 track-1 配对了 end
}

QTEST_MAIN(ApplyingAlgorithmServiceTest)
#include "tstApplyingAlgorithmService.moc"
