#include "UiCad/Laser.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Hardware/ToolpathJobSpec.h"
#include "MultiDoc/MultiDocService.h"

#if defined(BUILD_CAM)
#include "CAM/CamCore.h"
#include "CAM/CamInputBridge.h"
#endif

namespace CadUi
{
namespace
{
// compileLaserPreview 按文档 id 解析场景时使用的 MultiDocService
// （由 CadServices 构造完成后经 bindMultiDocService 注入）。
MultiDocService* s_boundMultiDoc = nullptr;
}

// 注入文档解析所需的 MultiDocService；未注入时按文档解析失败。
void bindMultiDocService(MultiDocService& service)
{
    s_boundMultiDoc = &service;
}

namespace
{
ToolpathJobSpec toToolpathSpec(const LaserJobSpec& spec)
{
    ToolpathJobSpec out;
    out.jobId = spec.jobId;
    out.defaultParams.powerPercent = spec.powerPercent;
    out.defaultParams.speedMmPerSec = spec.speedMmPerSec;
    out.defaultParams.passes = spec.passes;
    out.defaultParams.focusOffsetMm = spec.focusOffsetMm;
    return out;
}

// 场景/图层版本（内部实现）：上层先解析 documentId 得到场景/图层，再调用本函数。
bool compileLaserPreviewForScene(const Eg::SceneManager& scene, const LayerManager* layers,
                                 const LaserJobSpec& spec, QString& error)
{
#if defined(BUILD_CAM)
    if (!CamBridge::abiCompatible())
    {
        error = QStringLiteral("CAM ABI is incompatible.");
        return false;
    }
    const Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, layers, toToolpathSpec(spec));
    Cam::CamPlan plan;
    const Cam::CamResult result = Cam::compile(input, plan, nullptr);
    if (!result.ok)
    {
        const QString message = QString::fromUtf8(result.errorText);
        error = message.isEmpty() ? QStringLiteral("CAM compile failed.") : message;
        return false;
    }
    error.clear();
    return true;
#else
    Q_UNUSED(scene);
    Q_UNUSED(layers);
    Q_UNUSED(spec);
    error = QStringLiteral("CAM module is not available in this build.");
    return false;
#endif
}
} // namespace

// 按文档 id 解析出该文档的场景/图层，再交给场景/图层版本实现。
bool compileLaserPreview(const QString& documentId, const LaserJobSpec& spec, QString& error)
{
    DocumentSceneContext* ctx = s_boundMultiDoc ? s_boundMultiDoc->resolveContext(documentId) : nullptr;
    if (!ctx || !ctx->scene2D)
    {
        error = QStringLiteral("document not found");
        return false;
    }
    return compileLaserPreviewForScene(*ctx->scene2D, ctx->layerManager2D.get(), spec, error);
}
} // namespace CadUi
