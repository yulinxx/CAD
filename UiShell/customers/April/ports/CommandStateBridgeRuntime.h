#pragma once

// 客户侧薄胶水：把外壳运行时的“刷新命令态”能力适配成纯回调，
// 避免在 CustomerModule.cpp 里直接包含 Assembly 层头（见 UiLayerCheck 客户层规则）。
// 客户命令态刷新桥本身只认识 std::function，不依赖 IShellRuntime。

#include <functional>

namespace AA
{
    class IShellRuntime;
}

namespace Apr
{
    // 返回一个回调：调用时若 runtime 非空则请求外壳重新查询并刷新菜单/工具栏命令态。
    // runtime 为空返回空回调（拆除阶段）。
    std::function<void()> makeRefreshCommandsCallback(AA::IShellRuntime* runtime);
}  // namespace Apr
