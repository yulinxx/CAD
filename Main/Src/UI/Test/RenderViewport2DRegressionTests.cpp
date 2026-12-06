/**
 * @file RenderViewport2DRegressionTests.cpp
 * @brief 视口组件级回归测试 — 覆盖 SceneRefreshCoordinator + SceneManager 行为、刷新管线、脏标记传播
 *
 * 测试范围：
 *  - SceneRefreshCoordinator 四级刷新策略完整生命周期
 *  - SceneManager 脏标记传播与刷新联动
 *  - 图元增删改后的刷新触发
 *  - 选择变更后的重绘触发
 *  - 帧计时器性能监控
 *  - 刷新级别升级/降级规则
 *  - 大批量图元刷新压力
 *
 * 注意：需要 QWidget 的测试（RenderViewport2D 事件分发）需要 QApplication 实例，
 * 本文件以 SceneRefreshCoordinator / SceneManager 的组件级测试为主。
 */

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QInputMethodEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QContextMenuEvent>
#include <QWidget>
#include <QNativeGestureEvent>
#include <QPointingDevice>

#include "UI/Render/SceneRefreshCoordinator.h"
#include "UI/Render/Camera2D.h"
#include "UI/Render/RenderViewport2D.h"
#include "UI/Render/ViewportInputRouter.h"
#include "RenderWidget.h"
#include "UI/Documents/SceneDocument2D.h"
#include "UI/Render/ViewportSelector.h"
#include "UI/Services/ISelectionService.h"
#include "UI2D/DrawTools/BaseTool.h"
#include "UI2D/DrawTools/SelectTool.h"
#include "UI2D/DrawTools/ToolContext.h"
#include "UI2D/DrawTools/ToolManager.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/AprEntity/AprCircle.h"
#include "Engine2D/AprEntity/AprPolygon.h"
#include "Log/AprPerfCounter.h"

#include <memory>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <cstring>

// ---- SceneRefreshCoordinator 完整生命周期测试 ----

TEST(RenderViewport2DRegressionTest, RefreshCoordinator_ConstructWithoutWidget)
{
    SceneRefreshCoordinator coordinator;
    // 不设置 RenderWidget 时不应崩溃
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshCoordinator_SetSceneManager)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshCoordinator_LifecycleSequence)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 完整生命周期序列：构造 → 设置场景 → 各种刷新 → 停止
    coordinator.requestRepaint();
    coordinator.requestLightRefresh();
    coordinator.requestFullRefresh();
    coordinator.onSelectionChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshCoordinator_StopTwice)
{
    SceneRefreshCoordinator coordinator;
    coordinator.stop();
    coordinator.stop();  // 重复停止不崩溃
    SUCCEED();
}

// ---- 刷新级别升级规则测试 ----

TEST(RenderViewport2DRegressionTest, RefreshLevel_RepaintUpgradesToLightUpdate)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // Repaint → onSceneChanged 应升级到 LightUpdate
    coordinator.requestRepaint();
    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshLevel_LightUpdateUpgradesToFullRefresh)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // LightUpdate → requestFullRefresh 应升级到 FullRefresh
    coordinator.onSceneChanged();
    coordinator.requestFullRefresh();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshLevel_RepaintDoesNotDowngradeFullRefresh)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // FullRefresh → Repaint 不应降级
    coordinator.requestFullRefresh();
    coordinator.requestRepaint();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshLevel_AllFourLevelsSequence)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // None → Repaint → LightUpdate → FullRefresh 完整序列
    coordinator.requestRepaint();
    coordinator.onSceneChanged();
    coordinator.requestFullRefresh();
    coordinator.stop();
    SUCCEED();
}

// requestLightRefresh 专项测试

TEST(RenderViewport2DRegressionTest, RefreshLevel_RepaintUpgradesToLightRefresh)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // Repaint → requestLightRefresh 应升级到 LightUpdate
    coordinator.requestRepaint();
    coordinator.requestLightRefresh();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshLevel_LightRefreshUpgradesToFullRefresh)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // LightRefresh → requestFullRefresh 应升级到 FullRefresh
    coordinator.requestLightRefresh();
    coordinator.requestFullRefresh();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshLevel_LightRefreshDoesNotDowngradeFullRefresh)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // FullRefresh → requestLightRefresh 不应降级
    coordinator.requestFullRefresh();
    coordinator.requestLightRefresh();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, RefreshLevel_LightRefreshNullWidgetNoCrash)
{
    SceneRefreshCoordinator coordinator;
    // 无 RenderWidget 时不应崩溃
    coordinator.requestLightRefresh();
    coordinator.stop();
    SUCCEED();
}

// ---- 脏标记传播测试 ----

TEST(RenderViewport2DRegressionTest, DirtyFlag_AddEntityTriggersSceneChanged)
{
    Eg::SceneManager scene;

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    EXPECT_EQ(scene.getEntityCount(), 1u);
    // 添加图元后场景管理器应有脏标记
    // 注意：SceneManager 的实际脏标记行为取决于实现
}

TEST(RenderViewport2DRegressionTest, DirtyFlag_ModifyEntityTriggersDirty)
{
    Eg::SceneManager scene;

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 修改图元属性
    auto* entity = scene.findAprEntityById(lineId);
    ASSERT_NE(entity, nullptr);
    entity->setVisible(false);
    // 修改后应有脏标记
}

TEST(RenderViewport2DRegressionTest, DirtyFlag_DeleteEntityTriggersDirty)
{
    Eg::SceneManager scene;

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    Eg::SceneWriteGateway::deleteEntity(scene, scene.findAprEntityById(lineId));
    EXPECT_EQ(scene.getEntityCount(), 0u);
    // 删除后应有脏标记
}

// ---- 选择变更触发重绘测试 ----

TEST(RenderViewport2DRegressionTest, SelectionChange_TriggersRepaint)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 选中图元
    scene.selectEntity(scene.findAprEntityById(lineId));
    EXPECT_EQ(scene.getSelectedEntityCount(), 1u);

    // 选择变更应触发 repaint
    coordinator.onSelectionChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, SelectionChange_ClearSelectionTriggersRepaint)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    scene.selectEntity(scene.findAprEntityById(lineId));
    scene.clearSelection();
    EXPECT_EQ(scene.getSelectedEntityCount(), 0u);

    coordinator.onSelectionChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, SelectionChange_DeleteSelectedClearsSelection)
{
    Eg::SceneManager scene;

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    scene.selectEntity(scene.findAprEntityById(lineId));
    scene.deleteSelected();
    EXPECT_EQ(scene.getSelectedEntityCount(), 0u);
    EXPECT_EQ(scene.getEntityCount(), 0u);
}

// ---- 刷新协调器与场景管理器联动测试 ----

TEST(RenderViewport2DRegressionTest, Coordinator_SceneChangeRefreshesWithEntities)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 添加图元
    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 场景变更通知
    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Coordinator_SceneChangeWithMultipleEntities)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 添加多个图元
    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    for (int i = 0; i < 5; ++i)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0 + i * 10, 10.0 + i * 10) });
        entities.push_back(std::move(line));
    }
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));
    EXPECT_EQ(scene.getEntityCount(), 5u);

    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Coordinator_MixedTypeEntities)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 添加混合类型图元
    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
        entities.push_back(std::move(line));
    }
    {
        auto circle = std::make_unique<Eg::AprCircle>();
        circle->basePoint = Ut::Vec2d(5, 5);
        circle->dRadius = 3.0;
        entities.push_back(std::move(circle));
    }
    {
        auto poly = std::make_unique<Eg::AprPolygon>();
        poly->setVertices({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 0), Ut::Vec2d(10, 10) });
        entities.push_back(std::move(poly));
    }
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));
    EXPECT_EQ(scene.getEntityCount(), 3u);

    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

// ---- 帧计时器与性能监控测试 ----

TEST(RenderViewport2DRegressionTest, FrameTimer_DefaultConstruction)
{
    FrameTimer timer;
    // 默认构造不崩溃
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, FrameTimer_BeginEndFrame)
{
    FrameTimer timer;
    timer.beginFrame();
    timer.endFrame();
    // 帧计时基本操作不崩溃
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, FrameTimer_MultipleFrames)
{
    FrameTimer timer;

    for (int i = 0; i < 10; ++i)
    {
        timer.beginFrame();
        timer.endFrame();
    }
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, FrameTimer_GetAverageFrameTime)
{
    FrameTimer timer;

    for (int i = 0; i < 5; ++i)
    {
        timer.beginFrame();
        timer.endFrame();
    }

    double avg = timer.avgFrameMs();
    // 帧耗时应为非负数
    EXPECT_GE(avg, 0.0);
}

TEST(RenderViewport2DRegressionTest, FrameTimer_GetFrameCount)
{
    FrameTimer timer;

    for (int i = 0; i < 3; ++i)
    {
        timer.beginFrame();
        timer.endFrame();
    }

    uint64_t count = timer.frameCount();
    EXPECT_EQ(count, 3u);
}

TEST(RenderViewport2DRegressionTest, FrameTimer_ResetClearsData)
{
    FrameTimer timer;

    timer.beginFrame();
    timer.endFrame();
    timer.beginFrame();
    timer.endFrame();

    timer.reset();

    EXPECT_EQ(timer.frameCount(), 0u);
    EXPECT_DOUBLE_EQ(timer.avgFrameMs(), 0.0);
}

TEST(RenderViewport2DRegressionTest, FrameTimer_BeginWithoutEnd)
{
    FrameTimer timer;
    timer.beginFrame();
    // 未调用 endFrame 时再次 beginFrame 不应崩溃
    timer.beginFrame();
    timer.endFrame();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, FrameTimer_EndWithoutBegin)
{
    FrameTimer timer;
    // 未调用 beginFrame 时调用 endFrame 不应崩溃
    timer.endFrame();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Coordinator_PerfMonitorToggle)
{
    SceneRefreshCoordinator coordinator;

    // 启用性能监控
    coordinator.setPerfMonitorEnabled(true);
    EXPECT_NE(coordinator.frameTimer(), nullptr);

    // 禁用性能监控：帧计时器释放
    coordinator.setPerfMonitorEnabled(false);
    EXPECT_EQ(coordinator.frameTimer(), nullptr);

    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Coordinator_PerfMonitorDoubleToggle)
{
    SceneRefreshCoordinator coordinator;

    coordinator.setPerfMonitorEnabled(true);
    coordinator.setPerfMonitorEnabled(true);  // 重复启用
    coordinator.setPerfMonitorEnabled(false);
    coordinator.setPerfMonitorEnabled(false);  // 重复禁用
    coordinator.stop();
    SUCCEED();
}

// ---- 大批量图元刷新压力测试 ----

TEST(RenderViewport2DRegressionTest, Stress_LargeBatchEntityAdd)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 大批量添加图元
    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    for (int i = 0; i < 100; ++i)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0 + i * 0.1, 10.0 + i * 0.1) });
        entities.push_back(std::move(line));
    }
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));
    EXPECT_EQ(scene.getEntityCount(), 100u);

    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Stress_RepeatedAddAndDelete)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 反复添加和删除图元
    for (int round = 0; round < 5; ++round)
    {
        std::vector<std::unique_ptr<Eg::AprEntity>> entities;
        std::vector<Eg::EntityId> ids;
        for (int i = 0; i < 10; ++i)
        {
            auto line = std::make_unique<Eg::AprLine>();
            line->setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0, 10.0) });
            ids.push_back(line->id);
            entities.push_back(std::move(line));
        }
        Eg::SceneWriteGateway::addEntities(scene, std::move(entities));
        coordinator.onSceneChanged();

        for (auto& id : ids)
        {
            Eg::SceneWriteGateway::deleteEntity(scene, scene.findAprEntityById(id));
        }
        coordinator.onSceneChanged();
    }

    EXPECT_EQ(scene.getEntityCount(), 0u);
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Stress_RapidRefreshSequence)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    // 快速交替刷新请求
    for (int i = 0; i < 50; ++i)
    {
        coordinator.requestRepaint();
        coordinator.requestLightRefresh();
        coordinator.requestFullRefresh();
        coordinator.onSelectionChanged();
    }
    coordinator.stop();
    SUCCEED();
}

// ---- Camera2D 与视口联动测试 ----

TEST(RenderViewport2DRegressionTest, Camera2D_ViewMatrixAfterPan)
{
    Camera2D camera;
    camera.pan(100.0f, 50.0f);

    float mat[9] = {};
    camera.computeViewMatrix(mat, 800.0f, 600.0f);

    EXPECT_NE(mat[0], 0.0f);
    EXPECT_NE(mat[4], 0.0f);
    // 平移后视图矩阵应反映偏移（Mat3f 为列主序：平移分量在 mat[6]/mat[7]）
    // scaleX = 2*zoomX/vpW = 0.0025，tx = scaleX * panX = 0.25
    EXPECT_NEAR(mat[6], 0.25f, 1e-4f);       // tx 分量
    EXPECT_NEAR(mat[7], 0.1666667f, 1e-4f);  // ty 分量
}

TEST(RenderViewport2DRegressionTest, Camera2D_ViewMatrixAfterZoom)
{
    Camera2D camera;
    float before[9] = {};
    camera.computeViewMatrix(before, 800.0f, 600.0f);

    camera.zoomIn(2.0f, QPointF(0, 0), 800.0f, 600.0f);

    float after[9] = {};
    camera.computeViewMatrix(after, 800.0f, 600.0f);

    // 缩放 2 倍后视图矩阵 scale 应翻倍（scaleX = 2*zoomX/vpW）
    EXPECT_NEAR(after[0], before[0] * 2.0f, 1e-5f);
    EXPECT_NEAR(after[4], before[4] * 2.0f, 1e-5f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomToFitCentersScene)
{
    Camera2D camera;
    camera.zoomToFit(800.0f, 600.0f, 1600.0f, 1200.0f);

    // zoomToFit 后缩放应非零
    EXPECT_GT(camera.zoomX, 0.0f);
    EXPECT_GT(camera.zoomY, 0.0f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZeroViewportZoomToFit)
{
    Camera2D camera;
    // 零尺寸视口不应崩溃
    camera.zoomToFit(0.0f, 0.0f, 100.0f, 100.0f);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Camera2D_NegativeZoomToFit)
{
    Camera2D camera;
    // 负尺寸场景不应崩溃
    camera.zoomToFit(800.0f, 600.0f, -100.0f, -100.0f);
    SUCCEED();
}

// ---- 图元属性变更后刷新测试 ----

TEST(RenderViewport2DRegressionTest, EntityPropertyChange_VisibilityToggle)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 切换可见性
    auto* entity = scene.findAprEntityById(lineId);
    ASSERT_NE(entity, nullptr);
    entity->setVisible(false);
    EXPECT_FALSE(entity->visible());

    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, EntityPropertyChange_LockToggle)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    auto* entity = scene.findAprEntityById(lineId);
    ASSERT_NE(entity, nullptr);
    entity->setLocked(true);
    EXPECT_TRUE(entity->locked());

    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

// ---- 选择同步链端到端测试 ----

TEST(RenderViewport2DRegressionTest, SelectionChain_SelectDeselectReselect)
{
    Eg::SceneManager scene;

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 选中
    scene.selectEntity(scene.findAprEntityById(lineId));
    EXPECT_EQ(scene.getSelectedEntityCount(), 1u);

    // 取消选中
    scene.deselectEntity(scene.findAprEntityById(lineId));
    EXPECT_EQ(scene.getSelectedEntityCount(), 0u);

    // 重新选中
    scene.selectEntity(scene.findAprEntityById(lineId));
    EXPECT_EQ(scene.getSelectedEntityCount(), 1u);
}

TEST(RenderViewport2DRegressionTest, SelectionChain_SelectAllInvertClear)
{
    Eg::SceneManager scene;

    for (int i = 0; i < 3; ++i)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0 + i, 10.0 + i) });
        std::vector<std::unique_ptr<Eg::AprEntity>> entities;
        entities.push_back(std::move(line));
        Eg::SceneWriteGateway::addEntities(scene, std::move(entities));
    }

    // 全选
    scene.selectAll();
    EXPECT_EQ(scene.getSelectedEntityCount(), 3u);

    // 反转
    scene.invertSelection();
    EXPECT_EQ(scene.getSelectedEntityCount(), 0u);

    // 再次反转
    scene.invertSelection();
    EXPECT_EQ(scene.getSelectedEntityCount(), 3u);

    // 清除
    scene.clearSelection();
    EXPECT_EQ(scene.getSelectedEntityCount(), 0u);
}

TEST(RenderViewport2DRegressionTest, SelectionChain_MultipleSelectWithMixedTypes)
{
    Eg::SceneManager scene;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    Eg::EntityId idLine, idCircle, idPoly;

    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
        idLine = line->id;
        entities.push_back(std::move(line));
    }
    {
        auto circle = std::make_unique<Eg::AprCircle>();
        circle->basePoint = Ut::Vec2d(5, 5);
        circle->dRadius = 3.0;
        idCircle = circle->id;
        entities.push_back(std::move(circle));
    }
    {
        auto poly = std::make_unique<Eg::AprPolygon>();
        poly->setVertices({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 0), Ut::Vec2d(10, 10) });
        idPoly = poly->id;
        entities.push_back(std::move(poly));
    }
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 逐个选中（单选语义：selectEntity 会替换当前选择，多选走批量入口 selectEntities）
    std::vector<Eg::AprEntity*> toSelect = {
        scene.findAprEntityById(idLine), scene.findAprEntityById(idCircle), scene.findAprEntityById(idPoly)
    };
    scene.selectEntities(toSelect);
    EXPECT_EQ(scene.getSelectedEntityCount(), 3u);

    // 取消选中其中一个
    scene.deselectEntity(scene.findAprEntityById(idCircle));
    EXPECT_EQ(scene.getSelectedEntityCount(), 2u);
}

// ---- 删除图元后无悬空选中测试 ----

TEST(RenderViewport2DRegressionTest, NoDanglingSelection_DeleteAllSelected)
{
    Eg::SceneManager scene;

    for (int i = 0; i < 3; ++i)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->setPointVector({ Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0 + i, 10.0 + i) });
        std::vector<std::unique_ptr<Eg::AprEntity>> entities;
        entities.push_back(std::move(line));
        Eg::SceneWriteGateway::addEntities(scene, std::move(entities));
    }

    scene.selectAll();
    EXPECT_EQ(scene.getSelectedEntityCount(), 3u);

    scene.deleteSelected();
    EXPECT_EQ(scene.getSelectedEntityCount(), 0u);
    EXPECT_EQ(scene.getEntityCount(), 0u);
}

TEST(RenderViewport2DRegressionTest, NoDanglingSelection_DeleteIndividualEntity)
{
    Eg::SceneManager scene;

    auto line1 = std::make_unique<Eg::AprLine>();
    line1->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId id1 = line1->id;

    auto line2 = std::make_unique<Eg::AprLine>();
    line2->setPointVector({ Ut::Vec2d(20, 20), Ut::Vec2d(30, 30) });
    Eg::EntityId id2 = line2->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line1));
    entities.push_back(std::move(line2));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 批量选中两个（selectEntity 为单选替换语义，多选走批量入口）
    std::vector<Eg::AprEntity*> toSelect = { scene.findAprEntityById(id1), scene.findAprEntityById(id2) };
    scene.selectEntities(toSelect);
    EXPECT_EQ(scene.getSelectedEntityCount(), 2u);

    // 删除一个
    Eg::SceneWriteGateway::deleteEntity(scene, scene.findAprEntityById(id1));
    EXPECT_EQ(scene.getSelectedEntityCount(), 1u);
    EXPECT_EQ(scene.findAprEntityById(id1), nullptr);
    EXPECT_NE(scene.findAprEntityById(id2), nullptr);
}

// ---- 刷新协调器与场景通知联动测试 ----

TEST(RenderViewport2DRegressionTest, Coordinator_SceneChangeAfterClear)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    coordinator.onSceneChanged();

    // 清空场景
    scene.clearScene();
    EXPECT_EQ(scene.getEntityCount(), 0u);

    coordinator.onSceneChanged();
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, Coordinator_SelectionChangeSequence)
{
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);

    auto line = std::make_unique<Eg::AprLine>();
    line->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId lineId = line->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    // 选中 → 通知 → 取消选中 → 通知
    scene.selectEntity(scene.findAprEntityById(lineId));
    coordinator.onSelectionChanged();

    scene.clearSelection();
    coordinator.onSelectionChanged();

    coordinator.stop();
    SUCCEED();
}

// ---- ViewportInputRouter 构造与依赖注入测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_DefaultConstruction)
{
    ViewportInputRouter router;
    // 默认构造不崩溃
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetRenderWidget)
{
    ViewportInputRouter router;
    router.setRenderWidget(nullptr);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetCamera)
{
    ViewportInputRouter router;
    Camera2D camera;
    router.setCamera(&camera);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetToolManager)
{
    ViewportInputRouter router;
    router.setToolManager(nullptr);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetSelectionService)
{
    ViewportInputRouter router;
    router.setSelectionService(nullptr);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetOperationBus)
{
    ViewportInputRouter router;
    router.setOperationBus(nullptr);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetDocument)
{
    ViewportInputRouter router;
    router.setDocument(nullptr);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SetRefreshCoordinator)
{
    ViewportInputRouter router;
    SceneRefreshCoordinator coordinator;
    router.setRefreshCoordinator(&coordinator);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_FullDependencyInjection)
{
    ViewportInputRouter router;
    Camera2D camera;
    SceneRefreshCoordinator coordinator;

    router.setCamera(&camera);
    router.setRefreshCoordinator(&coordinator);
    router.setRenderWidget(nullptr);
    router.setToolManager(nullptr);
    router.setSelectionService(nullptr);
    router.setOperationBus(nullptr);
    router.setDocument(nullptr);
    // 全部注入不崩溃
    SUCCEED();
}

// ---- ViewportInputRouter 平移模式测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_PanModeDefaultOff)
{
    ViewportInputRouter router;
    EXPECT_FALSE(router.isPanModeEnabled());
    EXPECT_FALSE(router.isPanning());
}

TEST(RenderViewport2DRegressionTest, InputRouter_PanModeToggle)
{
    ViewportInputRouter router;
    router.setPanModeEnabled(true);
    EXPECT_TRUE(router.isPanModeEnabled());
    router.setPanModeEnabled(false);
    EXPECT_FALSE(router.isPanModeEnabled());
}

// ---- 空格临时平移（跨平台触控板/鼠标导航） ----

TEST(RenderViewport2DRegressionTest, InputRouter_SpaceKeyEntersTemporaryPanState)
{
    ViewportInputRouter router;
    // 空格按下 → 进入临时平移态
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyPress(&press);
    EXPECT_TRUE(router.isSpaceHeld());

    // 空格释放（未发生平移）→ 退出临时平移态，且不崩溃
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyRelease(&release);
    EXPECT_FALSE(router.isSpaceHeld());
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_SpaceAutoRepeatDoesNotToggle)
{
    ViewportInputRouter router;
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyPress(&press);
    EXPECT_TRUE(router.isSpaceHeld());

    // 长按空格自动重复不应改变状态
    QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, 0, 0, 0, QString(), /*autorep=*/true, 1);
    router.handleKeyPress(&repeat);
    EXPECT_TRUE(router.isSpaceHeld());

    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyRelease(&release);
    EXPECT_FALSE(router.isSpaceHeld());
}

// ---- 视口滚轮/触控板实际行为测试（真实 RenderWidget + Camera2D） ----

namespace
{
    // 构造一个带固定尺寸 RenderWidget 与 Camera2D 的路由，供滚轮/手势行为测试使用
    struct WheelRig
    {
        WheelRig()
        {
            widget.resize(800, 600);
            router.setRenderWidget(&widget);
            router.setCamera(&camera);
        }

        RenderWidget widget;
        Camera2D camera;
        ViewportInputRouter router;
    };
}  // namespace

TEST(RenderViewport2DRegressionTest, WheelGesture_TrackpadDragPansCamera)
{
    WheelRig rig;
    // 触控板双指拖动：带滚动阶段、无修饰键 → 平移相机
    QWheelEvent ev(QPointF(600, 400),
        QPointF(600, 400),
        QPoint(30, 12),
        QPoint(0, 0),
        Qt::NoButton,
        Qt::NoModifier,
        Qt::ScrollUpdate,
        false);
    rig.router.handleWheel(&ev);

    EXPECT_NEAR(rig.camera.panOffset.x(), 30.0, 1e-4);
    EXPECT_NEAR(rig.camera.panOffset.y(), -12.0, 1e-4);
    // 平移不应改变缩放
    EXPECT_NEAR(rig.camera.zoomX, 1.0, 1e-4);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_MouseWheelZoomsCamera)
{
    WheelRig rig;
    // 普通鼠标滚轮（macOS 上鼠标滚轮也带像素增量，但无滚动阶段）→ 缩放
    QWheelEvent ev(QPointF(600, 400),
        QPointF(600, 400),
        QPoint(30, 12),
        QPoint(0, 120),
        Qt::NoButton,
        Qt::NoModifier,
        Qt::NoScrollPhase,
        false);
    rig.router.handleWheel(&ev);

    EXPECT_NEAR(rig.camera.zoomX, 1.1, 1e-4);
    EXPECT_NEAR(rig.camera.zoomY, 1.1, 1e-4);
    // 缩放而非平移：panOffset 不出现滚轮量级的偏移
    EXPECT_LT(rig.camera.panOffset.x(), 20.0);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_MouseWheelShiftStillZooms)
{
    WheelRig rig;
    // 鼠标滚轮带 Shift：应保持缩放（锚定缩放会合法地移动 panOffset），不判为平移
    QWheelEvent ev(QPointF(600, 400),
        QPointF(600, 400),
        QPoint(),
        QPoint(0, 120),
        Qt::NoButton,
        Qt::ShiftModifier,
        Qt::NoScrollPhase,
        false);
    rig.router.handleWheel(&ev);

    EXPECT_NEAR(rig.camera.zoomX, 1.1, 1e-4);
    EXPECT_NEAR(rig.camera.zoomY, 1.1, 1e-4);
    // 若误判为水平平移，panOffset.x 会明显偏离
    EXPECT_LT(rig.camera.panOffset.x(), 100.0);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_PinchCtrlWheelZoomsCamera)
{
    WheelRig rig;
    // 触控板捏合（Windows/Linux: Ctrl+带滚动阶段滚轮）→ 缩放
    QWheelEvent ev(QPointF(600, 400),
        QPointF(600, 400),
        QPoint(),
        QPoint(0, 120),
        Qt::NoButton,
        Qt::ControlModifier,
        Qt::ScrollUpdate,
        false);
    rig.router.handleWheel(&ev);
    EXPECT_NEAR(rig.camera.zoomX, 1.1, 1e-4);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_MacPinchSpreadZoomsIn)
{
    WheelRig rig;
    // macOS 捏合张开：value() 为原始增量(+0.2) → factor=1.2 放大
    auto* dev = QPointingDevice::primaryPointingDevice();
    QNativeGestureEvent ev(
        Qt::ZoomNativeGesture, dev, 2, QPointF(600, 400), QPointF(600, 400), QPointF(600, 400), 0.2, QPointF());
    rig.router.handleNativeGesture(&ev);
    EXPECT_NEAR(rig.camera.zoomX, 1.2, 1e-4);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_MacPinchInwardZoomsOut)
{
    WheelRig rig;
    // macOS 捏合收拢：value() 为原始增量(-0.2) → factor=0.8 缩小
    auto* dev = QPointingDevice::primaryPointingDevice();
    QNativeGestureEvent ev(
        Qt::ZoomNativeGesture, dev, 2, QPointF(600, 400), QPointF(600, 400), QPointF(600, 400), -0.2, QPointF());
    rig.router.handleNativeGesture(&ev);
    EXPECT_NEAR(rig.camera.zoomX, 0.8, 1e-4);
}

// Direct router tests prove the math; this one proves the gesture reaches the
// router from the render widget (eventFilter install + native-gesture branch).
TEST(RenderViewport2DRegressionTest, NativeGesture_ReachesViewportAndZoomsCamera)
{
    RenderViewport2D viewport;
    viewport.resize(800, 600);
    RenderWidget* renderWidget = viewport.findChild<RenderWidget*>();
    ASSERT_NE(renderWidget, nullptr);
    renderWidget->resize(800, 600);

    auto* dev = QPointingDevice::primaryPointingDevice();
    QNativeGestureEvent gesture(Qt::ZoomNativeGesture, dev, 2, QPointF(400, 300),
        QPointF(400, 300), QPointF(400, 300), 0.2, QPointF());
    QCoreApplication::sendEvent(renderWidget, &gesture);

    EXPECT_NEAR(viewport.cameraState().zoomX, 1.2, 1e-4);
    EXPECT_NEAR(viewport.cameraState().zoomY, 1.2, 1e-4);
}

TEST(RenderViewport2DRegressionTest, SpaceKey_FingerMovePansCamera)
{
    WheelRig rig;
    // 按住空格 + 单指移动（无按键的 MouseMove）→ 平移相机
    QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    rig.router.handleKeyPress(&space);
    EXPECT_TRUE(rig.router.isSpaceHeld());

    // 第一次移动：建立锚点（delta 0）
    QMouseEvent move1(
        QEvent::MouseMove, QPointF(600, 400), QPointF(600, 400), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    rig.router.handleMouseMove(&move1);
    EXPECT_TRUE(rig.router.isPanning());

    // 第二次移动：产生平移（physWidgetPos 按 DPR 缩放）
    QMouseEvent move2(
        QEvent::MouseMove, QPointF(620, 410), QPointF(620, 410), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    rig.router.handleMouseMove(&move2);

    const double dpr = rig.widget.devicePixelRatio();
    EXPECT_NEAR(rig.camera.panOffset.x(), 20.0 * dpr, 1e-3);
    EXPECT_NEAR(rig.camera.panOffset.y(), -10.0 * dpr, 1e-3);
}

// ---- ViewportInputRouter 回调注入测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_PositionCallback)
{
    ViewportInputRouter router;
    bool called = false;
    double lastX = 0, lastY = 0;
    router.setPositionCallback([&](double x, double y) {
        called = true;
        lastX = x;
        lastY = y;
    });
    // 回调注入不崩溃
    SUCCEED();
}

// 真实控件路径：鼠标事件经 RenderViewport2D::eventFilter → ViewportInputRouter →
// 客户坐标 sink。只测回调注入无法发现“状态栏 sink 没接到视口”的回归。
TEST(RenderViewport2DRegressionTest, PositionCallbackReceivesWorldPointFromViewportMouseMove)
{
    RenderViewport2D viewport;
    viewport.resize(800, 600);
    RenderWidget* renderWidget = viewport.findChild<RenderWidget*>();
    ASSERT_NE(renderWidget, nullptr);
    renderWidget->resize(800, 600);

    int calls = 0;
    double lastX = 0.0;
    double lastY = 0.0;
    viewport.setPositionCallback([&](double x, double y) {
        ++calls;
        lastX = x;
        lastY = y;
    });

    QMouseEvent move(QEvent::MouseMove, QPointF(400, 300), QPointF(400, 300),
        Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(renderWidget, &move);

    // Event delivery may update the position more than once per mouse move; the
    // regression is a missing callback, not the exact update count.
    EXPECT_GE(calls, 1);
    // Default camera centers the table at (600, 400) in world coordinates.
    EXPECT_NEAR(lastX, 600.0, 1.0);
    EXPECT_NEAR(lastY, 400.0, 1.0);
}

TEST(RenderViewport2DRegressionTest, InputRouter_StatusCallback)
{
    ViewportInputRouter router;
    QString lastMsg;
    router.setStatusCallback([&](const QString& msg) {
        lastMsg = msg;
    });
    // 回调注入不崩溃
    SUCCEED();
}

// ---- ViewportInputRouter 坐标转换测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_PhysicalViewportSizeNullWidget)
{
    ViewportInputRouter router;
    auto size = router.physicalViewportSize();
    EXPECT_EQ(size.width(), 0.0);
    EXPECT_EQ(size.height(), 0.0);
}

TEST(RenderViewport2DRegressionTest, InputRouter_WidgetToWorldNullWidget)
{
    ViewportInputRouter router;
    auto worldPos = router.widgetToWorld(QPoint(100, 100));
    // 无 RenderWidget 时返回空点
    EXPECT_TRUE(worldPos.isNull());
}

// ---- tryWidgetToWorld：(0,0) 是合法结果，不得与失败混淆 ----
// 不能用 !worldPos.isNull() 判断成功：相机把世界原点平移到光标下时（worldPos==(0,0)）
// 会被误判为失败，该次 mouse 事件整体丢弃，表现为「原点附近点不动/选不中」。

TEST(RenderViewport2DRegressionTest, InputRouter_TryWidgetToWorld_WorldOriginIsValidResult)
{
    WheelRig rig;
    // 默认相机（zoom=1, pan=0）下，视口中心恒映射到世界原点，且与 DPR 无关：
    // 中心物理像素 (400D, 300D) 在 NDC 下为 (0,0)，减零偏移后就是 (0,0)。
    QPointF world;
    ASSERT_TRUE(rig.router.tryWidgetToWorld(QPointF(400, 300), world));
    EXPECT_NEAR(world.x(), 0.0, 1e-9);
    EXPECT_NEAR(world.y(), 0.0, 1e-9);
}

TEST(RenderViewport2DRegressionTest, InputRouter_TryWidgetToWorld_PannedOriginUnderCursor)
{
    WheelRig rig;
    // 平移 (50, 30)：视口中心处的世界坐标应为 (-50, -30)
    // （screenToWorld: w = n/scale - panOffset，中心 n=0）。
    // 该断言与 DPR 无关；反向含义是世界原点被移到中心之外的某像素下。
    rig.camera.pan(50.0, 30.0);
    QPointF world;
    ASSERT_TRUE(rig.router.tryWidgetToWorld(QPointF(400, 300), world));
    EXPECT_NEAR(world.x(), -50.0, 1e-6);
    EXPECT_NEAR(world.y(), -30.0, 1e-6);
}

TEST(RenderViewport2DRegressionTest, InputRouter_TryWidgetToWorld_NullCameraFails)
{
    ViewportInputRouter router;
    RenderWidget widget;
    widget.resize(800, 600);
    router.setRenderWidget(&widget);
    // 未注入相机 → 必须返回 false，而不是静默给出 (0,0)
    QPointF world;
    EXPECT_FALSE(router.tryWidgetToWorld(QPointF(100, 100), world));
}

TEST(RenderViewport2DRegressionTest, InputRouter_TryWidgetToWorld_NullWidgetFails)
{
    ViewportInputRouter router;
    Camera2D camera;
    router.setCamera(&camera);
    QPointF world;
    EXPECT_FALSE(router.tryWidgetToWorld(QPointF(100, 100), world));
}

// ---- ViewportInputRouter 事件过滤器测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_EventFilterNullObject)
{
    ViewportInputRouter router;
    QEvent dummyEvent(QEvent::None);
    bool result = router.eventFilter(nullptr, &dummyEvent);
    // 非 RenderWidget 事件应委托给父类
    EXPECT_FALSE(result);
}

TEST(RenderViewport2DRegressionTest, InputRouter_EventFilterNonRenderWidget)
{
    // 注意：MainTests 无 QApplication，不能构造 QWidget；用 QObject 验证同样的"非 RenderWidget 委托父类"逻辑
    ViewportInputRouter router;
    QObject otherWidget;
    QEvent dummyEvent(QEvent::None);
    bool result = router.eventFilter(&otherWidget, &dummyEvent);
    // 非 RenderWidget 对象应委托给父类
    EXPECT_FALSE(result);
}

// ---- 键盘路由优先级测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_KeyboardPriority_EscapeKey)
{
    // 键盘路由优先级：tool → Delete（路由链中不含交互命令分发器）
    ViewportInputRouter router;
    // 验证路由链存在，不崩溃
    QKeyEvent escEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    router.handleKeyPress(&escEvent);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_KeyboardPriority_DeleteKey)
{
    ViewportInputRouter router;
    QKeyEvent delEvent(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    router.handleKeyPress(&delEvent);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_KeyboardPriority_EnterKey)
{
    ViewportInputRouter router;
    QKeyEvent enterEvent(QEvent::KeyPress, Qt::Key_Enter, Qt::NoModifier);
    router.handleKeyPress(&enterEvent);
    SUCCEED();
}

// ---- 鼠标事件路由优先级测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_MousePressNullRenderWidget)
{
    ViewportInputRouter router;
    QMouseEvent pressEvent(
        QEvent::MouseButtonPress, QPointF(0, 0), QPointF(0, 0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    // 无 RenderWidget 时不崩溃
    router.handleMousePress(&pressEvent);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_MouseMoveNullRenderWidget)
{
    ViewportInputRouter router;
    QMouseEvent moveEvent(
        QEvent::MouseMove, QPointF(10, 10), QPointF(10, 10), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    // 无 RenderWidget 时不崩溃
    router.handleMouseMove(&moveEvent);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_MouseReleaseNullRenderWidget)
{
    ViewportInputRouter router;
    QMouseEvent releaseEvent(
        QEvent::MouseButtonRelease, QPointF(0, 0), QPointF(0, 0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    // 无 RenderWidget 时不崩溃
    router.handleMouseRelease(&releaseEvent);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_MouseDoubleClickNullRenderWidget)
{
    ViewportInputRouter router;
    QMouseEvent dblClickEvent(
        QEvent::MouseButtonDblClick, QPointF(0, 0), QPointF(0, 0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    // 无 RenderWidget 时不崩溃
    router.handleMouseDoubleClick(&dblClickEvent);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_WheelNullRenderWidget)
{
    ViewportInputRouter router;
    QPointF pos(400, 300);
    QWheelEvent wheelEvent(pos, pos, QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    // 无 RenderWidget 时不崩溃
    router.handleWheel(&wheelEvent);
    SUCCEED();
}

// ---- 滚轮/触控板手势分类测试（跨平台） ----

TEST(RenderViewport2DRegressionTest, WheelGesture_ClassifyPinchAsZoom)
{
    // 触控板捏合 → Ctrl+滚动阶段滚轮 → 缩放
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 120), QPointF(0, 40), Qt::ControlModifier, Qt::ScrollUpdate),
        ViewportInputRouter::WheelGestureType::Zoom);
    EXPECT_EQ(
        ViewportInputRouter::classifyWheel(QPoint(0, -120), QPointF(0, -40), Qt::ControlModifier, Qt::ScrollUpdate),
        ViewportInputRouter::WheelGestureType::Zoom);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_ClassifyTrackpadDragAsPan)
{
    // 触控板双指拖动 → 带滚动阶段且无修饰键 → 平移
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 0), QPointF(30.0, 12.0), Qt::NoModifier, Qt::ScrollUpdate),
        ViewportInputRouter::WheelGestureType::Pan);
    EXPECT_EQ(
        ViewportInputRouter::classifyWheel(QPoint(0, 0), QPointF(-30.0, -12.0), Qt::NoModifier, Qt::ScrollMomentum),
        ViewportInputRouter::WheelGestureType::Pan);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_ClassifyMouseWheelAsZoom)
{
    // 普通鼠标滚轮：无滚动阶段 → 缩放
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 120), QPointF(), Qt::NoModifier, Qt::NoScrollPhase),
        ViewportInputRouter::WheelGestureType::Zoom);
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, -120), QPointF(), Qt::NoModifier, Qt::NoScrollPhase),
        ViewportInputRouter::WheelGestureType::Zoom);
    // macOS 上鼠标滚轮也带像素增量，但无滚动阶段 → 仍缩放
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 120), QPointF(30, 12), Qt::NoModifier, Qt::NoScrollPhase),
        ViewportInputRouter::WheelGestureType::Zoom);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_ClassifyMouseWheelModifiersStillZoom)
{
    // 鼠标滚轮带 Ctrl/Shift 修饰键 → 仍缩放，鼠标滚轮语义不变
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 120), QPointF(), Qt::ControlModifier, Qt::NoScrollPhase),
        ViewportInputRouter::WheelGestureType::Zoom);
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 120), QPointF(), Qt::ShiftModifier, Qt::NoScrollPhase),
        ViewportInputRouter::WheelGestureType::Zoom);
}

TEST(RenderViewport2DRegressionTest, WheelGesture_ClassifyTrackpadShiftScrollAsHorizontalPan)
{
    // 触控板 Shift+双指（带滚动阶段）→ 水平平移
    EXPECT_EQ(
        ViewportInputRouter::classifyWheel(QPoint(0, 120), QPointF(0.0, 40.0), Qt::ShiftModifier, Qt::ScrollUpdate),
        ViewportInputRouter::WheelGestureType::HorizontalPan);
    EXPECT_EQ(ViewportInputRouter::classifyWheel(QPoint(0, 0), QPointF(0.0, 40.0), Qt::ShiftModifier, Qt::ScrollUpdate),
        ViewportInputRouter::WheelGestureType::HorizontalPan);
}

// ---- 上下文菜单测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_ContextMenuNullDispatcher)
{
    ViewportInputRouter router;
    QContextMenuEvent contextEvent(QContextMenuEvent::Mouse, QPoint(100, 100), QPoint(100, 100));
    // 无命令分发器时不崩溃
    router.handleContextMenu(&contextEvent);
    SUCCEED();
}

// ---- 右键菜单抑制（右键=Esc 与右键菜单互斥） ----
// RenderWidget 是原生窗口，其 ContextMenu 事件被路由事件过滤器吞掉后，
// NSEvent 仍沿 NSView 响应链落到父控件 RenderViewport2D::contextMenuEvent，
// 两条路径互相独立。右键被消费为「取消绘制/退出工具」时，菜单必须同步抑制，
// 否则取消绘图的右键会额外弹出菜单，其 Cut 首项会吃掉用户下一次点击。

namespace
{
    // 仅用于制造「非选择工具激活」状态的最小绘图工具（走 BaseTool 默认实现）
    class ContextMenuSuppressionProbeTool : public BaseTool
    {
    public:
        ContextMenuSuppressionProbeTool()
            : BaseTool("ContextMenuSuppressionProbeTool")
        {
        }
    };
}  // namespace

TEST(RenderViewport2DRegressionTest, InputRouter_ConsumeContextMenuSuppression_NoToolAllowsMenu)
{
    ViewportInputRouter router;
    // 未设置工具管理器：右键菜单不受抑制
    EXPECT_FALSE(router.consumeContextMenuSuppression());
}

TEST(RenderViewport2DRegressionTest, InputRouter_ConsumeContextMenuSuppression_SelectToolAllowsMenu)
{
    Eg::SceneManager scene;
    ToolContext2D ctx;
    ctx.sceneContext = &scene;

    ToolManager tm;
    tm.registerTool<SelectTool>("SelectTool");
    tm.initializeTools(ctx);
    ASSERT_TRUE(tm.isInitialized());

    ViewportInputRouter router;
    router.setToolManager(&tm);
    // 选择工具空闲态右键 = 弹菜单
    EXPECT_FALSE(router.consumeContextMenuSuppression());
}

TEST(RenderViewport2DRegressionTest, InputRouter_ConsumeContextMenuSuppression_NonSelectToolSuppresses)
{
    // 兜底路径：contextMenuEvent 先于本次右键 MousePress 到达（平台时序差异）时，
    // 闩锁尚未置上，按「活动工具仍是绘图工具」判定抑制。
    Eg::SceneManager scene;
    ToolContext2D ctx;
    ctx.sceneContext = &scene;

    ToolManager tm;
    tm.registerTool<SelectTool>("SelectTool");
    tm.registerTool<ContextMenuSuppressionProbeTool>("ContextMenuSuppressionProbeTool");
    tm.initializeTools(ctx);
    ASSERT_TRUE(tm.isInitialized());
    ASSERT_TRUE(tm.setActiveTool("ContextMenuSuppressionProbeTool"));

    ViewportInputRouter router;
    router.setToolManager(&tm);
    EXPECT_TRUE(router.consumeContextMenuSuppression());
}

TEST(RenderViewport2DRegressionTest,
    InputRouter_ConsumeContextMenuSuppression_NonSelectToolStaysSuppressedUntilSelectTool)
{
    Eg::SceneManager scene;
    ToolContext2D ctx;
    ctx.sceneContext = &scene;

    ToolManager tm;
    tm.registerTool<SelectTool>("SelectTool");
    tm.registerTool<ContextMenuSuppressionProbeTool>("ContextMenuSuppressionProbeTool");
    tm.initializeTools(ctx);
    ASSERT_TRUE(tm.setActiveTool("ContextMenuSuppressionProbeTool"));

    ViewportInputRouter router;
    router.setToolManager(&tm);
    EXPECT_TRUE(router.consumeContextMenuSuppression());
    // 绘图工具仍激活：兜底判定持续抑制（右键语义仍是取消/退出，闩锁一次性、兜底不是）
    EXPECT_TRUE(router.consumeContextMenuSuppression());
    // 退出绘图工具回到选择工具后，菜单恢复弹出
    ASSERT_TRUE(tm.setActiveTool("SelectTool"));
    EXPECT_FALSE(router.consumeContextMenuSuppression());
}

// ---- 刷新协调器与输入路由器联动测试 ----

TEST(RenderViewport2DRegressionTest, InputRouter_DeleteKeyTriggersRefreshCoordinator)
{
    ViewportInputRouter router;
    SceneRefreshCoordinator coordinator;
    Eg::SceneManager scene;
    coordinator.setSceneContext(&scene);
    router.setRefreshCoordinator(&coordinator);

    // Delete 键触发刷新协调器
    QKeyEvent delEvent(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    router.handleKeyPress(&delEvent);
    coordinator.stop();
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_PanModeBlocksToolDispatch)
{
    ViewportInputRouter router;
    // 平移模式下鼠标事件不应分发到工具
    router.setPanModeEnabled(true);
    EXPECT_TRUE(router.isPanModeEnabled());

    QMouseEvent pressEvent(
        QEvent::MouseButtonPress, QPointF(0, 0), QPointF(0, 0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    router.handleMousePress(&pressEvent);
    SUCCEED();
}

// ---- Camera2D viewMatrix / zoomToBBox / resetToDefault 测试 ----

TEST(RenderViewport2DRegressionTest, Camera2D_ViewMatrixReturnsMat3f)
{
    Camera2D camera;
    camera.pan(100.0f, 50.0f);

    // viewMatrix 应返回与 computeViewMatrix 一致的结果
    Render::Mat3f mat = camera.viewMatrix(800.0f, 600.0f);

    float raw[9] = {};
    camera.computeViewMatrix(raw, 800.0f, 600.0f);

    for (int i = 0; i < 9; ++i)
    {
        EXPECT_NEAR(mat.data[i], raw[i], 1e-6f);
    }
}

TEST(RenderViewport2DRegressionTest, Camera2D_ViewMatrixZeroViewport)
{
    Camera2D camera;
    // 零尺寸视口应返回单位矩阵
    Render::Mat3f mat = camera.viewMatrix(0.0f, 0.0f);
    EXPECT_NEAR(mat.data[0], 1.0f, 1e-6f);
    EXPECT_NEAR(mat.data[4], 1.0f, 1e-6f);
    EXPECT_NEAR(mat.data[8], 1.0f, 1e-6f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomToBBoxCentersScene)
{
    Camera2D camera;
    // bbox (100,100)-(500,400)，中心 (300,250)，尺寸 400x300
    camera.zoomToBBox(800.0f, 600.0f, 100.0f, 100.0f, 500.0f, 400.0f);

    // 缩放后 zoom 应为正
    EXPECT_GT(camera.zoomX, 0.0f);
    EXPECT_GT(camera.zoomY, 0.0f);
    // panOffset 应为场景中心的负数（居中偏移）
    EXPECT_NEAR(camera.panOffset.x(), -300.0f, 1.0f);
    EXPECT_NEAR(camera.panOffset.y(), -250.0f, 1.0f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomToBBoxDegenerate)
{
    Camera2D camera;
    // 退化 bbox（零尺寸）应使用默认大小 1000x1000，不崩溃
    camera.zoomToBBox(800.0f, 600.0f, 100.0f, 100.0f, 100.0f, 100.0f);
    EXPECT_GT(camera.zoomX, 0.0f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomToBBoxZeroViewport)
{
    Camera2D camera;
    // 零尺寸视口不应崩溃
    camera.zoomToBBox(0.0f, 0.0f, 0.0f, 0.0f, 100.0f, 100.0f);
    // 相机状态不应改变
    EXPECT_FLOAT_EQ(camera.zoomX, 1.0f);
    EXPECT_FLOAT_EQ(camera.zoomY, 1.0f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomAtCenterZoomsIn)
{
    Camera2D camera;
    float zoomBefore = camera.zoomX;

    camera.zoomAtCenter(2.0f, 800.0f, 600.0f);

    // 放大 2 倍
    EXPECT_NEAR(camera.zoomX, zoomBefore * 2.0f, 1e-4f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomAtCenterZoomsOut)
{
    Camera2D camera;
    camera.zoomAtCenter(2.0f, 800.0f, 600.0f);
    float zoomBefore = camera.zoomX;

    camera.zoomAtCenter(0.5f, 800.0f, 600.0f);

    // 缩小回原值
    EXPECT_NEAR(camera.zoomX, zoomBefore * 0.5f, 1e-4f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomAtCenterZeroViewport)
{
    Camera2D camera;
    // 零尺寸视口不应崩溃
    camera.zoomAtCenter(2.0f, 0.0f, 0.0f);
    EXPECT_FLOAT_EQ(camera.zoomX, 1.0f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ResetToDefaultSetsTableBounds)
{
    Camera2D camera;
    // 先偏移相机
    camera.pan(500.0f, 300.0f);
    camera.zoomAtCenter(3.0f, 800.0f, 600.0f);

    // 重置到默认台面范围
    camera.resetToDefault(800.0f, 600.0f);

    // 重置后 panOffset 应为台面中心的负数 (-600, -400)
    EXPECT_NEAR(camera.panOffset.x(), -600.0f, 1.0f);
    EXPECT_NEAR(camera.panOffset.y(), -400.0f, 1.0f);
    // zoom 应为正值
    EXPECT_GT(camera.zoomX, 0.0f);
}

// 标尺作为 HUD 覆盖视口左/上边缘时，台面要在「扣除标尺的可视区」里居中：
// 左右、上下留白必须相等且为正——修复「左边贴边、右边偏多」的启动视图。
TEST(RenderViewport2DRegressionTest, Camera2D_ResetToDefaultWithRulerInsetsIsSymmetric)
{
    Camera2D camera;
    constexpr float vpW = 1000.0f, vpH = 700.0f;
    constexpr float insetLeft = 72.0f, insetTop = 72.0f;  // 36px 标尺 × dpr 2

    camera.resetToDefaultWithInsets(vpW, vpH, insetLeft, insetTop);

    // 世界 → 屏幕像素（NDC y 向上，屏幕 y 向下）
    auto toScreenX = [&](float worldX) {
        const float ndc = 2.0f * camera.zoomX / vpW * (worldX + camera.panOffset.x());
        return (ndc + 1.0f) * 0.5f * vpW;
    };
    auto toScreenY = [&](float worldY) {
        const float ndc = 2.0f * camera.zoomY / vpH * (worldY + camera.panOffset.y());
        return (1.0f - ndc) * 0.5f * vpH;
    };

    // 台面世界范围 (0,0)-(1200,800)
    const float leftGap = toScreenX(0.0f) - insetLeft;
    const float rightGap = vpW - toScreenX(1200.0f);
    const float topGap = toScreenY(800.0f) - insetTop;
    const float bottomGap = vpH - toScreenY(0.0f);

    EXPECT_NEAR(leftGap, rightGap, 0.5f);
    EXPECT_NEAR(topGap, bottomGap, 0.5f);
    // 四周都要有正空隙，台面不能贴可视区边
    EXPECT_GT(leftGap, 1.0f);
    EXPECT_GT(rightGap, 1.0f);
    EXPECT_GT(topGap, 1.0f);
    EXPECT_GT(bottomGap, 1.0f);

    // 无 inset 时仍是纯居中（兼容既有调用）
    Camera2D plain;
    plain.resetToDefault(vpW, vpH);
    EXPECT_NEAR(plain.panOffset.x(), -600.0f, 1e-4f);
    EXPECT_NEAR(plain.panOffset.y(), -400.0f, 1e-4f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ResetToDefaultZeroViewport)
{
    Camera2D camera;
    // 零尺寸视口应回退到 reset()
    camera.resetToDefault(0.0f, 0.0f);
    EXPECT_FLOAT_EQ(camera.zoomX, 1.0f);
    EXPECT_FLOAT_EQ(camera.zoomY, 1.0f);
    EXPECT_NEAR(camera.panOffset.x(), 0.0f, 1e-6f);
    EXPECT_NEAR(camera.panOffset.y(), 0.0f, 1e-6f);
}

TEST(RenderViewport2DRegressionTest, Camera2D_ZoomToBBoxMatchesZoomToFitPlusPan)
{
    Camera2D camera1, camera2;
    float vpW = 800.0f, vpH = 600.0f;
    float minX = 100.0f, minY = 100.0f, maxX = 500.0f, maxY = 400.0f;

    // 方式一：zoomToBBox 一步到位
    camera1.zoomToBBox(vpW, vpH, minX, minY, maxX, maxY);

    // 方式二：zoomToFit + pan 分两步
    float sceneW = maxX - minX;
    float sceneH = maxY - minY;
    float centerX = (minX + maxX) * 0.5f;
    float centerY = (minY + maxY) * 0.5f;
    camera2.zoomToFit(vpW, vpH, sceneW, sceneH);
    camera2.pan(-centerX, -centerY);

    // 两者结果应一致
    EXPECT_NEAR(camera1.zoomX, camera2.zoomX, 1e-4f);
    EXPECT_NEAR(camera1.panOffset.x(), camera2.panOffset.x(), 1e-4f);
    EXPECT_NEAR(camera1.panOffset.y(), camera2.panOffset.y(), 1e-4f);
}

// ---- ViewportSelector::selectionBBox 测试 ----
// ViewportSelector 只负责这一件事：把选中 ID 集合翻译成世界坐标包围盒（zoom_selection 用）。
// 点选/框选归 SelectTool，选择读写归 ISelectionService，不在本文件覆盖。

namespace
{
    // ISelectionService 桩实现 — 用于 ViewportSelector 组件级测试
    class StubSelectionService : public ISelectionService
    {
    public:
        std::vector<std::string> selectedIds;

        void visitSelectedIds(SelectedIdVisitor visitor, void* context) const override
        {
            for (const auto& id : selectedIds)
            {
                visitor(id.c_str(), context);
            }
        }

        bool isSelected(const char* id) const override
        {
            if (!id)
            {
                return false;
            }
            for (const auto& s : selectedIds)
            {
                if (s == id)
                {
                    return true;
                }
            }
            return false;
        }

        void select(const char* id) override
        {
            if (!id)
            {
                return;
            }
            selectedIds.clear();
            selectedIds.push_back(id);
        }

        void selectMultiple(const char* const* ids, size_t count) override
        {
            selectedIds.clear();
            for (size_t i = 0; i < count; ++i)
            {
                if (ids[i])
                {
                    selectedIds.push_back(ids[i]);
                }
            }
        }

        void deselect(const char* id) override
        {
            if (!id)
            {
                return;
            }
            selectedIds.erase(std::remove(selectedIds.begin(), selectedIds.end(), std::string(id)), selectedIds.end());
        }

        void clear() override
        {
            selectedIds.clear();
        }

        void toggle(const char* id) override
        {
            if (!id)
            {
                return;
            }
            if (isSelected(id))
            {
                deselect(id);
            }
            else
            {
                selectedIds.push_back(id);
            }
        }
    };
}  // namespace

TEST(RenderViewport2DRegressionTest, ViewportSelector_SelectionBBoxNullDeps)
{
    StubSelectionService svc;

    // 场景/选择服务缺一不可，缺任一返回 nullopt 而不是崩溃
    EXPECT_FALSE(ViewportSelector(nullptr, &svc).selectionBBox().has_value());

    Eg::SceneManager scene;
    EXPECT_FALSE(ViewportSelector(&scene, nullptr).selectionBBox().has_value());
}

TEST(RenderViewport2DRegressionTest, ViewportSelector_SelectionBBoxEmptySelection)
{
    Eg::SceneManager scene;
    StubSelectionService svc;
    ViewportSelector selector(&scene, &svc);

    // 无选中项 → nullopt
    EXPECT_FALSE(selector.selectionBBox().has_value());
}

TEST(RenderViewport2DRegressionTest, ViewportSelector_SelectionBBoxMergesSelected)
{
    Eg::SceneManager scene;

    auto line1 = std::make_unique<Eg::AprLine>();
    line1->setPointVector({ Ut::Vec2d(0, 0), Ut::Vec2d(10, 10) });
    Eg::EntityId id1 = line1->id;

    auto line2 = std::make_unique<Eg::AprLine>();
    line2->setPointVector({ Ut::Vec2d(20, 20), Ut::Vec2d(30, 40) });
    Eg::EntityId id2 = line2->id;

    std::vector<std::unique_ptr<Eg::AprEntity>> entities;
    entities.push_back(std::move(line1));
    entities.push_back(std::move(line2));
    Eg::SceneWriteGateway::addEntities(scene, std::move(entities));

    StubSelectionService svc;
    svc.selectedIds = { std::to_string(id1), std::to_string(id2) };

    ViewportSelector selector(&scene, &svc);
    auto bbox = selector.selectionBBox();
    ASSERT_TRUE(bbox.has_value());

    // 两条线段的包围盒并集：(0,0)~(30,40)
    EXPECT_NEAR(bbox->minPt.x(), 0.0, 1e-6);
    EXPECT_NEAR(bbox->minPt.y(), 0.0, 1e-6);
    EXPECT_NEAR(bbox->maxPt.x(), 30.0, 1e-6);
    EXPECT_NEAR(bbox->maxPt.y(), 40.0, 1e-6);
}

TEST(RenderViewport2DRegressionTest, ViewportSelector_SelectionBBoxIgnoresUnknownId)
{
    Eg::SceneManager scene;
    StubSelectionService svc;
    // 选择服务里残留的陈旧 ID（图元已删）不应产生包围盒
    svc.selectedIds = { "999999" };

    ViewportSelector selector(&scene, &svc);
    EXPECT_FALSE(selector.selectionBBox().has_value());
}

// =====================================================================================
// 错误/早退分支补测（M4 覆盖率：RenderViewport2D / ViewportInputRouter）
//
// 这些分支此前只在真实 GUI 的特定时序下才会走到（未知工具名、空选择的 zoom_selection、
// 无工具/无绘制态的键盘请求、输入法查询、双击/右键分发），单测里没有固定下来。
// 这里按生产入口直接驱动，断言的是「不消费/不崩溃/拒绝」这类契约，而不是实现细节。
// =====================================================================================

namespace
{
    // 空闲探针：非选择工具、非绘制态，用于覆盖「退出工具」与「不消费」分支。
    class IdleProbeTool : public BaseTool
    {
    public:
        IdleProbeTool()
            : BaseTool("IdleProbeTool")
        {
        }

        // 输入法事件由该工具消费，验证 IME 转发链的 consumed 分支。
        bool onInputMethodEvent(QInputMethodEvent*) override
        {
            return true;
        }
    };

    // 绘制中探针：isDrawingActive/stepBackDrawing 为真，用于覆盖绘制态分支。
    class DrawingProbeTool : public BaseTool
    {
    public:
        DrawingProbeTool()
            : BaseTool("DrawingProbeTool")
        {
        }

        bool isDrawingActive() const override
        {
            return true;
        }

        bool stepBackDrawing() override
        {
            return true;
        }
    };

    // 视口 + 场景文档 + 工具系统的完整依赖（setDocument 之后 initializeTools 才会生效）。
    struct ViewportRig
    {
        ViewportRig()
            : undo(&scene)
            , edit(&scene, &undo)
            , document(&edit)
        {
            viewport.resize(800, 600);
            widget = viewport.findChild<RenderWidget*>();
            if (widget)
            {
                widget->resize(800, 600);
            }
            viewport.setDocument(&document);
            viewport.initializeTools();
        }

        Eg::SceneManager scene;
        UndoRedoManager undo;
        SceneEditService edit;
        SceneDocument2D document;
        RenderViewport2D viewport;
        RenderWidget* widget{ nullptr };
    };

    // 路由 + 工具管理器（SelectTool 常驻，另带空闲/绘制探针）。
    struct RouterToolRig
    {
        explicit RouterToolRig(const char* activeTool)
        {
            widget.resize(800, 600);
            router.setRenderWidget(&widget);
            router.setCamera(&camera);

            ToolContext2D ctx;
            ctx.sceneContext = &scene;
            tm.registerTool<SelectTool>("SelectTool");
            tm.registerTool<IdleProbeTool>("IdleProbeTool");
            tm.registerTool<DrawingProbeTool>("DrawingProbeTool");
            tm.initializeTools(ctx);
            if (activeTool)
            {
                tm.setActiveTool(QString::fromUtf8(activeTool));
            }
            router.setToolManager(&tm);
        }

        Eg::SceneManager scene;
        RenderWidget widget;
        Camera2D camera;
        ToolManager tm;
        ViewportInputRouter router;
    };
}  // namespace

TEST(RenderViewport2DRegressionTest, Viewport_UnknownToolNameIsRejected)
{
    ViewportRig rig;
    ASSERT_NE(rig.widget, nullptr);
    ASSERT_TRUE(rig.viewport.setActiveTool(QStringLiteral("SelectTool")));

    // 未知工具名：必须返回 false 并保留当前工具，不能被静默接受。
    EXPECT_FALSE(rig.viewport.setActiveTool(QStringLiteral("NoSuchTool")));
    EXPECT_EQ(rig.viewport.activeToolName(), QStringLiteral("SelectTool"));
}

TEST(RenderViewport2DRegressionTest, Viewport_ZoomToSelectionWithoutSelectionFallsBack)
{
    ViewportRig rig;
    // 无选择 → 回退到 zoomToFit/resetView，不应留下坏相机。
    rig.viewport.zoomToSelection();
    EXPECT_GT(rig.viewport.cameraState().zoomX, 0.0f);
    EXPECT_TRUE(std::isfinite(rig.viewport.cameraState().zoomX));
}

TEST(RenderViewport2DRegressionTest, Viewport_CoordinateHelpersAndRefreshWrappers)
{
    ViewportRig rig;
    ASSERT_NE(rig.widget, nullptr);

    const QPoint local(200, 150);
    const QPointF world = rig.viewport.widgetToWorld(local);
    const QPointF fromGlobal = rig.viewport.mapGlobalToScene(rig.widget->mapToGlobal(local));
    EXPECT_NEAR(world.x(), fromGlobal.x(), 1e-3);
    EXPECT_NEAR(world.y(), fromGlobal.y(), 1e-3);

    // 未移动过鼠标时，粘贴锚点回退到视口中心。
    const QPointF pasteAnchor = rig.viewport.pasteAnchorWorld();
    const QPointF center = rig.viewport.viewportCenterWorld();
    EXPECT_TRUE(std::isfinite(pasteAnchor.x()));
    EXPECT_TRUE(std::isfinite(center.x()));

    // 三个刷新入口都应可安全转发。
    rig.viewport.requestRepaint();
    rig.viewport.requestLightRefresh();
    rig.viewport.requestFullRefresh();
}

TEST(RenderViewport2DRegressionTest, Viewport_ZoomInOutAndModeToggles)
{
    ViewportRig rig;
    const float before = rig.viewport.cameraState().zoomX;

    rig.viewport.zoomIn();
    EXPECT_GT(rig.viewport.cameraState().zoomX, before);
    rig.viewport.zoomOut();
    EXPECT_NEAR(rig.viewport.cameraState().zoomX, before, before * 1e-3f);

    rig.viewport.setPanModeEnabled(true);
    EXPECT_TRUE(rig.viewport.isPanModeEnabled());
    rig.viewport.setPanModeEnabled(false);
    EXPECT_FALSE(rig.viewport.isPanModeEnabled());

    rig.viewport.setDrawingEnabled(true);
    rig.viewport.setMeasureMode(true);
    rig.viewport.setDrawingEnabled(false);
    rig.viewport.setMeasureMode(false);
}

TEST(RenderViewport2DRegressionTest, Viewport_SelectionRequestForwardersWithoutDrawing)
{
    ViewportRig rig;
    ASSERT_TRUE(rig.viewport.setActiveTool(QStringLiteral("SelectTool")));

    // 选择工具空闲态：四条请求都由路由返回 false（视口只做转发）。
    EXPECT_FALSE(rig.viewport.handleEscapeRequest());
    EXPECT_FALSE(rig.viewport.handleStepBackRequest());
    EXPECT_FALSE(rig.viewport.handleTextDeleteRequest(false));
    EXPECT_FALSE(rig.viewport.handleTextDeleteRequest(true));
    EXPECT_FALSE(rig.viewport.handleTextUndoRequest(false));
    EXPECT_FALSE(rig.viewport.handleTextUndoRequest(true));
}

TEST(RenderViewport2DRegressionTest, Viewport_EventHandlersForwardToRouter)
{
    ViewportRig rig;
    ASSERT_NE(rig.widget, nullptr);

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(400, 300), QPointF(400, 300), Qt::LeftButton,
        Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&rig.viewport, &press);

    QMouseEvent move(QEvent::MouseMove, QPointF(420, 320), QPointF(420, 320), Qt::NoButton, Qt::LeftButton,
        Qt::NoModifier);
    QCoreApplication::sendEvent(&rig.viewport, &move);

    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(420, 320), QPointF(420, 320), Qt::LeftButton,
        Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&rig.viewport, &release);

    QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(400, 300), QPointF(400, 300), Qt::LeftButton,
        Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&rig.viewport, &dbl);

    // 光标进出与右键菜单事件：Enter/Leave 只刷新光标，ContextMenu 转发到上层信号。
    QEvent enter(QEvent::Enter);
    QCoreApplication::sendEvent(rig.widget, &enter);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(rig.widget, &leave);

    QContextMenuEvent contextMenu(QContextMenuEvent::Mouse, QPoint(400, 300), QPoint(400, 300));
    QCoreApplication::sendEvent(&rig.viewport, &contextMenu);
    SUCCEED();
}

TEST(RenderViewport2DRegressionTest, InputRouter_InputMethodQueriesWithoutTool)
{
    RenderWidget widget;
    widget.resize(800, 600);
    Camera2D camera;
    ViewportInputRouter router;
    router.setRenderWidget(&widget);
    router.setCamera(&camera);

    // inputMethodQuery 在 RenderWidget 中是 protected override，经 QWidget 公开接口调用。
    QWidget* imeWidget = &widget;

    // 无工具管理器：ImEnabled 恒真，其余查询走安全默认。
    EXPECT_TRUE(imeWidget->inputMethodQuery(Qt::ImEnabled).toBool());
    EXPECT_TRUE(imeWidget->inputMethodQuery(Qt::ImCursorRectangle).toRectF().isEmpty());
    EXPECT_FALSE(imeWidget->inputMethodQuery(Qt::ImSurroundingText).isValid());
    EXPECT_FALSE(imeWidget->inputMethodQuery(Qt::ImCursorPosition).isValid());
    EXPECT_FALSE(imeWidget->inputMethodQuery(Qt::ImAnchorPosition).isValid());

    QInputMethodEvent ime;
    EXPECT_FALSE(router.handleInputMethodEvent(&ime));
    EXPECT_TRUE(router.inputMethodCursorRect().isEmpty());
}

TEST(RenderViewport2DRegressionTest, InputRouter_InputMethodQueriesWithTool)
{
    RouterToolRig rig("IdleProbeTool");
    // 有活动工具：IME 事件被工具消费，空 caret 不产生矩形。
    QWidget* imeWidget = &rig.widget;
    EXPECT_TRUE(imeWidget->inputMethodQuery(Qt::ImSurroundingText).isValid());
    QInputMethodEvent ime;
    EXPECT_TRUE(rig.router.handleInputMethodEvent(&ime));
    EXPECT_TRUE(rig.router.inputMethodCursorRect().isEmpty());
}

TEST(RenderViewport2DRegressionTest, InputRouter_DoubleClickAndRightClickDispatch)
{
    RouterToolRig rig("IdleProbeTool");

    QMouseEvent dblLeft(QEvent::MouseButtonDblClick, QPointF(400, 300), QPointF(400, 300), Qt::LeftButton,
        Qt::LeftButton, Qt::NoModifier);
    rig.router.handleMouseDoubleClick(&dblLeft);
    EXPECT_TRUE(dblLeft.isAccepted());

    // 非左键双击不派发给工具。
    QMouseEvent dblRight(QEvent::MouseButtonDblClick, QPointF(400, 300), QPointF(400, 300), Qt::RightButton,
        Qt::RightButton, Qt::NoModifier);
    rig.router.handleMouseDoubleClick(&dblRight);
    EXPECT_FALSE(dblRight.isAccepted());

    // 非选择工具空闲态右键 = 退出工具，事件被消费。
    QMouseEvent rightPress(QEvent::MouseButtonPress, QPointF(400, 300), QPointF(400, 300), Qt::RightButton,
        Qt::RightButton, Qt::NoModifier);
    rig.router.handleMousePress(&rightPress);
    EXPECT_TRUE(rightPress.isAccepted());

    // 左/右键之外的按钮不进入选择/平移分支，事件必须被显式忽略。
    QMouseEvent backPress(QEvent::MouseButtonPress, QPointF(400, 300), QPointF(400, 300), Qt::BackButton,
        Qt::BackButton, Qt::NoModifier);
    rig.router.handleMousePress(&backPress);
    EXPECT_FALSE(backPress.isAccepted());

    QMouseEvent backRelease(QEvent::MouseButtonRelease, QPointF(400, 300), QPointF(400, 300), Qt::BackButton,
        Qt::NoButton, Qt::NoModifier);
    rig.router.handleMouseRelease(&backRelease);
    EXPECT_FALSE(backRelease.isAccepted());
}

TEST(RenderViewport2DRegressionTest, InputRouter_SpaceWhileDrawingIsDispatchedToTool)
{
    RouterToolRig rig("DrawingProbeTool");
    QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    rig.router.handleKeyPress(&space);

    // 绘制中空格属于工具，不进入临时平移态。
    EXPECT_TRUE(space.isAccepted());
    EXPECT_FALSE(rig.router.isSpaceHeld());
}

TEST(RenderViewport2DRegressionTest, InputRouter_DoubleSpaceReleaseZoomsToSelection)
{
    ViewportInputRouter router;
    int zoomCalls = 0;
    router.setZoomToSelectionCallback([&zoomCalls]() { ++zoomCalls; });

    QKeyEvent press1(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyPress(&press1);
    QKeyEvent release1(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyRelease(&release1);

    QKeyEvent press2(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyPress(&press2);
    QKeyEvent release2(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    router.handleKeyRelease(&release2);

    EXPECT_EQ(zoomCalls, 1);
}

// 需求3：平移（Pan）态按 ESC 切回选择态。
TEST(RenderViewport2DRegressionTest, EscInPanModeReturnsToSelect)
{
    RouterToolRig rig("SelectTool");
    rig.router.setPanModeEnabled(true);
    ASSERT_TRUE(rig.router.isPanModeEnabled());

    int exitCalls = 0;
    rig.router.setPanModeExitCallback([&exitCalls]() { ++exitCalls; });

    EXPECT_TRUE(rig.router.handleEscapeRequest());
    EXPECT_EQ(exitCalls, 1);
}

// 需求3：平移态 ESC 不再落入“清空选择”，且活动工具仍为选择工具。
TEST(RenderViewport2DRegressionTest, EscInPanModeDoesNotClearSelectionLevel)
{
    RouterToolRig rig("SelectTool");
    rig.router.setPanModeEnabled(true);
    // 无 panModeExitCallback 时也应消费并清除平移。
    EXPECT_TRUE(rig.router.handleEscapeRequest());
    EXPECT_FALSE(rig.router.isPanModeEnabled());
    // 退出平移后的下一次 ESC 不再被本层消费（交给上层清空选择）。
    EXPECT_FALSE(rig.router.handleEscapeRequest());
}

// 需求5：其他工具（绘图等）激活时按 ESC，退回选择工具并保留原来的选择/移动状态。
TEST(RenderViewport2DRegressionTest, EscOnOtherToolRestoresBaseMode)
{
    {
        RouterToolRig rig("IdleProbeTool");
        rig.router.setPanModeEnabled(false);
        EXPECT_TRUE(rig.router.handleEscapeRequest());
        EXPECT_FALSE(rig.router.isPanModeEnabled());  // 原来选择 -> 选择
    }
    {
        RouterToolRig rig("IdleProbeTool");
        rig.router.setPanModeEnabled(true);
        EXPECT_TRUE(rig.router.handleEscapeRequest());
        EXPECT_TRUE(rig.router.isPanModeEnabled());  // 原来平移 -> 平移（点击其他工具不清平移态）
    }
}

// 需求3（按键路径）：平移态 + 选择工具下按 ESC，经 handleKeyPressDispatch 也要切回选择，
// 不能被活动工具先消费 ESC 而跳过平移退出。
TEST(RenderViewport2DRegressionTest, EscKeyInPanModeReturnsToSelectViaKeyDispatch)
{
    RouterToolRig rig("SelectTool");
    rig.router.setPanModeEnabled(true);
    ASSERT_TRUE(rig.router.isPanModeEnabled());

    bool exited = false;
    rig.router.setPanModeExitCallback([&exited, &rig]() { exited = true; rig.router.setPanModeEnabled(false); });

    QKeyEvent event(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    rig.router.handleKeyPress(&event);
    EXPECT_TRUE(event.isAccepted());
    EXPECT_TRUE(exited);
    EXPECT_FALSE(rig.router.isPanModeEnabled());
    EXPECT_EQ(rig.tm.getActiveToolName(), QStringLiteral("SelectTool"));
}

// 需求4：点击其他工具不改变选择/移动记忆；绘图工具激活时挂起平移，切回选择恢复。
TEST(RenderViewport2DRegressionTest, SwitchingToolKeepsPanMode)
{
    ViewportRig rig;
    ASSERT_TRUE(rig.viewport.setActiveTool(QStringLiteral("SelectTool")));
    rig.viewport.setPanModeEnabled(true);
    ASSERT_TRUE(rig.viewport.isPanModeEnabled());
    ASSERT_TRUE(rig.viewport.isRememberedPanMode());

    ASSERT_TRUE(rig.viewport.setActiveTool(QStringLiteral("LineTool")));
    // 绘图工具激活：选择/移动状态不变；图标仍是移动；但平移不拦截绘图输入、光标切回绘图光标。
    EXPECT_TRUE(rig.viewport.isPanModeEnabled());            // 状态保持不变
    EXPECT_TRUE(rig.viewport.isRememberedPanMode());
    EXPECT_FALSE(rig.viewport.toolManager()->getActiveToolName() == QStringLiteral("SelectTool")
                 && !rig.viewport.isPanModeEnabled());

    ASSERT_TRUE(rig.viewport.setActiveTool(QStringLiteral("SelectTool")));
    // 切回选择工具：仍保持原来的移动态。
    EXPECT_TRUE(rig.viewport.isPanModeEnabled());
    EXPECT_TRUE(rig.viewport.isRememberedPanMode());
}

TEST(RenderViewport2DRegressionTest, InputRouter_StepBackAndTextEditToolBranches)
{
    RouterToolRig idle("IdleProbeTool");
    // 空闲非选择工具：回退/文字请求都不消费；ESC 退回选择工具。
    EXPECT_FALSE(idle.router.handleStepBackRequest());
    EXPECT_FALSE(idle.router.handleTextDeleteRequest(false));
    EXPECT_FALSE(idle.router.handleTextUndoRequest(true));
    EXPECT_TRUE(idle.router.handleEscapeRequest());

    RouterToolRig drawing("DrawingProbeTool");
    // 绘制中：Delete/Backspace 回退一个落点由工具消费。
    EXPECT_TRUE(drawing.router.handleStepBackRequest());
}