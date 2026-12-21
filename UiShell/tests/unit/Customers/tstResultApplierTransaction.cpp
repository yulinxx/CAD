/**
 * @file tstResultApplierTransaction.cpp
 * @brief 算法结果落库的原子事务/回滚回归（4e）。
 *
 * 覆盖：
 *  - 2D：单图元/多图元提交都只压一条撤销记录；
 *  - 2D：批次中任一空图元 → 整批拒绝，场景与撤销栈零残留；
 *  - 2D：提交图元与场景撞号时重新分配 ID，不把整批提交判失败；
 *  - 3D：删除选中成功时一条撤销、可整体撤销/重做；
 *  - 3D：空选择/锁定选择整批拒绝，场景与撤销栈不变；
 *  - 3D：无可用撤销时 undo 返回 Rejected，不假装成功。
 */

#include <QtTest/QtTest>

#include <memory>
#include <vector>

#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"

#include "Engine3D/AprEntity/AprMeshEntity.h"
#include "Engine3D/Edit/SceneWriteGateway3D.h"
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"

#ifdef BUILD_UI3D
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#endif

#include "UiShell/Contract/IResultApplier.h"
#include "../../../../UiCad/ports/DeleteSelected3DResultApplier.h"
#include "../../../../UiCad/ports/DrawnEntity2DResultApplier.h"
#include "../../../../UiCad/ports/SceneCommand3DResultApplier.h"

namespace
{
    std::unique_ptr<Eg::AprLine> makeLine(double x0, double y0, double x1, double y1)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(x0, y0), Ut::Vec2d(x1, y1) });
        return line;
    }

    AA::ApplyContext context(const char* commandId)
    {
        AA::ApplyContext ctx;
        ctx.workbenchId = QStringLiteral("2D");
        ctx.sourceCommandId = QString::fromUtf8(commandId);
        return ctx;
    }

#ifdef BUILD_UI3D
    Eg::AprMeshEntity* addMesh(Eg::SceneManager3D& scene, const char* name, bool locked = false)
    {
        auto mesh = std::make_unique<Eg::AprMeshEntity>(name);
        mesh->vertices = {
            { 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f }
        };
        mesh->normals = mesh->vertices;
        mesh->setLocked(locked);
        Eg::AprMeshEntity* raw = mesh.get();
        Eg::SceneWriteGateway3D::addEntity(scene, std::move(mesh));
        return raw;
    }
#endif
}  // namespace

class ResultApplierTransactionTest : public QObject
{
    Q_OBJECT

private slots:
    void singleEntityIsOneUndoStep();
    void multipleEntitiesAreOneUndoStep();
    void nullEntityRejectsWholeBatch();
    void occupiedIdIsRemappedNotRejected();
    void payloadRemovalsAndAddsAreOneUndoStep();
    void payloadMissingRemovalRejectsWholeBatch();

#ifdef BUILD_UI3D
    void deleteSelectedIsOneUndoStep();
    void deleteWithoutSelectionIsRejected();
    void deleteLockedSelectionIsRejected();
    void undoCommandRejectsWhenNothingToUndo();
    void selectAllAndClearAreApplied();
#endif
};

// 4g 批 2：服务路径的 payload（新增 + 删除源图元）在同一事务内一次落库。
void ResultApplierTransactionTest::payloadRemovalsAndAddsAreOneUndoStep()
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);
    CadPorts::DrawnEntity2DResultApplier applier(&edit);

    std::vector<std::unique_ptr<Eg::AprEntity>> batch;
    batch.push_back(makeLine(0.0, 0.0, 10.0, 0.0));
    batch.push_back(makeLine(0.0, 5.0, 10.0, 5.0));
    std::vector<Eg::EntityId> sourceIds;
    for (auto& entity : batch)
        sourceIds.push_back(entity->id);
    Eg::SceneWriteGateway::addEntities(scene, std::move(batch));
    QCOMPARE(scene.getAllEntities().size(), size_t(2));

    auto payload = std::make_shared<CadPorts::Entity2DBatchPayload>();
    auto replacement = makeLine(-5.0, -5.0, 20.0, 20.0);
    payload->entities.push_back(CadPorts::AprEntitySubmission::fromEntity(*replacement));
    for (Eg::EntityId id : sourceIds)
        payload->removeEntityIds.push_back(static_cast<qint64>(id));

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    result.outputPayload = payload;

    const AA::ApplyOutcome outcome = applier.apply(result, context("boolean.union"));
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.getAllEntities().size(), size_t(1));   // 2 删 1 增
    QCOMPARE(undo.undoCount(), size_t(1));                // 一条撤销

    undo.undo();
    QCOMPARE(scene.getAllEntities().size(), size_t(2));
    undo.redo();
    QCOMPARE(scene.getAllEntities().size(), size_t(1));
}

// 源图元在提交与落库之间消失：整批拒绝，场景与撤销栈零改动。
void ResultApplierTransactionTest::payloadMissingRemovalRejectsWholeBatch()
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);
    CadPorts::DrawnEntity2DResultApplier applier(&edit);

    auto payload = std::make_shared<CadPorts::Entity2DBatchPayload>();
    auto line = makeLine(0.0, 0.0, 10.0, 0.0);
    payload->entities.push_back(CadPorts::AprEntitySubmission::fromEntity(*line));
    payload->removeEntityIds.push_back(12345);            // 场景中不存在

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    result.outputPayload = payload;

    const AA::ApplyOutcome outcome = applier.apply(result, context("boolean.union"));
    QCOMPARE(outcome.status, AA::ApplyStatus::Rejected);
    QCOMPARE(scene.getAllEntities().size(), size_t(0));
    QCOMPARE(undo.undoCount(), size_t(0));
}

void ResultApplierTransactionTest::singleEntityIsOneUndoStep()
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);
    CadPorts::DrawnEntity2DResultApplier applier(&edit);

    auto line = makeLine(0.0, 0.0, 10.0, 0.0);
    CadPorts::AprEntitySubmission submission;
    submission.state = AA::AlgorithmState::Succeeded;
    submission.entity = CadPorts::AprEntitySubmission::fromEntity(*line);

    const AA::ApplyOutcome outcome = applier.apply(submission, context("draw.line"));
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.getAllEntities().size(), size_t(1));
    QCOMPARE(undo.undoCount(), size_t(1));

    undo.undo();
    QCOMPARE(scene.getAllEntities().size(), size_t(0));
    undo.redo();
    QCOMPARE(scene.getAllEntities().size(), size_t(1));
}

void ResultApplierTransactionTest::multipleEntitiesAreOneUndoStep()
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);
    CadPorts::DrawnEntity2DResultApplier applier(&edit);

    auto first = makeLine(0.0, 0.0, 10.0, 0.0);
    auto second = makeLine(0.0, 5.0, 10.0, 5.0);

    CadPorts::AprEntitySubmission submission;
    submission.state = AA::AlgorithmState::Succeeded;
    submission.entities = { CadPorts::AprEntitySubmission::fromEntity(*first), CadPorts::AprEntitySubmission::fromEntity(*second) };

    const AA::ApplyOutcome outcome = applier.apply(submission, context("draw.batch"));
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.getAllEntities().size(), size_t(2));
    QCOMPARE(undo.undoCount(), size_t(1));          // 一次提交 = 一条撤销

    undo.undo();
    QCOMPARE(scene.getAllEntities().size(), size_t(0));       // 整体撤销
    undo.redo();
    QCOMPARE(scene.getAllEntities().size(), size_t(2));       // 整体重做
}

void ResultApplierTransactionTest::nullEntityRejectsWholeBatch()
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);
    CadPorts::DrawnEntity2DResultApplier applier(&edit);

    auto line = makeLine(0.0, 0.0, 10.0, 0.0);
    CadPorts::AprEntitySubmission submission;
    submission.state = AA::AlgorithmState::Succeeded;
    submission.entities = { CadPorts::AprEntitySubmission::fromEntity(*line), AA::Entity2DValue{} };

    const AA::ApplyOutcome outcome = applier.apply(submission, context("draw.batch"));
    QCOMPARE(outcome.status, AA::ApplyStatus::Rejected);
    QCOMPARE(outcome.errorCode, QStringLiteral("null_entity"));
    QCOMPARE(scene.getAllEntities().size(), size_t(0));       // 整批不落地
    QCOMPARE(undo.undoCount(), size_t(0));          // 撤销栈零残留
    QCOMPARE(undo.redoCount(), size_t(0));
}

void ResultApplierTransactionTest::occupiedIdIsRemappedNotRejected()
{
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);

    auto seed = makeLine(0.0, 0.0, 1.0, 0.0);
    edit.addEntityFromPointer(seed.get(), "seed");
    QCOMPARE(scene.getAllEntities().size(), size_t(1));
    const Eg::EntityId occupiedId = scene.getAllEntities().front()->id;

    // 提交一个带相同 ID 的临时图元：应换号保对象，而不是整批失败。
    auto duplicate = makeLine(0.0, 2.0, 1.0, 2.0);
    duplicate->id = occupiedId;

    CadPorts::DrawnEntity2DResultApplier applier(&edit);
    CadPorts::AprEntitySubmission submission;
    submission.state = AA::AlgorithmState::Succeeded;
    submission.entity = CadPorts::AprEntitySubmission::fromEntity(*duplicate);

    const AA::ApplyOutcome outcome = applier.apply(submission, context("draw.duplicate"));
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.getAllEntities().size(), size_t(2));
}

#ifdef BUILD_UI3D
void ResultApplierTransactionTest::deleteSelectedIsOneUndoStep()
{
    Eg::SceneManager3D scene;
    UndoRedoManager3D undo;
    SceneEditService3D edit(&scene, &undo, nullptr);
    CadPorts::DeleteSelected3DResultApplier applier(&edit);

    Eg::AprMeshEntity* mesh = addMesh(scene, "A");
    const Eg::EntityId id = mesh->id;
    scene.selectionManager().select(mesh);
    QCOMPARE(scene.selectionManager().selectionCount(), size_t(1));

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    AA::ApplyContext ctx;
    ctx.workbenchId = QStringLiteral("3D");
    ctx.sourceCommandId = QStringLiteral("edit.delete");

    const AA::ApplyOutcome outcome = applier.apply(result, ctx);
    QCOMPARE(outcome.status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.findMeshById(id), nullptr);
    QCOMPARE(scene.selectionManager().selectionCount(), size_t(0));
    QCOMPARE(undo.undoCount(), size_t(1));          // 一条撤销记录

    undo.undo();
    QVERIFY(scene.findMeshById(id) != nullptr);     // 整体撤销
    undo.redo();
    QCOMPARE(scene.findMeshById(id), nullptr);      // 整体重做
}

void ResultApplierTransactionTest::deleteWithoutSelectionIsRejected()
{
    Eg::SceneManager3D scene;
    UndoRedoManager3D undo;
    SceneEditService3D edit(&scene, &undo, nullptr);
    CadPorts::DeleteSelected3DResultApplier applier(&edit);

    addMesh(scene, "A");
    const size_t before = scene.getEntityCount();

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    const AA::ApplyOutcome outcome = applier.apply(result, {});

    QCOMPARE(outcome.status, AA::ApplyStatus::Rejected);
    QCOMPARE(outcome.errorCode, QStringLiteral("no_selection"));
    QCOMPARE(scene.getEntityCount(), before);
    QCOMPARE(undo.undoCount(), size_t(0));
}

void ResultApplierTransactionTest::deleteLockedSelectionIsRejected()
{
    Eg::SceneManager3D scene;
    UndoRedoManager3D undo;
    SceneEditService3D edit(&scene, &undo, nullptr);
    CadPorts::DeleteSelected3DResultApplier applier(&edit);

    Eg::AprMeshEntity* locked = addMesh(scene, "Locked", /*locked=*/true);
    const Eg::EntityId id = locked->id;
    scene.selectionManager().select(locked);

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    const AA::ApplyOutcome outcome = applier.apply(result, {});

    QCOMPARE(outcome.status, AA::ApplyStatus::Rejected);
    QCOMPARE(outcome.errorCode, QStringLiteral("locked"));
    QVERIFY(scene.findMeshById(id) != nullptr);     // 未删任何图元
    QCOMPARE(undo.undoCount(), size_t(0));          // 未压撤销
    QCOMPARE(scene.selectionManager().selectionCount(), size_t(1));
}

void ResultApplierTransactionTest::undoCommandRejectsWhenNothingToUndo()
{
    UndoRedoManager3D undo;
    CadPorts::SceneCommand3DResultApplier applier(
        CadPorts::SceneCommand3D::Undo, &undo, nullptr);

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;
    const AA::ApplyOutcome outcome = applier.apply(result, {});

    QCOMPARE(outcome.status, AA::ApplyStatus::Rejected);
    QCOMPARE(outcome.errorCode, QStringLiteral("nothing_to_undo"));
}

void ResultApplierTransactionTest::selectAllAndClearAreApplied()
{
    Eg::SceneManager3D scene;
    Eg::AprMeshEntity* a = addMesh(scene, "A");
    Eg::AprMeshEntity* b = addMesh(scene, "B");
    Q_UNUSED(a)
    Q_UNUSED(b)

    AA::AlgorithmResult result;
    result.state = AA::AlgorithmState::Succeeded;

    CadPorts::SceneCommand3DResultApplier selectAll(CadPorts::SceneCommand3D::SelectAll, nullptr, &scene);
    QCOMPARE(selectAll.apply(result, {}).status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.selectionManager().selectionCount(), size_t(2));

    CadPorts::SceneCommand3DResultApplier clear(CadPorts::SceneCommand3D::ClearSelection, nullptr, &scene);
    QCOMPARE(clear.apply(result, {}).status, AA::ApplyStatus::Applied);
    QCOMPARE(scene.selectionManager().selectionCount(), size_t(0));
}
#endif

QTEST_MAIN(ResultApplierTransactionTest)
#include "tstResultApplierTransaction.moc"
