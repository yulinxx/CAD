#include "NestingAlgorithmSlice.h"

#include <QUuid>

#include "Algorithm/AlgorithmTaskUiHost2D.h"
#include "Algorithm/NestingPreviewConfirmer.h"
#include "Algorithms/AlgorithmProgressHost.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "UiCad/Algorithms.h"
#include "UiCad/Services.h"

namespace CadUi
{
AA::AlgorithmResult computeNesting(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context)
{
    AA::AlgorithmResult result;
    result.taskId = request.taskId;

    const auto payload = std::dynamic_pointer_cast<NestingRunPayload>(request.inputPayload);
    if (!payload || !payload->processor)
    {
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("missing_payload");
        result.errorMessage = QStringLiteral("nesting run state is missing");
        return result;
    }

    // 进度桥：核心库 percent 为 0~100，契约 progress 同为 0~100。
    const NestingProcessor::ProgressCallback bridge =
        [&context](double percent, const std::string& stage, const std::string& message) {
            if (!context.reportProgress)
                return;
            QString step = QString::fromStdString(stage);
            if (!message.empty())
                step += step.isEmpty() ? QString::fromStdString(message)
                                       : (QStringLiteral(": ") + QString::fromStdString(message));
            context.reportProgress(static_cast<int>(percent), step);
        };

    const bool ok = payload->processor->compute(bridge, &payload->cancelFlag, true,
        [&context]() { return context.cancelRequested && context.cancelRequested(); });

    if (!ok && (payload->cancelFlag.load() || (context.cancelRequested && context.cancelRequested())))
    {
        result.state = AA::AlgorithmState::Cancelled;
        return result;
    }
    if (!ok)
    {
        const QString message = QString::fromStdString(payload->processor->result().summary.extraText);
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("NestingFailed");
        result.errorMessage = message.isEmpty() ? QStringLiteral("Nesting failed") : message;
        return result;
    }

    result.state = AA::AlgorithmState::Succeeded;
    return result;
}

bool runNestingOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, SceneEditService* edit,
    QWidget* parent, const QString& documentId,
    std::function<void(const AA::AlgorithmResult&)> onFinished,
    const Eg::NestingParameters* preCollectedParams)
{
    if (!scene || !edit)
        return false;

    Eg::NestingParameters params;
    if (preCollectedParams)
    {
        params = *preCollectedParams;
    }
    else
    {
        // 命令层收参：复用 UI/2D 的公共对话框宿主。
        AlgorithmTaskContext ctx;
        ctx.parentWidget = parent;
        ctx.scene2d = scene;
        ctx.sceneEdit2d = edit;
        ctx.hasUi = true;
        AlgorithmTaskResult prep;
        if (!AlgorithmTaskUiHost2D::instance().collectNesting(ctx, params, prep))
        {
            if (prep.userCancelled)
                return true; // 用户取消视为已处理
            qWarning("[NestingAlgorithm] parameter collection failed: %s", qPrintable(prep.message));
            return false;
        }
    }

    // 主线程准备：零件抽取与轮廓深拷贝（compute 不再碰活场景）。
    auto processor = std::make_shared<NestingProcessor>();
    processor->setSceneEditService(edit);
    Eg::NestingSummary collected;
    if (!processor->prepare(scene, params, &collected))
    {
        qWarning("[NestingAlgorithm] prepare failed: %s",
            collected.extraText.empty() ? "Nesting preparation failed" : collected.extraText.c_str());
        return false;
    }

    auto payload = std::make_shared<NestingRunPayload>();
    payload->processor = processor;

    AA::AlgorithmRequest request;
    request.taskId = QStringLiteral("nesting-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    request.algorithmId = kNestingAlgorithmId;
    request.workbenchId = QStringLiteral("2D");
    request.documentId = documentId;
    request.documentRevision = static_cast<quint64>(scene->currentRevision());
    request.inputPayload = payload;

    // 求解完成后的主线程工作：排版预览确认 + 落库（保留旧 apply 语义：
    // 预览取消 = 求解成功但不写场景）。
    auto finished = [processor, scene, parent, onFinished](AA::AlgorithmResult result) {
        if (result.state == AA::AlgorithmState::Succeeded)
        {
            NestingPreviewRequest preview;
            preview.parts = &processor->parts();
            preview.result = &processor->result();
            preview.params = &processor->params();
            preview.parent = parent;
            if (!NestingPreviewConfirmer::instance().confirm(preview))
            {
                result.state = AA::AlgorithmState::Cancelled;
                result.errorCode = QStringLiteral("preview_cancelled");
                result.errorMessage = QStringLiteral("Nesting preview cancelled by user");
            }
            else
            {
                processor->apply(scene);
            }
        }
        if (onFinished)
            onFinished(result);
    };
    CadUi::AlgorithmProgressHost::submit(host.service(), request, QStringLiteral("Nesting"), parent,
        std::move(finished));
    return true;
}

void attachNestingAlgorithm(CadUi::Services& services)
{
    services.algorithms().registerContextCompute(kNestingAlgorithmId, &computeNesting);
}
} // namespace CadUi
