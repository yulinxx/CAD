#include <QtTest>

#include <QJsonArray>
#include <QJsonObject>

#include "Algorithms/TestGenerate/TestGenerateAlgorithmSlice.h"
#include "DrawnEntity2DResultApplier.h"

class TstTestGenerateAlgorithm : public QObject
{
    Q_OBJECT

private slots:
    void generatesPolygonBatch();
    void respectsCountParameter();
};

// 纯计算：产出一批多边形纯值（无场景/无指针），字段可被 applier 自建实体。
void TstTestGenerateAlgorithm::generatesPolygonBatch()
{
    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("tg-1");
    request.algorithmId = Apr::kTestGenerateAlgorithmId;

    const AA::AlgorithmResult result = Apr::computeTestGenerate(request);
    QCOMPARE(result.state, AA::AlgorithmState::Succeeded);
    const auto payload = std::dynamic_pointer_cast<CadPorts::Entity2DBatchPayload>(result.outputPayload);
    QVERIFY(payload);
    QVERIFY(!payload->entities.empty());
    for (const AA::Entity2DValue& value : payload->entities)
    {
        QCOMPARE(value.kind, QStringLiteral("polygon"));
        QVERIFY(value.fields.value(QStringLiteral("vertices")).toArray().size() >= 3);
    }
    QCOMPARE(result.payload.value(QStringLiteral("createdCount")).toInt(),
        static_cast<int>(payload->entities.size()));
}

void TstTestGenerateAlgorithm::respectsCountParameter()
{
    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("tg-2");
    request.params = QJsonObject{ { QStringLiteral("count"), 3 } };

    const AA::AlgorithmResult result = Apr::computeTestGenerate(request);
    const auto payload = std::dynamic_pointer_cast<CadPorts::Entity2DBatchPayload>(result.outputPayload);
    QVERIFY(payload);
    QVERIFY(!payload->entities.empty());
    QVERIFY(payload->entities.size() <= 3);
}

QTEST_MAIN(TstTestGenerateAlgorithm)
#include "tstTestGenerateAlgorithm.moc"
