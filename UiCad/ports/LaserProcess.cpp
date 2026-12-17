#include "UiCad/Ports/LaserProcess.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Hardware/ToolpathJobSpec.h"

#if defined(BUILD_CAM)
#include "CAM/CamCore.h"
#include "CAM/CamInputBridge.h"
#endif

namespace CadUi
{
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
} // namespace

bool compileLaserPreview(const Eg::SceneManager& scene, const LayerManager* layers,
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
} // namespace CadUi
