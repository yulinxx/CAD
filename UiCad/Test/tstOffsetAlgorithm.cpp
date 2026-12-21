#include <QtTest>

#include <memory>
#include <vector>

#include "Algorithms/AlgorithmSnapshot2D.h"
#include "Algorithms/Offset/OffsetAlgorithmSlice.h"
#include "DrawnEntity2DResultApplier.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"

class TstOffsetAlgorithm : public QObject
{
    Q_OBJECT

private slots:
    void offsetsSnapshotPolygonIntoPureValues();
};

// 纯计算：对快照克隆做偏移，产出纯值批次；keepOriginal=false 时附带删除源 id。
void TstOffsetAlgorithm::offsetsSnapshotPolygonIntoPureValues()
{
    Eg::SceneManager scene;
    auto square = std::make_unique<Eg::AprPolygon>();
    square->setVertices({ { 0, 0 }, { 20, 0 }, { 20, 20 }, { 0, 20 } });
    std::vector<Eg::AprEntity*> sources{ square.get() };
    std::vector<std::unique_ptr<Eg::AprEntity>> batch;
    batch.push_back(std::move(square));
    Eg::SceneWriteGateway::addEntities(scene, std::move(batch));

    Apr::ComputeSnapshot2D snapshot;
    QString snapshotError;
    QVERIFY2(Apr::captureComputeSnapshot2D(&scene, sources, snapshot, snapshotError),
        qPrintable(snapshotError));
    QCOMPARE(snapshot.sourceIds.size(), size_t(1));

    auto payload = std::make_shared<Apr::OffsetInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->params =
        Eg::OffsetParameters(Eg::OffsetType::Outset, 2.0, Eg::JoinType::Round, 2.0, 0.25, false);

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("off-1");
    request.algorithmId = Apr::kOffsetAlgorithmId;
    request.inputPayload = payload;

    const AA::AlgorithmResult result = Apr::computeOffset(request, CadUi::AlgorithmComputeContext{});
    QCOMPARE(result.state, AA::AlgorithmState::Succeeded);
    const auto output = std::dynamic_pointer_cast<CadPorts::Entity2DBatchPayload>(result.outputPayload);
    QVERIFY(output);
    QVERIFY(!output->entities.empty());
    QCOMPARE(output->removeEntityIds.size(), size_t(1));  // keepOriginal=false：替换源图元
}

QTEST_MAIN(TstOffsetAlgorithm)
#include "tstOffsetAlgorithm.moc"
