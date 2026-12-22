#include "NestingFromMeshAlgorithmSlice3D.h"

#include <QObject>
#include <QUuid>

#include "Algorithms/AlgorithmProgressHost.h"
#include "UiCad/Algorithms.h"
#include "UiCad/Services.h"

#if BUILD_UI3D
#include "Engine3D/AprEntity/AprMeshEntity.h"
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Algorithm/AlgorithmTaskUiHost3D.h"
#include "UI3D/Algorithm/MeshNestingPartAdapter3D.h"
#include "UI3D/Algorithm/MeshNestingResultApplier3D.h"
#include "UI3D/Operation/IOperation3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Operation/OperationId3D.h"
#endif

namespace Apr
{
#if BUILD_UI3D
namespace
{
// 网格收集：选中优先，否则全场景（与旧 handler 一致）。
std::vector<Eg::AprMeshEntity*> gatherMeshes(Eg::SceneManager3D* scene)
{
    std::vector<Eg::AprMeshEntity*> meshes;
    if (!scene)
        return meshes;
    scene->forEachSelectedEntity(
        [](Eg::AprMeshEntity* mesh, void* ctx) {
            auto* vec = static_cast<std::vector<Eg::AprMeshEntity*>*>(ctx);
            if (mesh)
                vec->push_back(mesh);
        },
        &meshes);
    if (!meshes.empty())
        return meshes;
    scene->forEachEntity(
        [](Eg::AprMeshEntity* entity, void* ctx) {
            auto* vec = static_cast<std::vector<Eg::AprMeshEntity*>*>(ctx);
            if (entity)
                vec->push_back(entity);
        },
        &meshes);
    return meshes;
}
} // namespace
#endif

AA::AlgorithmResult computeNestingFromMesh(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context)
{
    AA::AlgorithmResult result;
    result.taskId = request.taskId;

    const auto input = std::dynamic_pointer_cast<NestingFromMeshInputPayload>(request.inputPayload);
    if (!input)
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("missing_payload");
        result.errorMessage = QStringLiteral("nesting input is missing");
        return result;
    }

    auto output = std::make_shared<NestingFromMeshOutputPayload>();
    output->parts = input->parts;
    output->meshIds = input->meshIds;

    Eg::NestingEngine engine;
    const auto progress = [&context](double percent, const std::string& stage, const std::string& message) {
        if (!context.reportProgress)
            return;
        QString step = QString::fromStdString(stage);
        if (!message.empty())
            step += step.isEmpty() ? QString::fromStdString(message)
                                   : (QStringLiteral(": ") + QString::fromStdString(message));
        context.reportProgress(static_cast<int>(percent), step);
    };
    std::atomic<bool> cancelFlag{ false };
    const bool ok = engine.runNestingAlgorithm(
        input->parts, input->params, output->result, progress, &cancelFlag, true);

    if (!ok && (cancelFlag.load() || (context.cancelRequested && context.cancelRequested())))
    {
        result.state = AA::AlgorithmState::Cancelled;
        return result;
    }
    if (!ok || !output->result.success)
    {
        const QString message = output->result.summary.extraText.empty()
            ? QStringLiteral("Nesting algorithm failed")
            : QString::fromStdString(output->result.summary.extraText);
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("NestingFailed");
        result.errorMessage = message;
        return result;
    }

    result.state = AA::AlgorithmState::Succeeded;
    result.outputPayload = output;
    return result;
}

#if BUILD_UI3D
void registerNestingFromMeshOperation(OperationBus3D& bus, CadUi::IAlgorithmHost& host,
    QWidget* parentWidget, const QString& documentId)
{
    bus.registerOperation(std::make_unique<LambdaOperation3D>(OperationId3D::Algo_NestingFromMesh,
        [hostPtr = &host, parentWidget, documentId](
            OperationContext3D& ctx, const OperationRequest3D&) {
            OperationResult3D r;
            Eg::SceneManager3D* scene = ctx.sceneManager;
            if (!scene || scene->isEmpty())
            {
                r.message = QObject::tr("No mesh entities in scene");
                return r;
            }

            std::vector<Eg::AprMeshEntity*> meshes = gatherMeshes(scene);
            if (meshes.empty())
            {
                r.message = QObject::tr("No mesh entities available for nesting");
                return r;
            }

            // 参数对话框：公共 UI 宿主（主线程）。
            AlgorithmTaskContext taskCtx;
            taskCtx.dimension = AlgorithmDimension::Dim3D;
            taskCtx.sceneNative = scene;
            taskCtx.sceneEditNative = ctx.sceneEdit;
            // 对话框父窗口用 shell 主窗口（MainWindow3D 由 3D 工作台内部持有，不在此转换）。
            taskCtx.parentWidget = parentWidget;
            taskCtx.hasUi = true;
            Eg::NestingParameters params;
            AlgorithmTaskResult prep;
            if (!AlgorithmTaskUiHost3D::instance().collectNestingFromMesh(taskCtx, params, prep))
            {
                r.success = prep.userCancelled;
                r.message = prep.userCancelled ? QObject::tr("Nesting cancelled") : prep.message;
                return r;
            }

            const UI3D::MeshNestingPartAdapterResult adapted = UI3D::MeshNestingPartAdapter3D::buildParts(meshes);
            if (adapted.parts.empty())
            {
                r.message = QObject::tr("No valid mesh footprints for nesting");
                return r;
            }

            auto payload = std::make_shared<NestingFromMeshInputPayload>();
            payload->params = params;
            payload->parts = adapted.parts;
            for (Eg::AprMeshEntity* mesh : adapted.meshes)
                payload->meshIds.push_back(mesh ? static_cast<qint64>(mesh->id) : 0);

            AA::AlgorithmRequest request;
            request.taskId = QStringLiteral("nesting3d-%1")
                .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
            request.algorithmId = kNestingFromMeshAlgorithmId;
            request.workbenchId = QStringLiteral("3D");
            request.documentId = documentId;
            request.documentRevision = static_cast<quint64>(scene->currentRevision());
            request.inputPayload = payload;

            // 求解完成后在主线程落库（applier 内部压撤销记录）。
            auto finished = [scene, sceneEdit = ctx.sceneEdit](AA::AlgorithmResult result) {
                if (result.state != AA::AlgorithmState::Succeeded)
                    return;
                const auto output = std::dynamic_pointer_cast<NestingFromMeshOutputPayload>(result.outputPayload);
                if (!output)
                    return;
                UI3D::MeshNestingApplyInput applyIn;
                applyIn.scene = scene;
                applyIn.sceneEdit = sceneEdit;
                applyIn.parts = output->parts;
                applyIn.result = output->result;
                for (qint64 id : output->meshIds)
                {
                    if (Eg::AprMeshEntity* mesh = scene ? scene->findMeshById(static_cast<Eg::EntityId>(id)) : nullptr)
                        applyIn.meshes.push_back(mesh);
                }
                UI3D::MeshNestingResultApplier3D::apply(applyIn);
            };
            CadUi::AlgorithmProgressHost::submit(hostPtr->service(), request,
                QStringLiteral("Nesting"), parentWidget, std::move(finished));

            r.success = true;
            r.phase = Cmd::OperationPhase::Started;
            r.message = QObject::tr("Nesting from mesh started");
            return r;
        }));
}
#else
void registerNestingFromMeshOperation(OperationBus3D&, CadUi::IAlgorithmHost&, QWidget*, const QString&) {}
#endif

void attachNestingFromMeshAlgorithm(CadUi::Services& services)
{
    services.algorithms().registerContextCompute(kNestingFromMeshAlgorithmId, &computeNestingFromMesh);
}
} // namespace Apr
