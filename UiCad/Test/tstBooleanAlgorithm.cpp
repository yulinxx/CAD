#include <QtTest>

#include <memory>
#include <vector>

#include "Algorithms/AlgorithmSnapshot2D.h"
#include "Algorithms/Boolean/BooleanAlgorithmSlice.h"
#include "DrawnEntity2DResultApplier.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"

class TstBooleanAlgorithm : public QObject
{
    Q_OBJECT

private slots:
    void unionsOverlappingPolygonsIntoPureValues();
};

// 纯计算：对快照克隆做布尔，产出纯值批次；keepOriginal=false 时附带删除源 id。
void TstBooleanAlgorithm::unionsOverlappingPolygonsIntoPureValues()
{
    Eg::SceneManager scene;
    std::vector<std::unique_ptr<Eg::AprEntity>> batch;
    std::vector<Eg::AprEntity*> sources;
    for (double x : { 0.0, 5.0 })
    {
        auto square = std::make_unique<Eg::AprPolygon>();
        square->setVertices({ { x, 0 }, { x + 10, 0 }, { x + 10, 10 }, { x, 10 } });
        sources.push_back(square.get());
        batch.push_back(std::move(square));
    }
    Eg::SceneWriteGateway::addEntities(scene, std::move(batch));

    Apr::ComputeSnapshot2D snapshot;
    QString snapshotError;
    QVERIFY2(Apr::captureComputeSnapshot2D(&scene, sources, snapshot, snapshotError),
        qPrintable(snapshotError));
    QCOMPARE(snapshot.sourceIds.size(), size_t(2));

    auto payload = std::make_shared<Apr::BooleanInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->op = static_cast<int>(Eg::EBooleanOp::Union);
    payload->keepOriginal = false;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("bool-1");
    request.algorithmId = Apr::kBooleanAlgorithmId;
    request.inputPayload = payload;

    const AA::AlgorithmResult result = Apr::computeBoolean(request);
    QCOMPARE(result.state, AA::AlgorithmState::Succeeded);
    const auto output = std::dynamic_pointer_cast<CadPorts::Entity2DBatchPayload>(result.outputPayload);
    QVERIFY(output);
    QVERIFY(!output->entities.empty());
    QCOMPARE(output->removeEntityIds.size(), size_t(2));  // 替换源图元
    for (const AA::Entity2DValue& value : output->entities)
        QVERIFY(!value.kind.isEmpty());
}

QTEST_MAIN(TstBooleanAlgorithm)
#include "tstBooleanAlgorithm.moc"
