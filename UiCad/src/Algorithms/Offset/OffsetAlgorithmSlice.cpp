#include "OffsetAlgorithmSlice.h"

#include <QJsonObject>
#include <QUuid>

#include "Algorithm/AlgorithmTaskUiHost2D.h"
#include "Algorithms/AlgorithmProgressHost.h"
#include "Algorithms/AlgorithmSnapshot2D.h"
#include "../ports/DrawnEntity2DResultApplier.h"
#include "Engine2D/Algorithm/Offset/EntityOffset.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Geo/GeometryContext.h"
#include "UiCad/Algorithms.h"
#include "UiCad/Services.h"

namespace Apr
{
namespace
{
std::vector<Eg::AprEntity*> snapshotEntities(const OffsetInputPayload& payload)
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

AA::AlgorithmResult computeOffset(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context)
{
    AA::AlgorithmResult result;
    result.taskId = request.taskId;

    const auto payload = std::dynamic_pointer_cast<OffsetInputPayload>(request.inputPayload);
    if (!payload)
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("missing_payload");
        result.errorMessage = QStringLiteral("offset input snapshot is missing");
        return result;
    }
    if (context.reportProgress)
        context.reportProgress(5, QStringLiteral("Offsetting..."));
    if (context.cancelRequested && context.cancelRequested())
    {
        result.state = AA::AlgorithmState::Cancelled;
        return result;
    }

    // 纯计算：只读快照克隆，不碰活场景；取消/进度透传到偏移内核。
    Eg::GeometryContext geoCtx;
    geoCtx.isCancelled = [&context]() { return context.cancelRequested && context.cancelRequested(); };
    geoCtx.onProgress = [&context](double progress) {
        if (context.reportProgress)
            context.reportProgress(5 + static_cast<int>(progress * 90.0), QStringLiteral("Offsetting..."));
    };
    std::vector<std::unique_ptr<Eg::AprEntity>> created;
    const bool hadContours =
        Eg::EntityOffset::computeOffsetEntities(snapshotEntities(*payload), payload->params, created, geoCtx);

    if (context.cancelRequested && context.cancelRequested())
    {
        result.state = AA::AlgorithmState::Cancelled;
        return result;
    }
    if (!hadContours || created.empty())
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("OffsetEmpty");
        result.errorMessage = QStringLiteral("Offset produced no result, please check parameters.");
        return result;
    }

    auto output = std::make_shared<CadPorts::Entity2DBatchPayload>();
    output->entities.reserve(created.size());
    for (const auto& entity : created)
    {
        if (entity)
            output->entities.push_back(CadPorts::AprEntitySubmission::fromEntity(*entity));
    }
    if (!payload->params.bKeepOriginal)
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

bool runOffsetOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, QWidget* parent,
    const QString& documentId, std::function<void(const AA::AlgorithmResult&)> onFinished)
{
    if (!scene)
        return false;

    // 选择校验（偏移只作用于选中图元，先校验再弹窗）。
    std::vector<Eg::AprEntity*> selected;
    for (Eg::AprEntity* entity : scene->getSelectedEntities())
    {
        if (entity)
            selected.push_back(entity);
    }
    if (selected.empty())
    {
        qWarning("[OffsetAlgorithm] no entities selected for offset");
        return false;
    }

    // 命令层收参：复用 UI/2D 的公共对话框宿主。
    Eg::OffsetParameters params;
    AlgorithmTaskContext ctx;
    ctx.parentWidget = parent;
    ctx.scene2d = scene;
    ctx.hasUi = true;
    AlgorithmTaskResult prep;
    if (!AlgorithmTaskUiHost2D::instance().collectOffset(ctx, params, prep))
    {
        if (prep.userCancelled)
            return true; // 用户取消视为已处理
        qWarning("[OffsetAlgorithm] parameter collection failed: %s", qPrintable(prep.message));
        return false;
    }

    // 主线程快照 + 缓存预热（工作线程只读克隆）。
    ComputeSnapshot2D snapshot;
    QString snapshotError;
    if (!captureComputeSnapshot2D(scene, selected, snapshot, snapshotError))
    {
        qWarning("[OffsetAlgorithm] snapshot failed: %s", qPrintable(snapshotError));
        return false;
    }
    if (snapshot.sourceIds.size() != selected.size())
    {
        qWarning("[OffsetAlgorithm] some selected entities disappeared before snapshot");
        return false;
    }
    for (Eg::AprEntity* entity : snapshot.entities())
    {
        if (entity)
            entity->prewarmCaches();
    }

    auto payload = std::make_shared<OffsetInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->params = params;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("offset-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    request.algorithmId = kOffsetAlgorithmId;
    request.workbenchId = QStringLiteral("2D");
    request.documentId = documentId;
    request.documentRevision = static_cast<quint64>(scene->currentRevision());
    request.inputPayload = payload;
    request.inputEntityIds.reserve(static_cast<int>(payload->sourceIds.size()));
    for (Eg::EntityId id : payload->sourceIds)
        request.inputEntityIds.push_back(QString::number(static_cast<qulonglong>(id)));

    CadUi::AlgorithmProgressHost::submit(host.service(), request, QStringLiteral("Offset"), parent,
        std::move(onFinished));
    return true;
}

void attachOffsetAlgorithm(CadUi::Services& services)
{
    services.algorithms().registerContextCompute(kOffsetAlgorithmId, &computeOffset);
}
} // namespace Apr
