#include <QtTest>

#include <memory>
#include <vector>

#include "Algorithms/AlgorithmSnapshot2D.h"
#include "Algorithms/Fill/FillAlgorithmSlice.h"
#include "Algorithms/Fill/FillResultApplier.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"

class TstFillAlgorithm : public QObject
{
    Q_OBJECT

private slots:
    void lineFillComputesHatchLines();
    void colorFillComputesRegions();
    void lineFillApplierWritesOneUndoStep();
};

// 场景 + 一个 20x20 方框（选中），返回快照与源 id。
namespace
{
struct FillFixture
{
    FillFixture()
    {
        undo = std::make_unique<UndoRedoManager>(&scene);
        edit = std::make_unique<SceneEditService>(&scene, undo.get());
        layers = std::make_unique<LayerManager>(&scene);
        edit->setLayerManager(layers.get());
        layerEdit = std::make_unique<LayerEditService>(layers.get(), undo.get(), &scene);

        auto square = std::make_unique<Eg::AprPolygon>();
        square->setVertices({ { 0, 0 }, { 20, 0 }, { 20, 20 }, { 0, 20 } });
        source = square.get();
        std::vector<std::unique_ptr<Eg::AprEntity>> batch;
        batch.push_back(std::move(square));
        Eg::SceneWriteGateway::addEntities(scene, std::move(batch));
        scene.selectEntity(source);
    }

    bool capture(Apr::ComputeSnapshot2D& snapshot)
    {
        QString error;
        return Apr::captureComputeSnapshot2D(&scene, { source }, snapshot, error);
    }

    Eg::SceneManager scene;
    std::unique_ptr<UndoRedoManager> undo;
    std::unique_ptr<SceneEditService> edit;
    std::unique_ptr<LayerManager> layers;
    std::unique_ptr<LayerEditService> layerEdit;
    Eg::AprEntity* source = nullptr;
};
} // namespace

void TstFillAlgorithm::lineFillComputesHatchLines()
{
    FillFixture fixture;
    Apr::ComputeSnapshot2D snapshot;
    QVERIFY(fixture.capture(snapshot));

    auto payload = std::make_shared<Apr::FillInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->params.style = ::FillStyle::LineFill;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("fill-1");
    request.algorithmId = Apr::kFillAlgorithmId;
    request.inputPayload = payload;

    const AA::AlgorithmResult result =
        Apr::computeFill(request, CadUi::AlgorithmComputeContext{});
    QCOMPARE(result.state, AA::AlgorithmState::Succeeded);
    const auto output = std::dynamic_pointer_cast<Apr::FillOutputPayload>(result.outputPayload);
    QVERIFY(output);
    QVERIFY(!output->hatchLines.empty());  // 方框内应产生多条扫描线
}

void TstFillAlgorithm::colorFillComputesRegions()
{
    FillFixture fixture;
    Apr::ComputeSnapshot2D snapshot;
    QVERIFY(fixture.capture(snapshot));

    auto payload = std::make_shared<Apr::FillInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->params.style = ::FillStyle::ColorFill;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("fill-2");
    request.inputPayload = payload;

    const AA::AlgorithmResult result =
        Apr::computeFill(request, CadUi::AlgorithmComputeContext{});
    QCOMPARE(result.state, AA::AlgorithmState::Succeeded);
    const auto output = std::dynamic_pointer_cast<Apr::FillOutputPayload>(result.outputPayload);
    QVERIFY(output);
    QVERIFY(!output->regions.empty());  // 方框内应产生填充区域
}

void TstFillAlgorithm::lineFillApplierWritesOneUndoStep()
{
    FillFixture fixture;
    Apr::FillResultApplier applier(
        [&fixture](const QString&, SceneEditService*& edit, LayerManager*& layers, LayerEditService*& layerEdit) {
            edit = fixture.edit.get();
            layers = fixture.layers.get();
            layerEdit = fixture.layerEdit.get();
            return edit != nullptr;
        });

    auto output = std::make_shared<Apr::FillOutputPayload>();
    output->params.style = ::FillStyle::LineFill;
    output->sourceIds = { fixture.source->id };
    output->hatchLines = { { { 0, 5 }, { 20, 5 } }, { { 0, 10 }, { 20, 10 } } };

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    result.outputPayload = output;

    AA::ApplyContext context;
    context.workbenchId = QStringLiteral("2D");
    context.sourceCommandId = QStringLiteral("fill.line");
    const std::size_t before = fixture.scene.getEntityCount();
    const std::size_t undoBefore = fixture.undo->undoCount();

    const AA::ApplyOutcome outcome = applier.apply(result, context);
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QVERIFY(fixture.scene.getEntityCount() > before);      // 填充线已落场景
    QVERIFY(fixture.undo->undoCount() > undoBefore);

    // 一次撤销必须整体回退（写入被整场景快照记录包住，不留残余）。
    fixture.undo->undo();
    QCOMPARE(fixture.scene.getEntityCount(), before);
}

QTEST_MAIN(TstFillAlgorithm)
#include "tstFillAlgorithm.moc"
