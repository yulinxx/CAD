#include "FillAlgorithmSlice.h"

#include <QJsonObject>
#include <QUuid>

#include "Algorithm/AlgorithmTaskUiHost2D.h"
#include "Algorithms/AlgorithmProgressHost.h"
#include "Algorithms/AlgorithmSnapshot2D.h"
#include "Engine2D/Algorithm/EntityColorFiller.h"
#include "Engine2D/Algorithm/EntityContourFiller.h"
#include "Engine2D/Algorithm/EntityFiller.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Geo/GeometryContext.h"
#include "UiCad/Algorithms.h"
#include "UiCad/Services.h"

namespace Apr
{
namespace
{
std::vector<Eg::AprEntity*> snapshotEntities(const FillInputPayload& payload)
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

AA::AlgorithmResult computeFill(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context)
{
    AA::AlgorithmResult result;
    result.taskId = request.taskId;

    const auto input = std::dynamic_pointer_cast<FillInputPayload>(request.inputPayload);
    if (!input)
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("missing_payload");
        result.errorMessage = QStringLiteral("fill input snapshot is missing");
        return result;
    }

    const auto isCancelled = [&context]() { return context.cancelRequested && context.cancelRequested(); };
    const auto progress = [&context](double value) {
        if (context.reportProgress)
            context.reportProgress(2 + static_cast<int>(value * 93.0), QStringLiteral("Filling..."));
    };

    auto output = std::make_shared<FillOutputPayload>();
    output->params = input->params;
    output->sourceIds = input->sourceIds;
    const std::vector<Eg::AprEntity*> entities = snapshotEntities(*input);

    // 纯计算：只读快照克隆，不碰活场景；取消/进度透传内核。
    const ::FillStyle style = input->params.style;
    if (style == ::FillStyle::LineFill)
    {
        Eg::EntityFiller::computeFill(
            entities, input->params.lineParams, output->hatchLines, isCancelled, progress);
    }
    else if (style == ::FillStyle::ColorFill)
    {
        Eg::EntityColorFiller::computeRegions(
            entities, input->params.colorParams, output->regions, isCancelled, progress);
    }
    else if (style == ::FillStyle::ContourFill)
    {
        Eg::GeometryContext geoCtx;
        geoCtx.isCancelled = isCancelled;
        geoCtx.onProgress = progress;
        output->computeOk = Eg::EntityContourFiller::computeRings(entities,
            input->params.contourParams, output->contourLayers, output->contourLength,
            &output->openPathsSkipped, &output->contourCenterlines, &output->fallbackStats,
            &output->contourAnnulusCenterlines, &geoCtx);
    }
    else if (style == ::FillStyle::SpiralFill)
    {
        Eg::GeometryContext geoCtx;
        geoCtx.isCancelled = isCancelled;
        geoCtx.onProgress = progress;
        output->computeOk = Eg::EntityContourFiller::computeSpiralPaths(entities,
            input->params.spiralParams, output->spiralPaths, output->spiralLength,
            output->spiralJumps, &output->openPathsSkipped, &geoCtx);
    }

    if (isCancelled())
    {
        result.state = AA::AlgorithmState::Cancelled;
        return result;
    }

    result.state = AA::AlgorithmState::Succeeded;
    result.outputPayload = output;
    return result;
}

bool runFillOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, QWidget* parent,
    const QString& documentId, bool forceColorStyle,
    std::function<void(const AA::AlgorithmResult&)> onFinished)
{
    if (!scene)
        return false;

    // 选择校验（先校验再弹窗）。
    std::vector<Eg::AprEntity*> selected;
    for (Eg::AprEntity* entity : scene->getSelectedEntities())
    {
        if (entity)
            selected.push_back(entity);
    }
    if (selected.empty())
    {
        qWarning("[FillAlgorithm] no entities selected for filling");
        return false;
    }

    // 命令层收参：复用 UI/2D 的公共对话框宿主（FillColor 入口锁定色块样式）。
    FillTaskParams params;
    AlgorithmTaskContext ctx;
    ctx.parentWidget = parent;
    ctx.scene2d = scene;
    ctx.hasUi = true;
    AlgorithmTaskResult prep;
    const std::optional<::FillStyle> forcedStyle = forceColorStyle
        ? std::optional<::FillStyle>(::FillStyle::ColorFill)
        : std::nullopt;
    if (!AlgorithmTaskUiHost2D::instance().collectFill(ctx, params, prep, forcedStyle))
    {
        if (prep.userCancelled)
            return true; // 用户取消视为已处理
        qWarning("[FillAlgorithm] parameter collection failed: %s", qPrintable(prep.message));
        return false;
    }

    // 主线程快照 + 缓存预热（工作线程只读克隆）。
    ComputeSnapshot2D snapshot;
    QString snapshotError;
    if (!captureComputeSnapshot2D(scene, selected, snapshot, snapshotError))
    {
        qWarning("[FillAlgorithm] snapshot failed: %s", qPrintable(snapshotError));
        return false;
    }
    if (snapshot.sourceIds.size() != selected.size())
    {
        qWarning("[FillAlgorithm] some selected entities disappeared before snapshot");
        return false;
    }
    for (Eg::AprEntity* entity : snapshot.entities())
    {
        if (entity)
            entity->prewarmCaches();
    }

    auto payload = std::make_shared<FillInputPayload>();
    payload->snapshot = std::move(snapshot.snapshot);
    payload->sourceIds = snapshot.sourceIds;
    payload->params = params;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("fill-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    request.algorithmId = forceColorStyle ? kFillColorAlgorithmId : kFillAlgorithmId;
    request.workbenchId = QStringLiteral("2D");
    request.documentId = documentId;
    request.documentRevision = static_cast<quint64>(scene->currentRevision());
    request.inputPayload = payload;
    request.inputEntityIds.reserve(static_cast<int>(payload->sourceIds.size()));
    for (Eg::EntityId id : payload->sourceIds)
        request.inputEntityIds.push_back(QString::number(static_cast<qulonglong>(id)));

    CadUi::AlgorithmProgressHost::submit(host.service(), request, QStringLiteral("Fill"), parent,
        std::move(onFinished));
    return true;
}

void attachFillAlgorithm(CadUi::Services& services)
{
    services.algorithms().registerContextCompute(kFillAlgorithmId, &computeFill);
    services.algorithms().registerContextCompute(kFillColorAlgorithmId, &computeFill);
}
} // namespace Apr
