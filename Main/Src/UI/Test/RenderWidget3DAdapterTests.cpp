/**
 * @file RenderWidget3DAdapterTests.cpp
 * @brief RenderWidget3DAdapter 回归测试 — 覆盖生命周期、回调、状态查询、接口兼容
 *
 * P5 测试扩展 (2026-07-30): 补 RenderWidget3DAdapter 的最小闭环测试
 *
 * 注意：需要 QWidget parent 的测试（initialize/setScene/setCamera）需要 QApplication 实例，
 * 当前版本以组件级测试为主。
 */

#include <gtest/gtest.h>
#include "UI/Render/RenderWidget3DAdapter.h"

// ---- 生命周期测试 ----

TEST(RenderWidget3DAdapterTest, Construction)
{
    RenderWidget3DAdapter adapter;
    EXPECT_FALSE(adapter.isReady());
    EXPECT_FALSE(adapter.isRenderLoopRunning());
}

TEST(RenderWidget3DAdapterTest, ShutdownWithoutInit)
{
    RenderWidget3DAdapter adapter;
    adapter.shutdown();
    EXPECT_FALSE(adapter.isReady());
}

// ---- 状态查询测试 ----

TEST(RenderWidget3DAdapterTest, RenderLoopNotRunningWithoutInit)
{
    RenderWidget3DAdapter adapter;
    EXPECT_FALSE(adapter.isRenderLoopRunning());

    adapter.setRenderLoopEnabled(true);
    EXPECT_FALSE(adapter.isRenderLoopRunning());  // 未初始化，渲染循环不运行
}

TEST(RenderWidget3DAdapterTest, SelectedNodeId_DefaultEmpty)
{
    RenderWidget3DAdapter adapter;
    EXPECT_EQ(adapter.selectedNodeId(), QString());
    EXPECT_TRUE(adapter.selectedPathNames().isEmpty());
}

// ---- Widget 访问测试 ----

TEST(RenderWidget3DAdapterTest, Widget_ReturnsNullWithoutInit)
{
    RenderWidget3DAdapter adapter;
    EXPECT_EQ(adapter.widget(), nullptr);
}

// ---- 渲染循环控制测试 ----

TEST(RenderWidget3DAdapterTest, RenderLoop_ToggleWithoutInit)
{
    RenderWidget3DAdapter adapter;
    adapter.setRenderLoopEnabled(true);
    EXPECT_FALSE(adapter.isRenderLoopRunning());
    adapter.setRenderLoopEnabled(false);
    EXPECT_FALSE(adapter.isRenderLoopRunning());
}

// ---- 多次 shutdown 测试 ----

TEST(RenderWidget3DAdapterTest, DoubleShutdown)
{
    RenderWidget3DAdapter adapter;
    adapter.shutdown();
    adapter.shutdown();
    EXPECT_FALSE(adapter.isReady());
}

// ---- 空路径选择测试 ----

TEST(RenderWidget3DAdapterTest, SelectedPathNames_DefaultEmpty)
{
    RenderWidget3DAdapter adapter;
    EXPECT_TRUE(adapter.selectedPathNames().isEmpty());
}
