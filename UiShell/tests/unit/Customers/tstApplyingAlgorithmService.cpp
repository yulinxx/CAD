#include <QtTest/QtTest>

#include <QHash>
#include <QThread>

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
    void applyFailureNotSwallowedAndDiscard();
    void duplicateApplyRejectedNotReapplied();
    void staleRevisionNotApplied();
    void typedPayloadSurvivesWorkerThread();
    void documentResolversPickPerDocumentTargets();
    void progressHostShowsDialogCancelsAndUnlocks();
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

void ApplyingAlgorithmServiceTest::typedPayloadSurvivesWorkerThread()
{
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
    service.setDocumentApplierResolver([&appliers](const QString& documentId) {
        return appliers.value(documentId, nullptr);
    });
    QHash<QString, quint64> revisions{ { QStringLiteral("A"), 7 }, { QStringLiteral("B"), 9 } };
    service.setDocumentRevisionResolver([&revisions](const QString& documentId) {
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

QTEST_MAIN(ApplyingAlgorithmServiceTest)
#include "tstApplyingAlgorithmService.moc"
