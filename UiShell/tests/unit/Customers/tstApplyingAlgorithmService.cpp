#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QJsonObject>

#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Contract/IDocumentRevisionSource.h"
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "../../../customers/_compat/CadPortsAliases.h"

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
};

void ApplyingAlgorithmServiceTest::submitToApplyClosedLoop()
{
    RecordingApplier applier;
    Apr::ApplyingAlgorithmService service(&applier);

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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), succeed);
    int calls = 0;
    service.submit(makeRequest(QString(), QStringLiteral("x")), {}, [&](AA::AlgorithmResult){ ++calls; });
    QTRY_COMPARE(calls, 1);
    QCOMPARE(applier.applyCalls, 0);
}

void ApplyingAlgorithmServiceTest::rejectsDuplicateTaskIdWhileActive()
{
    RecordingApplier applier;
    Apr::ApplyingAlgorithmService service(&applier);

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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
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
    Apr::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("typed"),
        [](const AA::AlgorithmRequest& request, const Apr::ApplyingAlgorithmService::ComputeContext&) {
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

QTEST_MAIN(ApplyingAlgorithmServiceTest)
#include "tstApplyingAlgorithmService.moc"
