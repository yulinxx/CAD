/**
 * @file CamInputBridge.cpp
 * @brief Engine2D 类型 → CAM ToolpathJobInput 的唯一桥接点。
 *
 * 条件编译：仅在 BUILD_CAM=ON 时编进 Main。
 * 这里可以安全 include Engine2D/Cam/GeometryExtractor.h ——
 * CAM/CAM/ 自身不得 include 这个头。
 */

#include "CamInputBridge.h"

#include "CAM/CAMExport.h"
#include "CAM/CamContext.h"
#include "CAM/CamPlan.h"
#include "CAM/ToolpathJobInput.h"

#include "Engine/Process/ProcessParams.h"
#include "Engine/Process/ProcessModel.h"
#include "Engine/AprEntity/AprEntity.h"
#include "Engine2D/Cam/ContourContainment.h"
#include "Engine2D/Cam/GeometryExtractor.h"
#include "Engine2D/Cam/ToolpathTypes.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/LayerSnapshot.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine2D/AprEntity/AprImage.h"

#include "Hardware/ToolpathJobSpec.h"

#ifdef BUILD_RASTER
#include "Raster/RasterApi.h"
#include "Raster/RasterTypes.h"
#endif

#include <QDebug>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace CamBridge
{
    // ============================================================
    //  ABI 自检：首次调用时打印 CAM 的版本号与关键结构 sizeof
    //  C++ 内部 ABI 要求同工具链构建，这条日志是唯一的运行期对照点
    // ============================================================

    bool abiCompatible()
    {
        static bool checked = false;
        static bool compatible = false;
        if (checked)
        {
            return compatible;
        }
        checked = true;

        const Cam::CamAbiInfo info = Cam::camAbiInfo();
        compatible =
            info.version == CAM_ABI_VERSION
            && info.sizeofPathSegment == sizeof(Cam::PathSegment)
            && info.sizeofContour == sizeof(Cam::Contour)
            && info.sizeofEntitySnapshot == sizeof(Cam::EntitySnapshot)
            && info.sizeofToolpathJobInput == sizeof(Cam::ToolpathJobInput)
            && info.sizeofCamPlan == sizeof(Cam::CamPlan)
            && info.sizeofCamResult == sizeof(Cam::CamResult)
            && info.sizeofProgress == sizeof(Cam::Progress)
            && info.sizeofPlanPathSegment == sizeof(Cam::PlanPathSegment)
            && info.sizeofPlanContour == sizeof(Cam::PlanContour)
            && info.sizeofPlanLayerResult == sizeof(Cam::PlanLayerResult)
            && info.sizeofLayerBucket == sizeof(Cam::ToolpathJobInput::LayerBucket)
            && info.sizeofProcessParams == sizeof(Cam::ProcessParams);

        constexpr char kFormat[] =
            "%s: host(version=%d,PathSegment=%zu,Contour=%zu,EntitySnapshot=%zu,"
            "ToolpathJobInput=%zu,CamPlan=%zu,CamResult=%zu) dll(version=%d,"
            "PathSegment=%zu,Contour=%zu,EntitySnapshot=%zu,ToolpathJobInput=%zu,"
            "CamPlan=%zu,CamResult=%zu)";
        const char* const tag = compatible ? "[CAM] ABI self-check OK" : "[CAM] ABI MISMATCH";
        if (compatible)
        {
            qInfo(kFormat, tag, CAM_ABI_VERSION, sizeof(Cam::PathSegment), sizeof(Cam::Contour),
                  sizeof(Cam::EntitySnapshot), sizeof(Cam::ToolpathJobInput), sizeof(Cam::CamPlan),
                  sizeof(Cam::CamResult), info.version, info.sizeofPathSegment, info.sizeofContour,
                  info.sizeofEntitySnapshot, info.sizeofToolpathJobInput, info.sizeofCamPlan,
                  info.sizeofCamResult);
        }
        else
        {
            qCritical(kFormat, tag, CAM_ABI_VERSION, sizeof(Cam::PathSegment), sizeof(Cam::Contour),
                      sizeof(Cam::EntitySnapshot), sizeof(Cam::ToolpathJobInput),
                      sizeof(Cam::CamPlan), sizeof(Cam::CamResult), info.version,
                      info.sizeofPathSegment, info.sizeofContour, info.sizeofEntitySnapshot,
                      info.sizeofToolpathJobInput, info.sizeofCamPlan, info.sizeofCamResult);
            qCritical("[CAM] nested sizes: host(Progress=%zu,Segment=%zu,Contour=%zu,Layer=%zu,"
                      "Bucket=%zu,Params=%zu) dll(Progress=%zu,Segment=%zu,Contour=%zu,Layer=%zu,"
                      "Bucket=%zu,Params=%zu)",
                      sizeof(Cam::Progress), sizeof(Cam::PlanPathSegment), sizeof(Cam::PlanContour),
                      sizeof(Cam::PlanLayerResult), sizeof(Cam::ToolpathJobInput::LayerBucket),
                      sizeof(Cam::ProcessParams), info.sizeofProgress, info.sizeofPlanPathSegment,
                      info.sizeofPlanContour, info.sizeofPlanLayerResult, info.sizeofLayerBucket,
                      info.sizeofProcessParams);
        }
        return compatible;
    }

    void logAbiSelfCheck()
    {
        (void)abiCompatible();
    }

    // ============================================================
    //  内部：把 Eg::Cam::Contour 转成 Cam::Contour
    //  ============================================================

    /// 角度单位换算：Engine2D 几何层用弧度，CAM 契约用度
    static double radiansToDegrees(double radians)
    {
        return radians * (180.0 / 3.14159265358979323846);
    }

    static Cam::Contour convertContour(
        const Eg::Cam::Contour& src)
    {
        Cam::Contour out;
        out.closed = src.closed;
        out.hole = src.hole;
        out.sourceEntityId = src.sourceEntityId;
        out.sourceLayerId = src.sourceLayerId;
        out.length = src.length;
        out.segments.reserve(src.segments.size());
        for (const auto& seg : src.segments)
        {
            Cam::PathSegment pseg;
            pseg.type = (seg.type == Eg::Cam::PathSegment::Type::Arc)
                ? Cam::PathSegment::Type::Arc
                : Cam::PathSegment::Type::Line;
            pseg.ptStart = seg.ptStart;
            pseg.ptEnd = seg.ptEnd;
            pseg.ptCenter = seg.ptCenter;
            pseg.dRadius = seg.dRadius;
            pseg.dStartAngle = radiansToDegrees(seg.dStartAngle);
            pseg.dEndAngle = radiansToDegrees(seg.dEndAngle);
            pseg.counterClockwise = seg.counterClockwise;
            pseg.closed = seg.closed;
            out.segments.push_back(pseg);
        }
        return out;
    }

    static Cam::ProcessParams convertProcessParams(
        const Eg::ProcessParams& src,
        double fallbackRapidSpeedMmPerSec,
        double fallbackChordToleranceMm)
    {
        Cam::ProcessParams out;
        out.powerPercent = src.powerPercent;
        out.frequencyHz = src.frequencyHz;
        out.pulseWidthUs = src.pulseWidthUs;
        out.waveformIndex = src.waveformIndex;
        out.speedMmPerSec = src.speedMmPerSec;
        // Engine 约定 rapidSpeed=0 表示使用工程默认值；CAM 只接受具体数值，
        // 因此在这里归一化，避免默认配置被 CAM 的 valid() 判为非法
        out.rapidSpeedMmPerSec = src.rapidSpeedMmPerSec > 0.0
            ? src.rapidSpeedMmPerSec
            : (fallbackRapidSpeedMmPerSec > 0.0 ? fallbackRapidSpeedMmPerSec : 300.0);
        out.passes = src.passes;
        out.enabled = src.enabled;
        // Eg::ProcessParams 没有弦高字段，使用作业级 ToolpathJobSpec 的容差
        out.chordToleranceMm = fallbackChordToleranceMm > 0.0
            ? fallbackChordToleranceMm : 0.01;
        return out;
    }

#ifdef BUILD_RASTER
    // ============================================================
    //  位图装配：取图 → 配方 → 单位换算 → Raster 出扫描线段
    //  CAM 只消费换算后的毫米坐标，不重新读取位图
    // ============================================================

    /// 像素坐标 → 用户坐标（双线性四点映射，兼容旋转/斜切）
    static Ut::Vec2d mapImagePixel(const Eg::AprImage& image, double u, double v)
    {
        const double fu = image.nWidth > 0 ? u / static_cast<double>(image.nWidth) : 0.0;
        const double fv = image.nHeight > 0 ? v / static_cast<double>(image.nHeight) : 0.0;
        const Ut::Vec2d axisU = image.topRight - image.topLeft;
        const Ut::Vec2d axisV = image.bottomLeft - image.topLeft;
        return Ut::Vec2d(image.topLeft.x() + axisU.x() * fu + axisV.x() * fv,
                         image.topLeft.y() + axisU.y() * fu + axisV.y() * fv);
    }

    /// Eg::ProcessParams → RasterScanlineParams；线距按像素当量换算成像素
    static RasterScanlineParams makeScanlineParams(const Eg::AprImage& image,
                                                   const Eg::ProcessParams& process)
    {
        const double pitchX = image.pixelPitchMmX();
        const double pitchY = image.pixelPitchMmY();
        // 行距沿图像纵向（跨行）展开，必须用 Y 当量；各向异性图用 X 当量
        // 会让实际行距放大 pitchY/pitchX 倍，造成漏刻。
        const double pitchForSpacing = pitchY > 0.0 ? pitchY : pitchX;

        RasterScanlineParams params{};
        params.structSize = sizeof(RasterScanlineParams);
        const double spacingMm = process.fillIntervalMm > 0.0 ? process.fillIntervalMm : 0.1;
        params.lineSpacing = pitchForSpacing > 0.0 ? spacingMm / pitchForSpacing : spacingMm;
        params.angleDeg = process.fillAngleDeg;
        params.passes = process.passes > 0 ? process.passes : 1;
        params.speed = process.speedMmPerSec;
        params.powerMin = 0.0;
        params.powerMax = process.powerPercent / 100.0;
        params.bidirectional = process.fillMode == Eg::FillMode::Zigzag ? 1 : 0;
        params.overscan = 0.0;
        // 仅上下文（Raster 库不据此换算坐标），各向异性图给横向值
        params.pixelPitchMm = pitchX > 0.0 ? pitchX : pitchY;
        return params;
    }

    static size_t bytesPerPixelOf(Eg::AprPixelFormat format)
    {
        switch (format)
        {
        case Eg::AprPixelFormat::Gray8: return 1;
        case Eg::AprPixelFormat::RGB24: return 3;
        case Eg::AprPixelFormat::RGBA32: return 4;
        default: return 0;
        }
    }

    /// 已配置但 CAM 路径不消费的工艺项：与旧编译链路告警口径保持一致，
    /// 避免用户"配了参数却没生效"而界面毫无提示。
    static std::vector<std::string> collectIgnoredProcessDetails(
        const Cam::ToolpathJobInput& input, const ILayerQuery* layers,
        const ToolpathJobSpec& spec)
    {
        bool passStrategy = false;
        bool focusOffset = false;
        bool cornerIgnored = false;

        for (const auto& bucket : input.layers)
        {
            if (bucket.entities.empty())
            {
                continue;
            }
            const auto pit = spec.layerParams.constFind(bucket.layerId);
            const Eg::ProcessParams& egParams = pit != spec.layerParams.constEnd()
                ? static_cast<const Eg::ProcessParams&>(pit.value())
                : static_cast<const Eg::ProcessParams&>(spec.defaultParams);
            focusOffset = focusOffset || egParams.focusOffsetMm != 0.0;
            if (layers == nullptr)
            {
                continue;
            }
            Eg::ProcessDetail detail;
            if (!layers->layerProcessDetail(bucket.layerId, detail))
            {
                continue;
            }
            // commonEdge / powerCurve 已完整接线；corner 只实现了 strategy=2 降速，
            // 其它策略（如圆角过渡）或因子边界 1 即使下传也不会生效，仍须告警。
            const bool cornerConfigured = detail.hasCorner && detail.corner.strategy != 0;
            const bool cornerEffective = detail.hasCorner && detail.corner.strategy == 2
                && detail.corner.slowdownFactor > 0.0 && detail.corner.slowdownFactor < 1.0;
            cornerIgnored = cornerIgnored || (cornerConfigured && !cornerEffective);
            passStrategy = passStrategy ||
                (detail.hasPassStrategy && (detail.passStrategy.adaptiveThickness ||
                                            detail.passStrategy.totalDepthLayers > 1));
        }

        std::vector<std::string> out;
        auto add = [&out](bool configured, const char* name) {
            if (configured) out.emplace_back(name);
        };
        add(cornerIgnored, "corner");
        add(passStrategy, "passStrategy");
        add(focusOffset, "focusOffsetMm");
        return out;
    }

    /// AprImage 像素 → 8 位灰度：RGB24 按 R,G,B 解释，RGBA32 先按白底合成 alpha
    static bool imageToGray8(const Eg::AprImage& image, std::vector<uint8_t>& gray)
    {
        gray.clear();
        const size_t pixelCount =
            static_cast<size_t>(image.nWidth) * static_cast<size_t>(image.nHeight);
        const size_t expectedBpp = bytesPerPixelOf(image.ePixelFormat);
        if (pixelCount == 0 || expectedBpp == 0)
        {
            return false;
        }
        // 必须严格相等：只检查 >= pixelCount 会让 RGB24/RGBA32 的截断缓冲通过，
        // 随后逐像素读 p[1]/p[2]/p[3] 越界；整数倍以外还会把相邻像素当通道。
        if (image.pixelDataSize() != pixelCount * expectedBpp)
        {
            return false;
        }
        const size_t bytesPerPixel = expectedBpp;
        const uint8_t* src = image.pixelData();
        if (src == nullptr)
        {
            return false;
        }

        // 与 OpenCV RGB2GRAY 同权重，保证同一张图在这里与 Raster 内部得到同一灰度
        const double weightR = 0.299;
        const double weightG = 0.587;
        const double weightB = 0.114;
        auto clampByte = [](double value)
        {
            if (value <= 0.0) return static_cast<uint8_t>(0);
            if (value >= 255.0) return static_cast<uint8_t>(255);
            return static_cast<uint8_t>(value + 0.5);
        };

        gray.resize(pixelCount);
        for (size_t i = 0; i < pixelCount; ++i)
        {
            const uint8_t* p = src + i * bytesPerPixel;
            switch (image.ePixelFormat)
            {
            case Eg::AprPixelFormat::Gray8:
                gray[i] = p[0];
                break;
            case Eg::AprPixelFormat::RGB24:
                gray[i] = clampByte(weightR * p[0] + weightG * p[1] + weightB * p[2]);
                break;
            case Eg::AprPixelFormat::RGBA32:
            {
                // 透明区域按白纸处理，避免全透明像素被当成纯黑而出光
                const double alpha = static_cast<double>(p[3]) / 255.0;
                const double r = p[0] * alpha + 255.0 * (1.0 - alpha);
                const double g = p[1] * alpha + 255.0 * (1.0 - alpha);
                const double b = p[2] * alpha + 255.0 * (1.0 - alpha);
                gray[i] = clampByte(weightR * r + weightG * g + weightB * b);
                break;
            }
            default:
                gray.clear();
                return false;
            }
        }
        return true;
    }

    /// 把位图实体装配为 CAM 扫描线段（像素坐标在冲压前换算成 mm）
    /// 返回 false 表示扫描线未完整装配，具体原因写入 snapshot.unmachinableReason
    static bool fillRasterScanlines(const Eg::AprImage& image,
                                    const Eg::ProcessParams& process,
                                    Cam::EntitySnapshot& snapshot)
    {
        std::vector<uint8_t> gray;
        if (!imageToGray8(image, gray))
        {
            snapshot.unmachinableReason = "unsupported raster pixel format";
            return false;
        }

        RasterImageView view{};
        view.structSize = sizeof(RasterImageView);
        view.width = image.nWidth;
        view.height = image.nHeight;
        view.channels = 1;
        view.format = RASTER_FORMAT_GRAY8;
        view.data = gray.data();
        view.stride = 0;

        RasterImage rasterImage = nullptr;
        const RasterStatus createStatus = Raster_CreateImageFromView(&view, &rasterImage);
        if (createStatus != RASTER_OK || rasterImage == nullptr)
        {
            snapshot.unmachinableReason = Raster_StatusText(createStatus);
            return false;
        }

        const RasterScanlineParams params = makeScanlineParams(image, process);
        RasterJobList jobs = nullptr;
        const RasterStatus status = Raster_ScanlineJobs(rasterImage, &params, &jobs);
        Raster_DestroyImage(rasterImage);
        if (status != RASTER_OK || jobs == nullptr)
        {
            snapshot.unmachinableReason = Raster_StatusText(status);
            return false;
        }

        int32_t count = 0;
        Raster_JobListCount(jobs, &count);
        snapshot.scanlines.reserve(static_cast<size_t>(count));
        for (int32_t i = 0; i < count; ++i)
        {
            RasterScanlineSegment seg{};
            const RasterStatus segmentStatus = Raster_JobListGet(jobs, i, &seg);
            if (segmentStatus != RASTER_OK)
            {
                // 部分读取失败不能当成完整结果：保留已读段，同时写明失败位置与原因
                snapshot.unmachinableReason = std::string("scanline read failed at index ") +
                                              std::to_string(i) + "/" + std::to_string(count) + ": " +
                                              Raster_StatusText(segmentStatus);
                Raster_DestroyJobList(jobs);
                return false;
            }
            Cam::ScanlineSegment line;
            line.ptStart = mapImagePixel(image, seg.x0, seg.y);
            line.ptEnd = mapImagePixel(image, seg.x1, seg.y1);
            line.powerPercent = seg.laserOn != 0 ? seg.power * 100.0 : 0.0;
            line.speedMmPerSec = seg.speed;
            line.passIndex = seg.pass;
            // Raster 在反向行已经交换了端点，ptStart→ptEnd 本身就是行进方向；
            // CAM 的 dir=-1 表示"相对端点反向走"，原样透传会让 CamCore 再翻一次，
            // 蛇形扫描退化为单向并在每行之间插入全宽空移。
            line.dir = 1;
            line.laserOn = seg.laserOn != 0;
            snapshot.scanlines.push_back(line);
        }
        Raster_DestroyJobList(jobs);
        snapshot.unmachinableReason.clear();
        return true;
    }
#endif

    // ============================================================
    //  buildJobInput 主实现
    // ============================================================

    Cam::ToolpathJobInput buildJobInput(
        const Eg::SceneManager& scene,
        const ILayerQuery* layers,
        const ToolpathJobSpec& spec)
    {
        Cam::ToolpathJobInput input;

        // 首次构造输入时做一次 ABI 自检（后续调用直接返回）
        logAbiSelfCheck();

        // ---- 作业标识 ----
        std::strncpy(input.jobId, spec.jobId.toUtf8().constData(), sizeof(input.jobId) - 1);
        input.jobId[sizeof(input.jobId) - 1] = '\0';

        // ---- 全局设置 ----
        input.selectionOnly = spec.selectionOnly;
        input.selectionCount = (int32_t)spec.selectedEntityIds.size();
        input.emitArcs = spec.emitArcs;
        input.skipHiddenLayers = spec.skipHiddenLayers;
        input.skipLockedLayers = spec.skipLockedLayers;
        input.emitTrailingLaserOff = spec.emitTrailingLaserOff;
        input.failOnUnmachinable = spec.failOnUnmachinableEntity;
        input.optimizeTravel = spec.defaultParams.contourOrdering == 1;

        // 坐标系：输入全程用户坐标，桥接层不做任何机器坐标变换；
        // "用户坐标 → 机器坐标"由 Main 侧发射器在 M2 一步完成

        // ---- 选集：selectionOnly=true 时构造 set ----
        std::unordered_set<int64_t> selectedIds;
        if (input.selectionOnly)
        {
            for (int64_t id : spec.selectedEntityIds)
            {
                selectedIds.insert(id);
            }
        }

        // ---- 图层顺序（加工顺序，不来自 SceneManager 图元自然顺序）----
        std::vector<int> layerOrder;
        if (layers)
        {
            layerOrder = layers->machiningLayerOrder();
        }

        // ---- 先为每个图层创建空的 LayerBucket ----
        auto layerBucketFor = [&](int layerId) -> Cam::ToolpathJobInput::LayerBucket& {
            for (auto& lb : input.layers)
            {
                if (lb.layerId == layerId) return lb;
            }
            Cam::ToolpathJobInput::LayerBucket lb;
            lb.layerId = layerId;
            if (layers)
            {
                lb.visible = layers->isLayerVisible(layerId);
                lb.locked = layers->isLayerLocked(layerId);
                lb.outputEnabled = layers->isLayerOutput(layerId);
            }
            // 工艺参数：显式覆盖优先，否则默认
            auto it = spec.layerParams.constFind(layerId);
            const bool hasLayerOverride = it != spec.layerParams.constEnd();
            lb.params = convertProcessParams(
                hasLayerOverride
                    ? static_cast<const Eg::ProcessParams&>(it.value())
                    : static_cast<const Eg::ProcessParams&>(spec.defaultParams),
                spec.rapidSpeedMmPerSec,
                spec.chordToleranceMm);
            // 逐层 contourOrdering 只在该层有显式覆盖时生效；-1 = 继承作业级开关
            lb.optimizeTravel = hasLayerOverride
                ? static_cast<int8_t>(it.value().contourOrdering == 1 ? 1 : 0)
                : static_cast<int8_t>(-1);
            input.layers.push_back(std::move(lb));
            return input.layers.back();
        };

        // ---- 遍历所有图元，分桶 ----
        // 轮廓先以 Engine2D 类型暂存：内外环归属与割缝补偿都需要跨图元统一计算，
        // 因此不能在单图元转换时立刻定型
        std::unordered_map<uint64_t, std::vector<Eg::Cam::Contour>> egContoursByEntity;
        auto allEntities = scene.getAllEntities();
        for (const auto* entity : allEntities)
        {
            if (!entity || !entity->isValid()) continue;

            // 选集过滤（桥接层就过滤掉，CAM 内部看不到这些）
            if (input.selectionOnly && selectedIds.find(entity->id) == selectedIds.end())
            {
                continue;
            }

            const int layerId = layers ? layers->getEntityLayer(entity) : 0;
            auto& bucket = layerBucketFor(layerId);

            Cam::EntitySnapshot snapshot;
            snapshot.entityId = entity->id;
            snapshot.layerId = layerId;
            // 图元级隐藏/锁定必须透传，CAM 内按 skipHidden/skipLocked 过滤
            snapshot.visible = entity->visible();
            snapshot.locked = entity->locked();

            // 几何提取：加工链路的唯一入口
            Eg::Cam::ExtractOptions extractOpts;
            extractOpts.geometry.dDiscretize = spec.chordToleranceMm;
            const Eg::Cam::ExtractResult extracted = Eg::Cam::GeometryExtractor::extract(entity, extractOpts);

            // 提取器给出的不可加工原因必须透传，避免 CAM 只能看到「少了一块」却说不清为什么
            if (extracted.reason != nullptr)
            {
                snapshot.unmachinableReason = extracted.reason;
            }

            switch (extracted.kind)
            {
            case Eg::Cam::GeometryKind::Contour:
            {
                snapshot.kind = Cam::EntitySnapshot::GeometryKind::Contour;
                egContoursByEntity[entity->id] = extracted.contours;
                break;
            }
            case Eg::Cam::GeometryKind::Point:
            {
                snapshot.kind = Cam::EntitySnapshot::GeometryKind::Point;
                snapshot.point = extracted.point;
                break;
            }
            case Eg::Cam::GeometryKind::Fillable:
            {
                snapshot.kind = Cam::EntitySnapshot::GeometryKind::Fillable;
                // 边界环也塞进去，CAM M0 会跳过，但结构上完整
                for (const auto& contour : extracted.contours)
                {
                    snapshot.fillRegion.boundaries.push_back(convertContour(contour));
                }
                break;
            }
            case Eg::Cam::GeometryKind::Raster:
            {
                snapshot.kind = Cam::EntitySnapshot::GeometryKind::Raster;
#ifdef BUILD_RASTER
                // 位图实体：主程序负责取图/配方/换算，Raster 出段，CAM 只编排运动
                if (entity != nullptr && entity->eType == Eg::EType::IMAGE)
                {
                    const Eg::AprImage* image = static_cast<const Eg::AprImage*>(entity);
                    auto it = spec.layerParams.constFind(layerId);
                    const Eg::ProcessParams& process =
                        (it != spec.layerParams.constEnd())
                            ? static_cast<const Eg::ProcessParams&>(it.value())
                            : static_cast<const Eg::ProcessParams&>(spec.defaultParams);
                    if (!fillRasterScanlines(*image, process, snapshot))
                    {
                        // 扫描线未完整装配：显式按不可加工上抛并保留原因，
                        // 不能把截断后的部分刀路当成完整结果
                        snapshot.kind = Cam::EntitySnapshot::GeometryKind::Unsupported;
                        qWarning("[CAM] raster scanline assembly failed: entity=%llu reason=%s",
                                 static_cast<unsigned long long>(entity->id),
                                 snapshot.unmachinableReason.c_str());
                    }
                }
                else
                {
                    snapshot.unmachinableReason = "raster entity is not AprImage";
                }
#else
                snapshot.unmachinableReason = "raster scanline assembly requires BUILD_RASTER";
#endif
                break;
            }
            case Eg::Cam::GeometryKind::Container:
                // 容器本身没有几何，跳过
                continue;
            case Eg::Cam::GeometryKind::Unsupported:
            default:
                // 提取器明确判定不可加工：保持 Unsupported，由 CAM 计入清单并报错，
                // 不得降级成 Contour 静默加工（与 v1 MotionPlanCompiler 语义一致）
                snapshot.kind = Cam::EntitySnapshot::GeometryKind::Unsupported;
                break;
            }

            bucket.entities.push_back(std::move(snapshot));
        }

        // ---- 内外环归属与割缝补偿：按图层跨图元统一处理 ----
        for (auto& bucket : input.layers)
        {
            // 1) 真正计算 hole：区域内所有闭合轮廓一起做嵌套解析
            std::vector<Eg::Cam::Contour> flatContours;
            std::vector<Eg::Cam::Contour*> contourSlots;
            for (auto& snapshot : bucket.entities)
            {
                if (snapshot.kind != Cam::EntitySnapshot::GeometryKind::Contour)
                {
                    continue;
                }
                auto it = egContoursByEntity.find(snapshot.entityId);
                if (it == egContoursByEntity.end())
                {
                    continue;
                }
                for (auto& contour : it->second)
                {
                    contourSlots.push_back(&contour);
                    flatContours.push_back(contour);
                }
            }
            if (!flatContours.empty())
            {
                Eg::Cam::ContourContainment::fillHoleFlags(flatContours);
                for (std::size_t i = 0; i < flatContours.size(); ++i)
                {
                    *contourSlots[i] = flatContours[i];
                }
            }

            // 2) 割缝参数下传：真正的等距偏置由 CAM 内完成（割缝是 CAM M1 的职责）。
            //    Engine 的 kerfMm 是单边补偿量，CAM 契约为总缝宽，因此 width = 2*|kerfMm|；
            //    正负号映射为 Outside/Inside，保持既有语义
            const Eg::ProcessParams& egParams = [&]() -> const Eg::ProcessParams& {
                auto it = spec.layerParams.constFind(bucket.layerId);
                return (it != spec.layerParams.constEnd())
                    ? static_cast<const Eg::ProcessParams&>(it.value())
                    : static_cast<const Eg::ProcessParams&>(spec.defaultParams);
            }();
            const double kerfHalf = std::fabs(egParams.kerfMm);
            bucket.kerf.enabled = kerfHalf > 0.0;
            bucket.kerf.widthMm = kerfHalf * 2.0;
            bucket.kerf.side = egParams.kerfMm >= 0.0 ? 0 : 1;
            if (bucket.kerf.enabled)
            {
                qInfo("[CAM] kerf params transferred: layer=%d width=%.3fmm side=%d",
                    bucket.layerId, bucket.kerf.widthMm, bucket.kerf.side);
            }

            // 引入线 mode 语义按来源显式转换：Eg 历史值里的 3 在生产链是切线，
            // 直接赋给 CAM 会被当成真正的圆弧，同一份档案两条编译链几何不同。
            bucket.leadInOut.enabled = egParams.leadInEnabled && egParams.leadInLengthMm > 0.0;
            bucket.leadInOut.leadInLengthMm = egParams.leadInLengthMm;
            bucket.leadInOut.leadInMode = Eg::CamModeFromLeadInMode(
                Eg::LeadInModeFromLegacyProcessMode(egParams.leadInMode));
            bucket.leadInOut.leadInAngleDeg = egParams.leadInAngleDeg;
            bucket.leadInOut.leadOutLengthMm = 0.0;
            bucket.leadInOut.leadOutMode = bucket.leadInOut.leadInMode;
            bucket.leadInOut.leadOutAngleDeg = bucket.leadInOut.leadInAngleDeg;

            // 基础 ProcessParams 中的填充设置直接进入 FillRegion；CAM 只消费毫米坐标，
            // 不重新读取 Engine2D 或图片数据。
            for (auto& snapshot : bucket.entities)
            {
                if (snapshot.kind == Cam::EntitySnapshot::GeometryKind::Fillable)
                {
                    snapshot.fillRegion.scanAngleDeg = egParams.fillAngleDeg;
                    snapshot.fillRegion.lineSpacing = egParams.fillIntervalMm;
                }
            }

            // 穿孔属于作业规格的独立细节，按图层覆盖回退到默认值。
            const Eg::PierceSpec& pierce = [&]() -> const Eg::PierceSpec& {
                auto it = spec.layerPierce.constFind(bucket.layerId);
                return it != spec.layerPierce.constEnd() ? it.value() : spec.defaultPierce;
            }();
            bucket.pierce.enabled = pierce.enabled;
            bucket.pierce.pierceDelayUs = pierce.pierceDelayUs;
            bucket.pierce.piercePowerPercent = pierce.piercePowerPercent;
            bucket.pierce.pierceSpeedMmPerSec = pierce.pierceSpeedMmPerSec;
            bucket.pierce.pierceCount = std::max<int32_t>(1, pierce.pierceCount);
            bucket.pierce.dwellUs = pierce.dwellUs;
            bucket.pierce.pierceOffsetMm = pierce.pierceOffsetMm;
            bucket.pierce.prePierced = pierce.prePierced;

            // 工艺细节按图层显式配置下传：hasXxx=false 表示继承，
            // 一律保持 CAM 侧的默认值（关闭），避免用构造默认值冒充用户配置。
            Eg::ProcessDetail detail;
            const bool hasDetail = layers != nullptr
                && layers->layerProcessDetail(bucket.layerId, detail);

            if (hasDetail && detail.hasPowerCurve)
            {
                const Eg::PowerCurveSpec& src = detail.powerCurve;
                bucket.powerCurve.enabled = src.enabled;
                bucket.powerCurve.startTransitionMm = src.startTransitionMm;
                bucket.powerCurve.endTransitionMm = src.endTransitionMm;
                bucket.powerCurve.transitionMinPowerPercent = src.transitionMinPowerPercent;
                for (const Eg::PowerCurvePointSpec& p : src.points)
                {
                    Cam::PowerCurvePoint cp;
                    cp.speedMmPerSec = p.speedMmPerSec;
                    cp.powerPercent = p.powerPercent;
                    bucket.powerCurve.points.push_back(cp);
                }
            }
            if (hasDetail && detail.hasCorner)
            {
                bucket.corner.strategy = detail.corner.strategy;
                bucket.corner.radiusMm = detail.corner.radiusMm;
                bucket.corner.overcutMm = detail.corner.overcutMm;
                bucket.corner.slowdownFactor = detail.corner.slowdownFactor;
            }
            if (hasDetail && detail.hasCommonEdge)
            {
                bucket.commonEdge.enabled = detail.commonEdge.enabled;
                bucket.commonEdge.toleranceMm = detail.commonEdge.toleranceMm;
            }

            // 3) 定型为 CAM 轮廓
            for (auto& snapshot : bucket.entities)
            {
                if (snapshot.kind != Cam::EntitySnapshot::GeometryKind::Contour)
                {
                    continue;
                }
                auto it = egContoursByEntity.find(snapshot.entityId);
                snapshot.contours.clear();
                if (it == egContoursByEntity.end())
                {
                    continue;
                }
                for (const auto& contour : it->second)
                {
                    snapshot.contours.push_back(convertContour(contour));
                }
            }
        }

        // ---- 按图层顺序重排 LayerBucket ----
        // 以 ILayerQuery::machiningLayerOrder 为准（未自定义时等于显示顺序），
        // 不在 layerOrder 里的图层补在末尾
        if (!layerOrder.empty())
        {
            std::vector<Cam::ToolpathJobInput::LayerBucket> ordered;
            ordered.reserve(input.layers.size());
            std::vector<bool> consumed(input.layers.size(), false);
            for (int lid : layerOrder)
            {
                for (size_t i = 0; i < input.layers.size(); ++i)
                {
                    if (!consumed[i] && input.layers[i].layerId == lid)
                    {
                        ordered.push_back(std::move(input.layers[i]));
                        consumed[i] = true;
                        break;
                    }
                }
            }
            for (size_t i = 0; i < input.layers.size(); ++i)
            {
                if (!consumed[i])
                {
                    ordered.push_back(std::move(input.layers[i]));
                }
            }
            input.layers = std::move(ordered);
        }

        input.ignoredProcessDetails = collectIgnoredProcessDetails(input, layers, spec);
        return input;
    }

}  // namespace CamBridge
