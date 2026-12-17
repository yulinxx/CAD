#pragma once

// 共享渲染 kit：转发现有 2D 场景刷新协调器，不复制实现。
// 单独成头而不是并入 UiCad/View.h：协调器依赖 UI2D 的渲染类型，
// 只有真正接线的视口代码才需要它。
#include "../../../src/UI/Render/SceneRefreshCoordinator.h"
