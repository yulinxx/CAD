/**
 * @file CamBridgeTests.cpp
 * @brief CAM 桥接层回归测试（仅在 BUILD_CAM=ON 时编入 MainTests）。
 *
 * 覆盖两条曾经会直接导致「默认配置报 InvalidParams」的契约：
 *   1. Engine 的 rapidSpeed=0（0=工程默认）必须被桥接层归一化为具体数值；
 *   2. 图元级 visible/locked 与图层工艺 enabled 必须透传给 CAM 并参与过滤。
 */

#include <gtest/gtest.h>

#include "CAM/CamCore.h"
#include "CAM/ToolpathJobInput.h"

#include "CAM/CamInputBridge.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/AprEntity/AprArc.h"
#include "Engine2D/AprEntity/AprImage.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine/Process/ProcessModel.h"
#include "Hardware/ToolpathJobSpec.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace
{
    /// 往场景里加一条折线，返回场景内的那一份图元
    Eg::AprEntity* addPolyline(Eg::SceneManager& scene)
    {
        Eg::AprLine line;
        line.setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0, 0.0), Ut::Vec2d(10.0, 10.0) });
        Eg::SceneWriteGateway::addEntity(scene, &line);

        const std::vector<Eg::AprEntity*> all = scene.getAllEntities();
        return all.empty() ? nullptr : all.back();
    }

    /// 加一张横向灰度阶梯图：物理尺寸固定 25.4mm × 25.4mm，像素数由 DPI 决定
    Eg::AprEntity* addGradientImage(Eg::SceneManager& scene, int pixels)
    {
        Eg::AprImage image;
        image.nWidth = pixels;
        image.nHeight = pixels;
        image.ePixelFormat = Eg::AprPixelFormat::Gray8;
        image.topLeft = Ut::Vec2d(0.0, 0.0);
        image.topRight = Ut::Vec2d(25.4, 0.0);
        image.bottomLeft = Ut::Vec2d(0.0, -25.4);
        image.bottomRight = Ut::Vec2d(25.4, -25.4);

        std::vector<unsigned char> data(static_cast<size_t>(pixels) * static_cast<size_t>(pixels), 0);
        for (int y = 0; y < pixels; ++y) {
            for (int x = 0; x < pixels; ++x) {
                data[static_cast<size_t>(y) * static_cast<size_t>(pixels) + static_cast<size_t>(x)] =
                    static_cast<unsigned char>(pixels > 1 ? (x * 255) / (pixels - 1) : 0);
            }
        }
        image.setPixelDataVector(data);
        Eg::SceneWriteGateway::addEntity(scene, &image);

        const std::vector<Eg::AprEntity*> all = scene.getAllEntities();
        return all.empty() ? nullptr : all.back();
    }

    /// 扫描线段在用户坐标下的包围盒
    void scanlineBounds(const std::vector<Cam::ScanlineSegment>& lines, double& widthMm,
                        double& heightMm)
    {
        double minX = 1e9;
        double maxX = -1e9;
        double minY = 1e9;
        double maxY = -1e9;
        for (const auto& line : lines) {
            minX = std::min(minX, std::min(line.ptStart.x(), line.ptEnd.x()));
            maxX = std::max(maxX, std::max(line.ptStart.x(), line.ptEnd.x()));
            minY = std::min(minY, std::min(line.ptStart.y(), line.ptEnd.y()));
            maxY = std::max(maxY, std::max(line.ptStart.y(), line.ptEnd.y()));
        }
        widthMm = maxX - minX;
        heightMm = maxY - minY;
    }
}

TEST(CamBridgeTests, DefaultProcessParams_NormalizedAndCompilable)
{
    Eg::SceneManager scene;
    ASSERT_NE(addPolyline(scene), nullptr);

    // ToolpathJobSpec 默认 params.rapidSpeedMmPerSec = 0（Engine 约定 = 工程默认）
    ToolpathJobSpec spec;
    ASSERT_EQ(spec.defaultParams.rapidSpeedMmPerSec, 0.0);

    Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());

    const Cam::ProcessParams& params = input.layers.front().params;
    EXPECT_GT(params.rapidSpeedMmPerSec, 0.0);
    EXPECT_NEAR(params.rapidSpeedMmPerSec, spec.rapidSpeedMmPerSec, 1e-9);
    EXPECT_TRUE(params.valid());

    Cam::CamPlan plan;
    Cam::CamResult result;
    Cam::CamResult actual = Cam::compile(input, plan, nullptr, &result);
    EXPECT_TRUE(actual.ok);
    EXPECT_EQ(actual.error, Cam::CamError::Ok);
    EXPECT_FALSE(plan.layers.empty());
}

TEST(CamBridgeTests, ArcAngles_ConvertedFromRadiansToDegrees)
{
    const double kPi = 3.14159265358979323846;

    Eg::SceneManager scene;
    Eg::AprArc arc;
    arc.basePoint = Ut::Vec2d(0.0, 0.0);
    arc.dRadius = 10.0;
    // 几何层角度单位是弧度：四分之一圆弧
    arc.dStartAngle = 0.0;
    arc.dEndAngle = kPi * 0.5;
    Eg::SceneWriteGateway::addEntity(scene, &arc);

    ToolpathJobSpec spec;
    Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    ASSERT_FALSE(input.layers.front().entities.empty());

    const Cam::EntitySnapshot& snapshot = input.layers.front().entities.front();
    ASSERT_EQ(snapshot.kind, Cam::EntitySnapshot::GeometryKind::Contour);
    ASSERT_EQ(snapshot.contours.size(), 1u);
    ASSERT_FALSE(snapshot.contours.front().segments.empty());

    // 桥接层是唯一换算点：进入 CAM 时角度必须变成度
    const Cam::PathSegment& segment = snapshot.contours.front().segments.back();
    ASSERT_EQ(segment.type, Cam::PathSegment::Type::Arc);
    EXPECT_NEAR(segment.dStartAngle, 0.0, 1e-9);
    EXPECT_NEAR(segment.dEndAngle, 90.0, 1e-9);

    Cam::CamPlan plan;
    Cam::CamResult result;
    Cam::CamResult actual = Cam::compile(input, plan, nullptr, &result);
    ASSERT_TRUE(actual.ok);
    ASSERT_FALSE(plan.layers.empty());
    // 四分之一圆弧长 = r * π/2
    EXPECT_NEAR(plan.totalCuttingLengthMm, 10.0 * kPi * 0.5, 1e-6);
}

TEST(CamBridgeTests, EntityVisibleAndLocked_ArePassedThrough)
{
    Eg::SceneManager scene;
    Eg::AprEntity* entity = addPolyline(scene);
    ASSERT_NE(entity, nullptr);

    entity->setVisible(false);
    entity->setLocked(true);

    ToolpathJobSpec spec;
    ASSERT_TRUE(spec.skipHiddenLayers);
    ASSERT_TRUE(spec.skipLockedLayers);

    Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    ASSERT_FALSE(input.layers.front().entities.empty());

    const Cam::EntitySnapshot& snapshot = input.layers.front().entities.front();
    EXPECT_FALSE(snapshot.visible);
    EXPECT_TRUE(snapshot.locked);

    // 两项跳过开关都生效后，作业内没有可加工内容
    Cam::CamPlan plan;
    Cam::CamResult result;
    Cam::CamResult actual = Cam::compile(input, plan, nullptr, &result);
    EXPECT_FALSE(actual.ok);
    EXPECT_EQ(actual.error, Cam::CamError::EmptyJob);
}

TEST(CamBridgeTests, RasterEntity_AssembledToScanlines)
{
#ifndef BUILD_RASTER
    // 位图 → 扫描线的装配在 CamInputBridge 里按 BUILD_RASTER 条件编译。
    // Raster 子模块未初始化时该装配不参与构建，图元只会落到哨兵尺寸，
    // 这里必须显式跳过，而不是伪装成一次「装配失败」。
    GTEST_SKIP() << "requires BUILD_RASTER=ON";
#endif
    Eg::SceneManager scene;
    ASSERT_NE(addGradientImage(scene, 96), nullptr);

    ToolpathJobSpec spec;
    spec.defaultParams.fillEnabled = true;
    spec.defaultParams.fillIntervalMm = 1.0;
    spec.defaultParams.fillMode = Eg::FillMode::Raster;
    spec.defaultParams.powerPercent = 80.0;
    spec.defaultParams.speedMmPerSec = 100.0;
    spec.defaultParams.passes = 1;

    Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    ASSERT_FALSE(input.layers.front().entities.empty());

    const Cam::EntitySnapshot& snapshot = input.layers.front().entities.front();
    ASSERT_EQ(snapshot.kind, Cam::EntitySnapshot::GeometryKind::Raster);
    ASSERT_FALSE(snapshot.scanlines.empty());

    // 至少要有出光段和停光段，且坐标已经离开像素域
    int onCount = 0;
    int offCount = 0;
    for (const auto& line : snapshot.scanlines) {
        if (line.laserOn) {
            ++onCount;
        } else {
            ++offCount;
        }
    }
    EXPECT_GT(onCount, 0);
    EXPECT_GT(offCount, 0);

    // CAM 编译后每一条出光扫描线对应一段 cutting，停光线对应 rapid；
    // 允许首段前出现一条把刀头送到图像起点的定位空移
    Cam::CamPlan plan;
    Cam::CamResult result;
    Cam::CamResult actual = Cam::compile(input, plan, nullptr, &result);
    ASSERT_TRUE(actual.ok);
    ASSERT_FALSE(plan.layers.empty());
    ASSERT_FALSE(plan.layers.front().contours.empty());

    int cutCount = 0;
    for (const auto& seg : plan.layers.front().contours.front().segments) {
        if (!seg.isRapid) {
            ++cutCount;
        }
    }
    const int litCount = static_cast<int>(std::count_if(
        snapshot.scanlines.begin(), snapshot.scanlines.end(),
        [](const Cam::ScanlineSegment& line) { return line.laserOn; }));
    EXPECT_EQ(cutCount, litCount);
}

TEST(CamBridgeTests, RasterEntity_SamePhysicalSizeAt96And300Dpi)
{
#ifndef BUILD_RASTER
    GTEST_SKIP() << "requires BUILD_RASTER=ON";
#endif
    auto buildForDpi = [](int pixels, Cam::ToolpathJobInput& input) {
        Eg::SceneManager scene;
        if (addGradientImage(scene, pixels) == nullptr) {
            return false;
        }
        ToolpathJobSpec spec;
        spec.defaultParams.fillEnabled = true;
        spec.defaultParams.fillIntervalMm = 1.0;
        spec.defaultParams.fillMode = Eg::FillMode::Raster;
        spec.defaultParams.powerPercent = 80.0;
        spec.defaultParams.speedMmPerSec = 100.0;
        spec.defaultParams.passes = 1;
        input = CamBridge::buildJobInput(scene, nullptr, spec);
        return !input.layers.empty() && !input.layers.front().entities.empty();
    };

    Cam::ToolpathJobInput at96;
    Cam::ToolpathJobInput at300;
    ASSERT_TRUE(buildForDpi(96, at96));
    ASSERT_TRUE(buildForDpi(300, at300));

    double width96 = 0.0;
    double height96 = 0.0;
    double width300 = 0.0;
    double height300 = 0.0;
    scanlineBounds(at96.layers.front().entities.front().scanlines, width96, height96);
    scanlineBounds(at300.layers.front().entities.front().scanlines, width300, height300);

    // 同一张图物理宽高都是 25.4mm；像素当量不同不应改变毫米尺寸
    EXPECT_NEAR(width96, 25.4, 1e-3);
    EXPECT_NEAR(width300, 25.4, 1e-3);
    EXPECT_NEAR(height96, height300, 0.5);
    EXPECT_GT(height96, 24.0);
    EXPECT_GT(height300, 24.0);
}

TEST(CamBridgeTests, DisabledLayerProcess_SkipsWholeLayer)
{
    Eg::SceneManager scene;
    ASSERT_NE(addPolyline(scene), nullptr);

    ToolpathJobSpec spec;
    const int layerId = 0;

    Eg::ProcessParams disabled;
    disabled.enabled = false;
    spec.layerParams.insert(layerId, disabled);

    Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    EXPECT_FALSE(input.layers.front().params.enabled);

    Cam::CamPlan plan;
    Cam::CamResult result;
    Cam::CamResult actual = Cam::compile(input, plan, nullptr, &result);
    EXPECT_FALSE(actual.ok);
    EXPECT_EQ(actual.error, Cam::CamError::EmptyJob);
}

TEST(CamBridgeTests, AbiSelfCheck_ComparesVersionAndLayout)
{
    // 宿主与 CAM 库由同一次构建产出，必须通过逐字段对照
    EXPECT_TRUE(CamBridge::abiCompatible());
}

TEST(CamBridgeTests, LayerContourOrdering_ExplicitOverrideWins)
{
    Eg::SceneManager scene;
    ASSERT_NE(addPolyline(scene), nullptr);

    ToolpathJobSpec spec;
    spec.defaultParams.contourOrdering = 1;
    Eg::ProcessParams layerOverride;
    layerOverride.contourOrdering = 0;
    spec.layerParams.insert(0, layerOverride);

    Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    EXPECT_TRUE(input.optimizeTravel);                 // 作业级默认值
    EXPECT_EQ(input.layers.front().optimizeTravel, 0); // 图层显式关闭覆盖

    ToolpathJobSpec spec2;
    spec2.defaultParams.contourOrdering = 0;
    Eg::ProcessParams layerOverride2;
    layerOverride2.contourOrdering = 1;
    spec2.layerParams.insert(0, layerOverride2);
    Cam::ToolpathJobInput input2 = CamBridge::buildJobInput(scene, nullptr, spec2);
    ASSERT_FALSE(input2.layers.empty());
    EXPECT_FALSE(input2.optimizeTravel);
    EXPECT_EQ(input2.layers.front().optimizeTravel, 1); // 图层显式开启覆盖
}

TEST(CamBridgeTests, ProcessDetail_WiredPowerCurveCornerAndCommonEdge)
{
    Eg::SceneManager scene;
    Eg::AprEntity* entity = addPolyline(scene);
    ASSERT_NE(entity, nullptr);

    LayerManager layers(&scene);
    const int layerId = layers.getEntityLayer(entity);

    Eg::ProcessModel model;
    Eg::LayerProcessEntry entry;
    entry.layerId = layerId;
    entry.detail.hasPowerCurve = true;
    entry.detail.powerCurve.enabled = true;
    entry.detail.powerCurve.points = { { 100.0, 20.0 }, { 200.0, 50.0 } };
    entry.detail.powerCurve.startTransitionMm = 2.0;
    entry.detail.hasCorner = true;
    entry.detail.corner.strategy = 2;
    entry.detail.corner.slowdownFactor = 0.5;
    entry.detail.hasCommonEdge = true;
    entry.detail.commonEdge.enabled = true;
    entry.detail.commonEdge.toleranceMm = 0.07;
    model.layers.push_back(entry);
    layers.setProcessModel(model);

    ToolpathJobSpec spec;
    const Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, &layers, spec);
    ASSERT_EQ(input.layers.size(), 1u);
    const auto& bucket = input.layers.front();

    EXPECT_TRUE(bucket.powerCurve.enabled);
    ASSERT_EQ(bucket.powerCurve.points.size(), 2u);
    EXPECT_NEAR(bucket.powerCurve.points[0].speedMmPerSec, 100.0, 1e-9);
    EXPECT_NEAR(bucket.powerCurve.points[1].powerPercent, 50.0, 1e-9);
    EXPECT_NEAR(bucket.powerCurve.startTransitionMm, 2.0, 1e-9);
    EXPECT_EQ(bucket.corner.strategy, 2);
    EXPECT_NEAR(bucket.corner.slowdownFactor, 0.5, 1e-9);
    EXPECT_TRUE(bucket.commonEdge.enabled);
    EXPECT_NEAR(bucket.commonEdge.toleranceMm, 0.07, 1e-9);

    // 已接通的工艺不得再上报为"配了没生效"
    EXPECT_TRUE(input.ignoredProcessDetails.empty());
}

TEST(CamBridgeTests, UnsupportedCornerConfig_StillReportedAsIgnored)
{
    auto ignoredFor = [](int32_t strategy, double factor) {
        Eg::SceneManager scene;
        Eg::AprEntity* entity = addPolyline(scene);
        if (entity == nullptr)
        {
            return std::vector<std::string>{};
        }
        LayerManager layers(&scene);
        Eg::ProcessModel model;
        Eg::LayerProcessEntry entry;
        entry.layerId = layers.getEntityLayer(entity);
        entry.detail.hasCorner = true;
        entry.detail.corner.strategy = strategy;
        entry.detail.corner.slowdownFactor = factor;
        model.layers.push_back(entry);
        layers.setProcessModel(model);

        ToolpathJobSpec spec;
        return CamBridge::buildJobInput(scene, &layers, spec).ignoredProcessDetails;
    };

    auto reportsCorner = [](const std::vector<std::string>& details) {
        return std::find(details.begin(), details.end(), "corner") != details.end();
    };

    // 圆角过渡（strategy=1）尚未实现
    EXPECT_TRUE(reportsCorner(ignoredFor(1, 0.5)));
    // 降速策略但因子边界 1.0：CAM 的判定为 0 < factor < 1，同样不生效
    EXPECT_TRUE(reportsCorner(ignoredFor(2, 1.0)));
    EXPECT_TRUE(reportsCorner(ignoredFor(2, 0.0)));
}

TEST(CamBridgeTests, RasterZigzag_DirNormalizedToCamContract)
{
#ifndef BUILD_RASTER
    GTEST_SKIP() << "requires BUILD_RASTER=ON";
#endif
    Eg::SceneManager scene;
    ASSERT_NE(addGradientImage(scene, 32), nullptr);

    ToolpathJobSpec spec;
    spec.defaultParams.fillEnabled = true;
    spec.defaultParams.fillIntervalMm = 1.0;
    spec.defaultParams.fillMode = Eg::FillMode::Zigzag;
    spec.defaultParams.powerPercent = 80.0;
    spec.defaultParams.speedMmPerSec = 100.0;

    const Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    ASSERT_FALSE(input.layers.front().entities.empty());
    const auto& lines = input.layers.front().entities.front().scanlines;
    ASSERT_FALSE(lines.empty());

    // Raster 已在反向行交换端点，桥接层必须把 dir 归一化为 CAM 契约的 +1；
    // 否则 CamCore 会二次反向，蛇形扫描退化为单向。
    bool hasReversedRow = false;
    for (const Cam::ScanlineSegment& line : lines)
    {
        EXPECT_EQ(line.dir, 1);
        if (line.ptStart.x() > line.ptEnd.x() + 1e-9)
        {
            hasReversedRow = true;
        }
    }
    EXPECT_TRUE(hasReversedRow);
}

TEST(CamBridgeTests, RasterAnisotropic_LineSpacingUsesPitchY)
{
#ifndef BUILD_RASTER
    GTEST_SKIP() << "requires BUILD_RASTER=ON";
#endif
    Eg::SceneManager scene;

    // 96×96 像素，横向 25.4mm、纵向 12.7mm —— X/Y 当量相差一倍
    Eg::AprImage image;
    image.nWidth = 96;
    image.nHeight = 96;
    image.ePixelFormat = Eg::AprPixelFormat::Gray8;
    image.topLeft = Ut::Vec2d(0.0, 0.0);
    image.topRight = Ut::Vec2d(25.4, 0.0);
    image.bottomLeft = Ut::Vec2d(0.0, -12.7);
    image.bottomRight = Ut::Vec2d(25.4, -12.7);
    image.setPixelDataVector(std::vector<unsigned char>(96 * 96, 0));
    Eg::SceneWriteGateway::addEntity(scene, &image);

    ToolpathJobSpec spec;
    spec.defaultParams.fillEnabled = true;
    spec.defaultParams.fillIntervalMm = 1.0;
    spec.defaultParams.fillMode = Eg::FillMode::Raster;
    spec.defaultParams.powerPercent = 80.0;
    spec.defaultParams.speedMmPerSec = 100.0;

    const Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    ASSERT_FALSE(input.layers.front().entities.empty());
    const auto& lines = input.layers.front().entities.front().scanlines;
    ASSERT_FALSE(lines.empty());

    // 行距 1mm、物理高度 12.7mm → 约 13 行；误用 X 当量会得到约 26 行
    std::set<long long> rows;
    for (const Cam::ScanlineSegment& line : lines)
    {
        rows.insert(std::llround(line.ptStart.y() * 100.0));
    }
    EXPECT_GE(rows.size(), 10u);
    EXPECT_LE(rows.size(), 16u);
}

TEST(CamBridgeTests, RasterTruncatedPixelBuffer_RejectedAsUnsupported)
{
#ifndef BUILD_RASTER
    GTEST_SKIP() << "requires BUILD_RASTER=ON";
#endif
    Eg::SceneManager scene;

    Eg::AprImage image;
    image.nWidth = 8;
    image.nHeight = 8;
    image.ePixelFormat = Eg::AprPixelFormat::RGB24;  // 每像素应为 3 字节
    image.topLeft = Ut::Vec2d(0.0, 0.0);
    image.topRight = Ut::Vec2d(8.0, 0.0);
    image.bottomLeft = Ut::Vec2d(0.0, -8.0);
    image.bottomRight = Ut::Vec2d(8.0, -8.0);
    // 故意只给每像素 1 字节：旧校验只看 >= pixelCount，会误放并越界读 p[1]/p[2]
    image.setPixelDataVector(std::vector<unsigned char>(8 * 8, 0));
    Eg::SceneWriteGateway::addEntity(scene, &image);

    ToolpathJobSpec spec;
    spec.defaultParams.fillEnabled = true;
    spec.defaultParams.fillIntervalMm = 1.0;
    spec.defaultParams.powerPercent = 80.0;
    spec.defaultParams.speedMmPerSec = 100.0;

    const Cam::ToolpathJobInput input = CamBridge::buildJobInput(scene, nullptr, spec);
    ASSERT_FALSE(input.layers.empty());
    ASSERT_FALSE(input.layers.front().entities.empty());
    const Cam::EntitySnapshot& snapshot = input.layers.front().entities.front();
    EXPECT_EQ(snapshot.kind, Cam::EntitySnapshot::GeometryKind::Unsupported);
    EXPECT_FALSE(snapshot.unmachinableReason.empty());
}
