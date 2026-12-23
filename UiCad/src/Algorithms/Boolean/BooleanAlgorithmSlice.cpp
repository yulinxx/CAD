#include "BooleanAlgorithmSlice.h"

#include <QJsonObject>
#include <QUuid>

#include "Algorithm/AlgorithmTaskUiHost2D.h"
#include "Algorithms/AlgorithmProgressHost.h"
#include "Algorithms/AlgorithmSnapshot2D.h"
#include "../ports/DrawnEntity2DResultApplier.h"
#include "Engine2D/Algorithm/Boolean/EntityBoolean.h"
#include "Engine2D/Core/SceneManager.h"
#include "UiCad/Algorithms.h"
#include "UiCad/Services.h"

namespace CadUi
{
namespace
{
std::vector<Eg::AprEntity*> snapshotEntities(const BooleanInputPayload& payload)
{
    std::vector<Eg::AprEntity*> out;
    out.reserve(payload.sourceIds.size());
    for (Eg::EntityId id : payload.sourceIds)
    {
        const Eg::RenderEntitySnapshot* entry = payload.snapshot.find(id);
        if (entry && entry->owned)
            out.push_back(entry->owned.get());
    }
    return out;
}
} // namespace

AA::AlgorithmResult computeBoolean(const AA::AlgorithmRequest& request)
{
    AA::AlgorithmResult result;
    result.taskId = request.taskId;

    const auto payload = std::dynamic_pointer_cast<BooleanInputPayload>(request.inputPayload);
    if (!payload)
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("missing_payload");
        result.errorMessage = QStringLiteral("boolean input snapshot is missing");
        return result;
    }

    Eg::BooleanParameters params;
    params.op = static_cast<Eg::EBooleanOp>(payload->op);
    params.fillRule = static_cast<Eg::EFillRule>(payload->fillRule);
    params.bKeepOriginal = payload->keepOriginal;

    // 纯计算：只读快照克隆，不碰活场景。
    std::vector<std::unique_ptr<Eg::AprEntity>> created =
        Eg::EntityBoolean::computeBooleanEntities(snapshotEntities(*payload), params);
    if (created.empty())
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("BooleanEmpty");
        result.errorMessage = QStringLiteral("Boolean operation produced no result.");
        return result;
    }

    auto output = std::make_shared<CadPorts::Entity2DBatchPayload>();
    output->entities.reserve(created.size());
    for (const auto& entity : created)
    {
        if (entity)
            output->entities.push_back(CadPorts::AprEntitySubmission::fromEntity(*entity));
    }
    if (!params.bKeepOriginal)
    {
        output->removeEntityIds.reserve(static_cast<int>(payload->sourceIds.size()));
        for (Eg::EntityId id : payload->sourceIds)
            output->removeEntityIds.push_back(static_cast<qint64>(id));
    }

    result.state = AA::AlgorithmState::Succeeded;
    result.payload = QJsonObject{
        { QStringLiteral("createdCount"), static_cast<int>(output->entities.size()) } };
    result.outputPayload = output;
    return result;
}

bool runBooleanOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, QWidget* parent,
    const QString& documentId, int opValue,
    std::function<void(const AA::AlgorithmResult&)> onFinished)
{
    if (!scene)
        return false;

    Eg::BooleanParameters params;
    params.op = static_cast<Eg::EBooleanOp>(opValue);
    if (!params.isValid())
    {
        qWarning("[BooleanAlgorithm] invalid boolean operation: %d", opValue);
        return false;
    }

    // 命令层收参：复用 UI/2D 的公共对话框宿主（保持同一交互）。
    AlgorithmTaskContext ctx;
    ctx.parentWidget = parent;
    ctx.scene2d = scene;
    ctx.hasUi = true;
    AlgorithmTaskResult prep;
    if (!AlgorithmTaskUiHost2D::instance().collectBoolean(ctx, params.op, params, prep))
    {
        if (prep.userCancelled)
            return true; // 用户取消视为已处理
        qWarning("[BooleanAlgorithm] parameter collection failed: %s", qPrintable(prep.message));
        return false;
    }

    // 选择校验：布尔至少两个图元。
    std::vector<Eg::AprEntity*> selected;
    for (Eg::AprEntity* entity : scene->getSelectedEntities())
    {
        if (entity)
            selected.push_back(entity);
    }
    if (selected.size() < 2)
    {
        qWarning("[BooleanAlgorithm] requires at least two selected entities (got %zu)",
            selected.size());
        return false;
    }

    // 主线程快照 + 缓存预热（工作线程只读克隆）。
    ComputeSnapshot2D snapshot;
    QString snapshotError;
    if (!captureComputeSnapshot2D(scene, selected, snapshot, snapshotError))
    {
        qWarning("[BooleanAlgorithm] snapshot failed: %s", qPrintable(snapshotError));
        return false;
    }
    if (snapshot.sourceIds.size() != selected.size())
    {
        qWarning("[BooleanAlgorithm] some selected entities disappeared before snapshot");
        return false;
    }
    for (Eg::AprEntity* entity : snapshot.entities())
    {
        if (entity)
            entity->prewarmCaches();
    }

    auto payload = std::make_shared<BooleanInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->op = static_cast<int>(params.op);
    payload->fillRule = static_cast<int>(params.fillRule);
    payload->keepOriginal = params.bKeepOriginal;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("boolean-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    request.algorithmId = kBooleanAlgorithmId;
    request.workbenchId = QStringLiteral("2D");
    request.documentId = documentId;
    request.documentRevision = static_cast<quint64>(scene->currentRevision());
    request.inputPayload = payload;
    request.inputEntityIds.reserve(static_cast<int>(payload->sourceIds.size()));
    for (Eg::EntityId id : payload->sourceIds)
        request.inputEntityIds.push_back(QString::number(static_cast<qulonglong>(id)));

    CadUi::AlgorithmProgressHost::submit(host.service(), request, QStringLiteral("Boolean"), parent,
        std::move(onFinished));
    return true;
}

void attachBooleanAlgorithm(CadUi::Services& services)
{
    services.algorithms().registerCompute(kBooleanAlgorithmId, &computeBoolean);
}
} // namespace CadUi
