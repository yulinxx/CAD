#include "FillResultApplier.h"

#include "FillAlgorithmSlice.h"

#include "Engine/AprEntity/AprEntity.h"
#include "Engine2D/Algorithm/EntityColorFiller.h"
#include "Engine2D/Algorithm/EntityContourFiller.h"
#include "Engine2D/Algorithm/EntityFiller.h"
#include "Engine2D/Algorithm/FillGeometryUpdater.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"

namespace CadUi
{
namespace
{
std::vector<Eg::AprEntity*> resolveLiveSources(
    Eg::SceneManager* scene, const std::vector<Eg::EntityId>& ids)
{
    std::vector<Eg::AprEntity*> out;
    if (!scene)
        return out;
    for (Eg::EntityId id : ids)
    {
        if (Eg::AprEntity* live = scene->findEntityById(id))
            out.push_back(live);
    }
    return out;
}
} // namespace

FillResultApplier::FillResultApplier(ServicesResolver resolver)
    : m_resolver(std::move(resolver))
{
}

AA::ApplyOutcome FillResultApplier::apply(
    const AA::AlgorithmResult& result, const AA::ApplyContext& context)
{
    AA::ApplyOutcome outcome;
    outcome.status = AA::ApplyStatus::Failed;

    const auto output = std::dynamic_pointer_cast<FillOutputPayload>(result.outputPayload);
    if (!output)
    {
        outcome.status = AA::ApplyStatus::Rejected;
        outcome.errorCode = QStringLiteral("no_payload");
        outcome.errorMessage = QStringLiteral("fill result payload is missing");
        return outcome;
    }

    SceneEditService* edit = nullptr;
    LayerManager* layers = nullptr;
    LayerEditService* layerEdit = nullptr;
    if (!m_resolver || !m_resolver(context.documentId, edit, layers, layerEdit)
        || !edit || !edit->sceneManager())
    {
        outcome.status = AA::ApplyStatus::Rejected;
        outcome.errorCode = QStringLiteral("no_scene");
        outcome.errorMessage = QStringLiteral("fill target document is unavailable");
        return outcome;
    }
    Eg::SceneManager* scene = edit->sceneManager();

    // 源图元必须仍在：提交后文档已变的情况由 Stale 校验先行拦截。
    const std::vector<Eg::AprEntity*> liveSources = resolveLiveSources(scene, output->sourceIds);
    if (liveSources.size() != output->sourceIds.size())
    {
        outcome.status = AA::ApplyStatus::Rejected;
        outcome.errorCode = QStringLiteral("source_missing");
        outcome.errorMessage = QStringLiteral("source entities disappeared before fill apply");
        return outcome;
    }
    std::vector<Eg::EntityId> ids;
    ids.reserve(liveSources.size());
    for (Eg::AprEntity* entity : liveSources)
        ids.push_back(entity->id);

    // 锁定图层拒绝：命中时整批不写场景（与旧 mutateEntities 路径语义一致）。
    if (edit->isAnyEntityOnLockedLayer(ids))
    {
        outcome.status = AA::ApplyStatus::Rejected;
        outcome.errorCode = QStringLiteral("source_layer_locked");
        outcome.errorMessage = QStringLiteral("source entities are on a locked layer");
        return outcome;
    }

    // 单条撤销记录：capture → 写场景 → push（等价旧 runWithFullSceneUndo 语义）。
    auto before = edit->captureAllSnapshots();
    int written = 0;
    QString errorCode;
    QString errorMessage;
    const auto progress = [](double) {};

    const FillTaskParams& params = output->params;
    if (params.style == ::FillStyle::LineFill)
    {
        Eg::EntityFiller filler(scene);
        filler.setEditService(edit);
        // refEntity 取源图元首元素：与旧 fillEntities 的参考点/图层语义一致。
        written = filler.writeHatchLinesToScene(output->hatchLines, liveSources.front(), progress);
    }
    else if (params.style == ::FillStyle::ColorFill)
    {
        int targetLayerId = -1;
        if (layers)
        {
            targetLayerId = layerEdit
                ? layerEdit->findOrCreateFillLayer(params.targetLayerName)
                : layers->findOrCreateFillLayer(params.targetLayerName);
        }
        if (targetLayerId < 0)
        {
            errorCode = QStringLiteral("TargetLayerUnavailable");
            errorMessage = QStringLiteral(
                "Fill target layer is unavailable: the named layer is a bitmap layer, or the layer limit is reached.");
        }
        else if (layers && layers->isLayerLocked(targetLayerId))
        {
            errorCode = QStringLiteral("TargetLayerLocked");
            errorMessage = QStringLiteral(
                "Fill target layer is locked. Unlock layer %1 or choose another target layer.")
                             .arg(targetLayerId);
        }
        else if (layers)
        {
            Eg::EntityColorFiller filler(scene, layers);
            filler.setEditService(edit);
            const Ut::Color fillColor = params.colorParams.fillColor;
            // 删除旧填充、写入新填充与图层属性变更属于同一次用户操作，合成一条撤销记录。
            auto applyColorFill = [&]() {
                filler.removeFillRegionsBySources(ids);
                written = filler.writeRegionsToScene(output->regions, targetLayerId, fillColor, progress);
                if (layerEdit)
                {
                    if (layers->layerFillColor(targetLayerId) != fillColor)
                        layerEdit->setLayerFillColor(targetLayerId, fillColor);
                    if (!layers->isLayerFill(targetLayerId))
                        layerEdit->setLayerFill(targetLayerId, true);
                }
                else
                {
                    layers->setLayerFillColor(targetLayerId, fillColor);
                    layers->setLayerFill(targetLayerId, true);
                }
            };
            edit->runAsSingleUndoStep("Color Fill", applyColorFill);
            // 记录本次填充参数：图元移动后的增量重算沿用同一套容差/嵌套规则。
            Eg::FillGeometryUpdater::instance().setFillParameters(params.colorParams);
        }
    }
    else if (params.style == ::FillStyle::ContourFill)
    {
        Eg::EntityContourFiller filler(scene);
        filler.setEditService(edit);
        written = filler.writeRingsToScene(output->contourLayers, liveSources.front(), progress);
        if (!output->contourCenterlines.empty())
            written += filler.writeCenterlinesToScene(output->contourCenterlines, liveSources.front(), progress);
        if (!output->contourAnnulusCenterlines.empty())
            written += filler.writeAnnulusCenterlinesToScene(
                output->contourAnnulusCenterlines, liveSources.front(), progress);
    }
    else if (params.style == ::FillStyle::SpiralFill)
    {
        Eg::EntityContourFiller filler(scene);
        filler.setEditService(edit);
        written = filler.writeSpiralPathsToScene(output->spiralPaths, liveSources.front(), progress);
    }

    edit->pushExecutedChange(std::move(before), "Fill", false, Eg::SnapshotScope::WholeScene);

    if (!errorCode.isEmpty())
    {
        outcome.status = AA::ApplyStatus::Rejected;
        outcome.errorCode = errorCode;
        outcome.errorMessage = errorMessage;
        return outcome;
    }
    // 同心环/螺旋：compute 已保证 layers/paths 非空；write 产出 0 视为异常并显式失败。
    if ((params.style == FillStyle::ContourFill || params.style == ::FillStyle::SpiralFill) && written == 0)
    {
        outcome.status = AA::ApplyStatus::Failed;
        outcome.errorCode = QStringLiteral("FillProducedNoEntities");
        outcome.errorMessage = QStringLiteral(
            "Fill completed but produced no scene entities. This is unexpected - see application log for details.");
        return outcome;
    }

    outcome.status = AA::ApplyStatus::Applied;
    return outcome;
}

void FillResultApplier::discard(const AA::AlgorithmResult& /*result*/)
{
    // 纯计算结果不携带临时产物；不改文档。
}
} // namespace CadUi
