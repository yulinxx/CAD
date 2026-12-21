#include <QtTest/QtTest>

#include <QSet>

#include <atomic>

#include "Algorithms/Array/ArrayAlgorithmSlice.h"
#include "Algorithms/Array/ArrayCommandController.h"
#include "Algorithms/Array/ArrayCommandInterceptor.h"
#include "commands/Commands.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"

namespace
{
    struct SceneFixture
    {
        Eg::SceneManager scene;
        LayerManager layers{ &scene };
        UndoRedoManager undo{ &scene };
        SceneEditService edit{ &scene, &undo };

        SceneFixture()
        {
            edit.setLayerManager(&layers);
        }

        Eg::AprEntity* addLine(double x = 0.0, double y = 0.0, int layerId = 0)
        {
            auto line = std::make_unique<Eg::AprLine>();
            line->setPointVector({ Ut::Vec2d(x, y), Ut::Vec2d(x + 10.0, y + 10.0) });
            line->setLayerId(layerId);
            Eg::AprEntity* inserted = Eg::SceneWriteGateway::addEntity(scene, line.get());
            if (inserted && layerId != 0)
                layers.assignEntityToLayer(inserted, layerId);
            return inserted;
        }
    };

    AA::AlgorithmRequest makeRequest(Eg::SceneManager& scene, const QJsonObject& params,
        const std::shared_ptr<Apr::ArrayInputPayload>& snapshot)
    {
        AA::AlgorithmRequest request;
        request.taskId = QStringLiteral("array-test");
        request.algorithmId = Apr::kArrayAlgorithmId;
        request.workbenchId = QStringLiteral("2D");
        request.params = params;
        request.documentRevision = static_cast<quint64>(scene.currentRevision());
        request.inputPayload = snapshot;
        return request;
    }

    std::vector<Eg::EntityId> collectEntityIds(Eg::SceneManager& scene)
    {
        std::vector<Eg::EntityId> ids;
        scene.forEachEntityId([](Eg::EntityId id, void* context) -> bool {
            static_cast<std::vector<Eg::EntityId>*>(context)->push_back(id);
            return true;
        }, &ids);
        return ids;
    }

    // 已退役的 ArrayRevisionSource 的测试替身：跟随真实场景修订号。
    class SceneRevisionSource : public AA::IDocumentRevisionSource
    {
    public:
        explicit SceneRevisionSource(Eg::SceneManager& scene) : m_scene(scene) {}
        quint64 currentRevision(const QString&) const override
        {
            return static_cast<quint64>(m_scene.currentRevision());
        }

    private:
        Eg::SceneManager& m_scene;
    };

    class StubRevisionSource : public AA::IDocumentRevisionSource
    {
    public:
        explicit StubRevisionSource(quint64 revision) : m_revision(revision) {}
        quint64 currentRevision(const QString&) const override { return m_revision; }

    private:
        quint64 m_revision = 0;
    };

    class CountingApplier : public AA::IResultApplier
    {
    public:
        int applyCalls = 0;
        int discardCalls = 0;

        AA::ApplyOutcome apply(const AA::AlgorithmResult&, const AA::ApplyContext&) override
        {
            ++applyCalls;
            return { AA::ApplyStatus::Applied, {}, {} };
        }

        void discard(const AA::AlgorithmResult&) override { ++discardCalls; }
    };
}

class ArrayAlgorithmSliceTest : public QObject
{
    Q_OBJECT

private slots:
    void realArrayAppliesOnceAndUndoRedoRestores();
    void applyRemapsCollidingAndDuplicateOutputIds();
    void asyncSuccessPreservesTypedOutput();
    void commandToTransactionEndToEnd();
    void groupsAreRebuiltPerCopyAndUndone();
    void staleRevisionDoesNotInsert();
    void emptySelectionRejected();
    void asyncPayloadAndApplyFailureAreClassified_data();
    void asyncPayloadAndApplyFailureAreClassified();
    void computeContextReportsProgressAndObservesCancellation();
};

void ArrayAlgorithmSliceTest::realArrayAppliesOnceAndUndoRedoRestores()
{
    SceneFixture fixture;
    const int sourceLayerId = fixture.layers.createLayer("ArraySource");
    QVERIFY(sourceLayerId > 0);
    Eg::AprEntity* source = fixture.addLine(0.0, 0.0, sourceLayerId);
    QVERIFY(source);
    QVERIFY(fixture.layers.getAprLayer(sourceLayerId));
    QVERIFY(fixture.layers.getAprLayer(sourceLayerId)->hasEntity(source));
    fixture.scene.selectEntity(source);

    QString errorCode;
    QString errorMessage;
    auto input = Apr::captureArraySelection(&fixture.scene, &errorCode, &errorMessage);
    QVERIFY2(input, qPrintable(errorCode));
    QVERIFY(input->sources.front().entity->group() == nullptr);
    QVERIFY(input->sources.front().entity->layer() == nullptr);
    QCOMPARE(input->sources.front().originalEntityId, source->getId());
    QCOMPARE(input->sources.front().entity->layerId(), sourceLayerId);
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));

    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 2 }, { QStringLiteral("cols"), 2 } }, input);
    const size_t revisionBeforeCompute = fixture.scene.currentRevision();
    int progressCalls = 0;
    CadPorts::ApplyingAlgorithmService::ComputeContext computeContext;
    computeContext.reportProgress = [&progressCalls](int, const QString&) { ++progressCalls; };
    const auto computed = Apr::computeArray(request, computeContext);
    QCOMPARE(computed.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(computed.payload.value(QStringLiteral("createdCount")).toInt(), 3);
    QVERIFY(progressCalls > 0);
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(fixture.scene.currentRevision(), revisionBeforeCompute);

    const size_t revisionBeforeApply = fixture.scene.currentRevision();
    Apr::ArrayResultApplier applier(&fixture.edit);
    AA::ApplyContext context;
    const auto outcome = applier.apply(computed, context);
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(fixture.scene.getEntityCount(), size_t(4));
    QCOMPARE(fixture.undo.undoCount(), size_t(1));
    QVERIFY(fixture.scene.currentRevision() > revisionBeforeApply);

    const std::vector<Eg::EntityId> insertedIds = collectEntityIds(fixture.scene);
    QCOMPARE(insertedIds.size(), size_t(4));
    const QSet<Eg::EntityId> uniqueIds(insertedIds.cbegin(), insertedIds.cend());
    QCOMPARE(uniqueIds.size(), qsizetype(4));
    QCOMPARE(source->layerId(), sourceLayerId);
    Eg::AprLayer* sourceLayer = fixture.layers.getAprLayer(sourceLayerId);
    QVERIFY(sourceLayer);
    for (Eg::EntityId id : insertedIds)
    {
        Eg::AprEntity* entity = fixture.scene.findAprEntityById(id);
        QVERIFY(entity);
        QCOMPARE(entity->layerId(), sourceLayerId);
        QVERIFY(entity->layer() == sourceLayer);
        QVERIFY(sourceLayer->hasEntity(entity));
    }

    fixture.undo.undo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(collectEntityIds(fixture.scene).size(), size_t(1));
    QCOMPARE(fixture.undo.redoCount(), size_t(1));

    fixture.undo.redo();
    const std::vector<Eg::EntityId> redoneIds = collectEntityIds(fixture.scene);
    QCOMPARE(redoneIds.size(), size_t(4));
    const QSet<Eg::EntityId> redoneUniqueIds(redoneIds.cbegin(), redoneIds.cend());
    QCOMPARE(redoneUniqueIds.size(), qsizetype(4));
    QCOMPARE(fixture.undo.undoCount(), size_t(1));

    fixture.undo.undo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(fixture.undo.undoCount(), size_t(0));
}

void ArrayAlgorithmSliceTest::applyRemapsCollidingAndDuplicateOutputIds()
{
    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    QVERIFY(source);
    const Eg::EntityId sourceId = source->getId();
    fixture.scene.selectEntity(source);
    auto input = Apr::captureArraySelection(&fixture.scene, nullptr, nullptr);
    QVERIFY(input);

    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 2 }, { QStringLiteral("cols"), 3 } }, input);
    auto computed = Apr::computeArray(request, {});
    QCOMPARE(computed.state, AA::AlgorithmState::Succeeded);
    auto output = std::dynamic_pointer_cast<Apr::ArrayOutputPayload>(computed.outputPayload);
    QVERIFY(output);
    QCOMPARE(output->entities.size(), size_t(5));
    for (const auto& entity : output->entities)
        QVERIFY(entity);

    // 预取只推进生成器且不占用场景，确保首个共享 id 不会被前面的撞号分配偶然抢走。
    const auto duplicateCandidate = fixture.edit.allocateFreeEntityId();
    QVERIFY(duplicateCandidate);
    const Eg::EntityId duplicateId = *duplicateCandidate;

    // 分别覆盖场景撞号、首次占用、批内重复和非法临时 id，全部对象都必须保留。
    output->entities[0]->id = sourceId;
    output->entities[1]->id = duplicateId;
    output->entities[2]->id = duplicateId;
    output->entities[3]->id = -1;

    Apr::ArrayResultApplier applier(&fixture.edit);
    const auto outcome = applier.apply(computed, {});
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(fixture.scene.getEntityCount(), size_t(6));
    const auto ids = collectEntityIds(fixture.scene);
    const QSet<Eg::EntityId> uniqueIds(ids.cbegin(), ids.cend());
    QCOMPARE(uniqueIds.size(), qsizetype(6));
    QVERIFY(fixture.scene.findAprEntityById(sourceId) == source);
    QVERIFY(fixture.scene.findAprEntityById(duplicateId) != nullptr);

    fixture.undo.undo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    fixture.undo.redo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(6));
    const auto redoneIds = collectEntityIds(fixture.scene);
    const QSet<Eg::EntityId> redoneUniqueIds(redoneIds.cbegin(), redoneIds.cend());
    QCOMPARE(redoneUniqueIds.size(), qsizetype(6));
}

void ArrayAlgorithmSliceTest::asyncSuccessPreservesTypedOutput()
{
    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    QVERIFY(source);
    fixture.scene.selectEntity(source);
    auto input = Apr::captureArraySelection(&fixture.scene, nullptr, nullptr);
    QVERIFY(input);

    class InspectingApplier : public AA::IResultApplier
    {
    public:
        explicit InspectingApplier(SceneEditService* edit) : arrayApplier(edit) {}
        int applyCalls = 0;
        int discardCalls = 0;
        bool typedOutputReceived = false;
        size_t outputEntityCount = 0;
        Apr::ArrayResultApplier arrayApplier;

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override
        {
            ++applyCalls;
            const auto output = std::dynamic_pointer_cast<Apr::ArrayOutputPayload>(result.outputPayload);
            typedOutputReceived = static_cast<bool>(output);
            if (output)
                outputEntityCount = output->entities.size();
            return arrayApplier.apply(result, context);
        }

        void discard(const AA::AlgorithmResult& result) override
        {
            ++discardCalls;
            arrayApplier.discard(result);
        }
    };

    InspectingApplier applier(&fixture.edit);
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(Apr::kArrayAlgorithmId, &Apr::computeArray);
    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 2 }, { QStringLiteral("cols"), 2 } }, input);

    int finished = 0;
    AA::AlgorithmResult finalResult;
    service.submit(request, {}, [&](AA::AlgorithmResult result) {
        ++finished;
        finalResult = std::move(result);
    });
    QTRY_COMPARE(finished, 1);
    QCOMPARE(finalResult.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(applier.applyCalls, 1);
    QCOMPARE(applier.discardCalls, 0);
    QVERIFY(applier.typedOutputReceived);
    QCOMPARE(applier.outputEntityCount, size_t(3));
    QCOMPARE(fixture.scene.getEntityCount(), size_t(4));
    QCOMPARE(fixture.undo.undoCount(), size_t(1));
}

void ArrayAlgorithmSliceTest::commandToTransactionEndToEnd()
{
    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    QVERIFY(source);
    const Eg::EntityId originalSourceId = source->getId();
    fixture.scene.selectEntity(source);

    CadPorts::ApplyingAlgorithmService service;
    QStringList observedEntityIds;
    Apr::ArrayResultApplier applier(&fixture.edit);
    SceneRevisionSource revision(fixture.scene);
    service.setResultApplier(Apr::kArrayAlgorithmId, &applier);
    service.setDocumentRevisionSource(Apr::kArrayAlgorithmId, &revision);

    Apr::ArrayCommandController controller(&service, &fixture.scene);
    // 控制器构造会注册默认计算；观测包装必须在其后安装，避免被默认实现覆盖。
    service.registerAlgorithm(Apr::kArrayAlgorithmId,
        [&observedEntityIds](const AA::AlgorithmRequest& request,
            const CadPorts::ApplyingAlgorithmService::ComputeContext& context) {
            observedEntityIds = request.inputEntityIds;
            return Apr::computeArray(request, context);
        });
    int finished = 0;
    controller.setStatusSink(&controller, [&finished](const QString&, bool error) {
        if (!error)
            ++finished;
    });
    Apr::Commands commands;
    Apr::ArrayCommandInterceptor interceptor;
    interceptor.setEnabled(true);
    interceptor.setSubmit([&controller](const QJsonObject& params) {
        controller.submit(params);
    });
    commands.setArrayHook([&interceptor](const QString& commandId, const QVariantMap& params) {
        return interceptor.dispatch(commandId, params);
    });

    commands.invokeWithArgs(QStringLiteral("algo.array"), {
        { QStringLiteral("rows"), 2 },
        { QStringLiteral("cols"), 3 }
    });
    QTRY_COMPARE(fixture.scene.getEntityCount(), size_t(6));
    QCOMPARE(finished, 1);
    QCOMPARE(observedEntityIds.size(), qsizetype(1));
    QCOMPARE(observedEntityIds.front(), QString::number(originalSourceId));
    QCOMPARE(fixture.undo.undoCount(), size_t(1));

    fixture.undo.undo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(fixture.undo.redoCount(), size_t(1));
}

void ArrayAlgorithmSliceTest::groupsAreRebuiltPerCopyAndUndone()
{
    SceneFixture fixture;
    Eg::AprEntity* first = fixture.addLine();
    Eg::AprEntity* second = fixture.addLine(20.0, 0.0);
    Eg::AprEntity* ungrouped = fixture.addLine(40.0, 0.0);
    QVERIFY(first && second && ungrouped);
    Eg::AprGroup* firstGroup = fixture.scene.groupManager().createGroup({ first }, "First");
    Eg::AprGroup* secondGroup = fixture.scene.groupManager().createGroup({ second }, "Second");
    QVERIFY(firstGroup && secondGroup);
    const std::vector<Eg::IEntity*> selected{ first, second, ungrouped };
    fixture.scene.selectEntities(selected);

    auto input = Apr::captureArraySelection(&fixture.scene, nullptr, nullptr);
    QVERIFY(input);
    QCOMPARE(input->sources.size(), size_t(3));
    for (const Apr::ArraySource& source : input->sources)
        QVERIFY(source.entity->group() == nullptr);
    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 2 }, { QStringLiteral("cols"), 2 } }, input);
    const auto computed = Apr::computeArray(request, {});
    QCOMPARE(computed.state, AA::AlgorithmState::Succeeded);
    QCOMPARE(computed.payload.value(QStringLiteral("createdCount")).toInt(), 9);

    Apr::ArrayResultApplier applier(&fixture.edit);
    QCOMPARE(applier.apply(computed, {}).status, AA::ApplyStatus::Applied);
    QCOMPARE(fixture.scene.getEntityCount(), size_t(12));
    QCOMPARE(fixture.scene.groupManager().groupCount(), size_t(8));
    QCOMPARE(fixture.undo.undoCount(), size_t(1));

    int groupedCopies = 0;
    int ungroupedCopies = 0;
    int firstNamedGroups = 0;
    int secondNamedGroups = 0;
    QSet<Eg::AprGroup*> copyGroups;
    const QSet<Eg::EntityId> sourceIds{ first->getId(), second->getId(), ungrouped->getId() };
    for (Eg::EntityId id : collectEntityIds(fixture.scene))
    {
        if (sourceIds.contains(id))
            continue;
        Eg::AprEntity* entity = fixture.scene.findAprEntityById(id);
        QVERIFY(entity);
        Eg::AprGroup* group = entity->group();
        if (!group)
        {
            ++ungroupedCopies;
            continue;
        }
        ++groupedCopies;
        QVERIFY(group != firstGroup && group != secondGroup);
        QCOMPARE(group->entityCount(), size_t(1));
        QVERIFY(group->entities().front() == entity);
        copyGroups.insert(group);
        if (group->nameStr() == "First_copy")
            ++firstNamedGroups;
        if (group->nameStr() == "Second_copy")
            ++secondNamedGroups;
    }
    QCOMPARE(groupedCopies, 6);
    QCOMPARE(ungroupedCopies, 3);
    QCOMPARE(copyGroups.size(), qsizetype(6));
    QCOMPARE(firstNamedGroups, 3);
    QCOMPARE(secondNamedGroups, 3);
    QCOMPARE(firstGroup->entityCount(), size_t(1));
    QCOMPARE(secondGroup->entityCount(), size_t(1));

    fixture.undo.undo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(3));
    QCOMPARE(fixture.scene.groupManager().groupCount(), size_t(2));

    fixture.undo.redo();
    QCOMPARE(fixture.scene.getEntityCount(), size_t(12));
    QCOMPARE(fixture.scene.groupManager().groupCount(), size_t(8));
}

void ArrayAlgorithmSliceTest::staleRevisionDoesNotInsert()
{
    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    fixture.scene.selectEntity(source);
    auto input = Apr::captureArraySelection(&fixture.scene, nullptr, nullptr);
    QVERIFY(input);

    CountingApplier otherApplier;
    StubRevisionSource otherRevision(static_cast<quint64>(fixture.scene.currentRevision()) + 1);
    CadPorts::ApplyingAlgorithmService service(&otherApplier);
    Apr::ArrayResultApplier applier(&fixture.edit);
    SceneRevisionSource revision(fixture.scene);
    service.setDocumentRevisionSource(&otherRevision);
    service.setResultApplier(Apr::kArrayAlgorithmId, &applier);
    service.setDocumentRevisionSource(Apr::kArrayAlgorithmId, &revision);
    service.registerAlgorithm(Apr::kArrayAlgorithmId, &Apr::computeArray);

    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 2 }, { QStringLiteral("cols"), 2 } }, input);
    request.documentRevision += 1;

    int finished = 0;
    AA::AlgorithmResult result;
    service.submit(request, {}, [&](AA::AlgorithmResult value) {
        ++finished;
        result = std::move(value);
    });
    QTRY_COMPARE(finished, 1);
    QCOMPARE(result.state, AA::AlgorithmState::Failed);
    QCOMPARE(result.errorCode, QStringLiteral("stale"));
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(fixture.undo.undoCount(), size_t(0));
}

void ArrayAlgorithmSliceTest::emptySelectionRejected()
{
    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    QVERIFY(source);
    fixture.scene.selectEntity(source);
    fixture.scene.clearSelection();

    QString code;
    QString message;
    QVERIFY(!Apr::captureArraySelection(&fixture.scene, &code, &message));
    QCOMPARE(code, QStringLiteral("no_selection"));
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
}

void ArrayAlgorithmSliceTest::asyncPayloadAndApplyFailureAreClassified_data()
{
    QTest::addColumn<int>("statusValue");
    QTest::addColumn<QString>("errorCode");
    QTest::newRow("rejected") << static_cast<int>(AA::ApplyStatus::Rejected)
                              << QStringLiteral("rejected_for_test");
    QTest::newRow("failed") << static_cast<int>(AA::ApplyStatus::Failed)
                            << QStringLiteral("failed_for_test");
}

void ArrayAlgorithmSliceTest::asyncPayloadAndApplyFailureAreClassified()
{
    QFETCH(int, statusValue);
    QFETCH(QString, errorCode);
    const auto status = static_cast<AA::ApplyStatus>(statusValue);

    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    fixture.scene.selectEntity(source);
    auto input = Apr::captureArraySelection(&fixture.scene, nullptr, nullptr);
    QVERIFY(input);

    class FailureApplier : public AA::IResultApplier
    {
    public:
        FailureApplier(AA::ApplyStatus status, QString code)
            : status(status), code(std::move(code)) {}
        int applyCalls = 0;
        int discardCalls = 0;
        AA::ApplyStatus status;
        QString code;

        AA::ApplyOutcome apply(const AA::AlgorithmResult&, const AA::ApplyContext&) override
        {
            ++applyCalls;
            return { status, code, {} };
        }
        void discard(const AA::AlgorithmResult& result) override
        {
            ++discardCalls;
            const auto output = std::dynamic_pointer_cast<Apr::ArrayOutputPayload>(result.outputPayload);
            QVERIFY(output);
            output->entities.clear();
        }
    };

    FailureApplier applier(status, errorCode);
    CadPorts::ApplyingAlgorithmService service(&applier);
    service.registerAlgorithm(Apr::kArrayAlgorithmId, &Apr::computeArray);
    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 2 }, { QStringLiteral("cols"), 2 } }, input);

    int finished = 0;
    AA::AlgorithmResult result;
    service.submit(request, {}, [&](AA::AlgorithmResult value) {
        ++finished;
        result = std::move(value);
    });
    QTRY_COMPARE(finished, 1);
    QCOMPARE(applier.applyCalls, 1);
    QCOMPARE(result.state, AA::AlgorithmState::Failed);
    QCOMPARE(result.errorCode, errorCode);
    QCOMPARE(applier.discardCalls, 1);
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(fixture.undo.undoCount(), size_t(0));
}

void ArrayAlgorithmSliceTest::computeContextReportsProgressAndObservesCancellation()
{
    SceneFixture fixture;
    Eg::AprEntity* source = fixture.addLine();
    fixture.scene.selectEntity(source);
    auto input = Apr::captureArraySelection(&fixture.scene, nullptr, nullptr);
    QVERIFY(input);
    AA::AlgorithmRequest request = makeRequest(fixture.scene,
        { { QStringLiteral("rows"), 8 }, { QStringLiteral("cols"), 8 } }, input);

    std::atomic_bool cancelled{ false };
    std::atomic_bool cancellationObserved{ false };
    int progressCalls = 0;
    CadPorts::ApplyingAlgorithmService::ComputeContext context;
    context.cancelRequested = [&]() {
        if (cancelled.load(std::memory_order_acquire))
        {
            cancellationObserved.store(true, std::memory_order_release);
            return true;
        }
        return false;
    };
    context.reportProgress = [&](int, const QString&) {
        ++progressCalls;
        cancelled.store(true, std::memory_order_release);
    };

    const auto result = Apr::computeArray(request, context);
    QCOMPARE(result.state, AA::AlgorithmState::Cancelled);
    QCOMPARE(result.errorCode, QStringLiteral("cancelled"));
    QVERIFY(progressCalls >= 1);
    QVERIFY(cancellationObserved.load(std::memory_order_acquire));
    QCOMPARE(fixture.scene.getEntityCount(), size_t(1));
    QCOMPARE(fixture.undo.undoCount(), size_t(0));
}

QTEST_MAIN(ArrayAlgorithmSliceTest)
#include "tstArrayAlgorithmSlice.moc"
