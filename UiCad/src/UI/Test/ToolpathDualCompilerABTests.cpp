/**
 * @file ToolpathDualCompilerABTests.cpp
 * @brief 两套刀路编译器的同输入对照（A/B 基线采集）
 *
 * 同一份 (SceneManager, ToolpathJobSpec) 分别喂给：
 *   - CamBridge + Cam::compile  → CamPlan
 *   - MotionPlanCompiler        → Hw::MotionPlanView
 * 只比较结构上可比对的字段，输出 ABROW 供基线 CSV 使用。
 * 本测试不修改任何生产实现，只提供收敛前的观测数据。
 */
#ifdef ENABLE_HARDWARE

#include <gtest/gtest.h>

#include "CAM/CamCore.h"
#include "CAM/CamInputBridge.h"
#include "CAM/CamPlan.h"
#include "CAM/ToolpathJobInput.h"

#include "Hardware/Device/HwTypes.h"
#include "Hardware/Device/MotionPlan.h"
#include "Hardware/MotionPlanCompiler.h"
#include "Hardware/ToolpathJobSpec.h"

#include "Engine2D/AprEntity/AprPolygon.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    struct Case
    {
        const char* name;
        double x0;
        double y0;
        double w;
        double h;
        int count;
    };

    void addRect(Eg::SceneManager& scene, double x, double y, double w, double h)
    {
        std::vector<std::unique_ptr<Eg::AprEntity>> batch;
        auto poly = std::make_unique<Eg::AprPolygon>();
        poly->setVertices({ { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } });
        poly->bClosed = true;
        batch.push_back(std::move(poly));
        Eg::SceneWriteGateway::addEntities(scene, std::move(batch));
    }

    double planCuttingLength(const Hw::MotionPlanView& view)
    {
        double total = 0.0;
        Hw::AxisVector prev{};
        for (std::size_t i = 0; i < view.commandCount; ++i)
        {
            const auto& cmd = view.commands[i];
            if ((cmd.op == Hw::MotionOp::LineTo || cmd.op == Hw::MotionOp::ArcTo) && cmd.laserOn &&
                prev.count >= 2 && cmd.target.count >= 2)
            {
                const double dx = cmd.target.v[0] - prev.v[0];
                const double dy = cmd.target.v[1] - prev.v[1];
                total += std::sqrt(dx * dx + dy * dy);
            }
            if (cmd.op == Hw::MotionOp::RapidTo || cmd.op == Hw::MotionOp::LineTo ||
                cmd.op == Hw::MotionOp::ArcTo)
            {
                prev = cmd.target;
            }
        }
        return total;
    }
}

TEST(ToolpathDualCompilerAB, SameSceneProducesComparableMetrics)
{
    const Case cases[] = {
        { "rect_10x10", 0.0, 0.0, 10.0, 10.0, 1 },
        { "rect_20x10", 0.0, 0.0, 20.0, 10.0, 1 },
        { "two_rects", 0.0, 0.0, 10.0, 10.0, 2 },
    };

    std::printf("ABROW,shape,cam_ok,hw_ok,cam_layers,hw_passes,cam_contours,hw_laser_cmds,"
                "hw_rapid_cmds,cam_cut_mm,hw_cut_mm,cam_bounds,hw_bounds\n");

    for (const auto& c : cases)
    {
        Eg::SceneManager scene;
        for (int i = 0; i < c.count; ++i)
        {
            addRect(scene, c.x0 + i * 20.0, c.y0, c.w, c.h);
        }

        ToolpathJobSpec spec;
        spec.jobId = QStringLiteral("toolpath-ab");

        const auto input = CamBridge::buildJobInput(scene, nullptr, spec);
        Cam::CamPlan plan;
        Cam::CamResult camResult = Cam::compile(input, plan);

        Hw::MotionPlanBuilder builder;
        const auto hwResult = MotionPlanCompiler::compile(scene, nullptr, spec, builder);
        const auto view = builder.view();

        int hwLaser = 0;
        int hwRapid = 0;
        for (std::size_t i = 0; i < view.commandCount; ++i)
        {
            const Hw::MotionOp op = view.commands[i].op;
            if ((op == Hw::MotionOp::LineTo || op == Hw::MotionOp::ArcTo) && view.commands[i].laserOn)
            {
                ++hwLaser;
            }
            if (op == Hw::MotionOp::RapidTo)
            {
                ++hwRapid;
            }
        }

        std::printf("ABROW,%s,%d,%d,%d,%d,%d,%d,%d,%.6f,%.6f,%.1fx%.1f,%.1fx%.1f\n",
            c.name,
            camResult.ok ? 1 : 0,
            hwResult.ok ? 1 : 0,
            camResult.layerCount,
            view.header.passCount,
            camResult.contourCount,
            hwLaser,
            hwRapid,
            plan.totalCuttingLengthMm,
            planCuttingLength(view),
            plan.boundsMaxX - plan.boundsMinX,
            plan.boundsMaxY - plan.boundsMinY,
            view.header.boundsMaxX - view.header.boundsMinX,
            view.header.boundsMaxY - view.header.boundsMinY);

        EXPECT_TRUE(camResult.ok) << c.name << ": " << camResult.errorText;
        EXPECT_TRUE(hwResult.ok) << c.name << ": " << hwResult.error.toStdString();
    }
}

#endif  // ENABLE_HARDWARE
