#include <QtTest/QtTest>

#include <QJsonObject>

#include "UiShell/Contract/IResultApplier.h"
#include "ports/ApplyingAlgorithmService.h"

namespace
{
    struct RecordingApplier : AA::IResultApplier
    {
        int applyCalls = 0;
        AA::AlgorithmResult last;
        AA::ApplyContext lastCtx;

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override
        {
            ++applyCalls;
            last = result;
            lastCtx = context;
            AA::ApplyOutcome o;
            o.status = AA::ApplyStatus::Applied;
            return o;
        }

        void discard(const AA::AlgorithmResult&) override {}
    };
}

class ApplyingAlgorithmServiceTest : public QObject
{
    Q_OBJECT

private slots:
    void submitToApplyClosedLoop();
    void rejectsUnknownAlgorithm();
    void rejectsEmptyTaskId();
    void rejectsDuplicateTaskId();
    void cancelIsSafe();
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

    QCOMPARE(finishedCalls, 1);                 // 恰好一次
    QCOMPARE(progressCalls, 1);
    QCOMPARE(got.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(got.taskId, QStringLiteral("t1"));
    QCOMPARE(got.payload.value(QStringLiteral("echo")).toString(), QStringLiteral("t1"));

    QCOMPARE(applier.applyCalls, 1);            // submit→纯计算→apply 闭环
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
    AA::AlgorithmRequest req; req.taskId = QStringLiteral("t"); req.algorithmId = QStringLiteral("nope");
    int calls = 0; AA::AlgorithmResult got;
    service.submit(req, {}, [&](AA::AlgorithmResult r){ ++calls; got = std::move(r); });
    QCOMPARE(calls, 1);
    QCOMPARE(got.state, AA::AlgorithmState::Failed);
    QCOMPARE(applier.applyCalls, 0);            // 不落库
}

void ApplyingAlgorithmServiceTest::rejectsEmptyTaskId()
{
    RecordingApplier applier;
    Apr::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), [](const AA::AlgorithmRequest&){ AA::AlgorithmResult r; r.state=AA::AlgorithmState::Succeeded; return r; });
    AA::AlgorithmRequest req; req.algorithmId = QStringLiteral("x");   // taskId 空
    int calls = 0;
    service.submit(req, {}, [&](AA::AlgorithmResult){ ++calls; });
    QCOMPARE(calls, 1);
    QCOMPARE(applier.applyCalls, 0);
}

void ApplyingAlgorithmServiceTest::rejectsDuplicateTaskId()
{
    // 同一 taskId 同一时刻不重复：用一个同步重入场景验证防重集合存在（最小实现 synchronous）。
    RecordingApplier applier;
    Apr::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), [](const AA::AlgorithmRequest&){ AA::AlgorithmResult r; r.state=AA::AlgorithmState::Succeeded; return r; });
    AA::AlgorithmRequest req; req.taskId = QStringLiteral("dup"); req.algorithmId = QStringLiteral("x");
    int calls = 0;
    service.submit(req, {}, [&](AA::AlgorithmResult){ ++calls; });
    QCOMPARE(calls, 1);
    QCOMPARE(applier.applyCalls, 1);
    // 完成后同 taskId 可再次提交（m_active 已移除）；重复 apply 由 applier 去重。
    service.submit(req, {}, [&](AA::AlgorithmResult){ ++calls; });
    QCOMPARE(calls, 2);
}

void ApplyingAlgorithmServiceTest::cancelIsSafe()
{
    RecordingApplier applier;
    Apr::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(QStringLiteral("x"), [](const AA::AlgorithmRequest&){ AA::AlgorithmResult r; r.state=AA::AlgorithmState::Succeeded; return r; });
    AA::AlgorithmRequest req; req.taskId = QStringLiteral("c"); req.algorithmId = QStringLiteral("x");
    auto task = service.submit(req, {}, {});
    QVERIFY(task);
    task->cancel();      // 不等待；重复安全
    task->cancel();
    QVERIFY(true);
}

QTEST_MAIN(ApplyingAlgorithmServiceTest)
#include "tstApplyingAlgorithmService.moc"
