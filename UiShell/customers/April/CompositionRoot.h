#pragma once

#include <memory>

#include <QPoint>

// 需要完整类型（unique_ptr 成员）
#include "ports/CompositionRootAdapter.h"

namespace AA
{
    class IShellRuntime;
}

namespace CadUi
{
    class Runtime;
    class Services;
    class CompositionPorts;   // 过渡期窄口（公共头 UiCad/Ports/CompositionPorts.h）；此处仅前向声明
}

namespace Apr
{
    class AprilWorkbench;
    class Commands;
    class DrawToolSwitchRegistry;
    class ICommandSink;
    class OperationCommandSink;

    // #2 组合根接线结果：Runtime 由客户模块持有，wiring 只借用它产出的 Services。
    struct CompositionRootWiring
    {
        CadUi::Services* services = nullptr;         // Runtime::services()（未 build 时是 NullServices）
        CadUi::CompositionPorts* ports = nullptr;    // 迁移期窄口；NullServices 时为 nullptr

        // 关键：adapter 及其 viewportFactory 必须长期存活。
        // 早期版本在 wireCompositionRoot() 栈上构造 adapter，函数返回后
        // AprilWorkbench 持有的是悬空指针（AprilShell 启动即崩）。
        std::unique_ptr<CompositionRootAdapter> adapter;

        bool built = false;                                     // 组合根已装配（Services 非空实现）
        bool wired = false;                                     // viewport factory + command sink 已接线
    };

    // 对 Runtime 产出的 Services 接线：视口服务 + 客户侧 OperationCommandSink。
    bool wireCompositionRoot(CadUi::Services& services,
                             AprilWorkbench& workbench,
                             Commands& commands,
                             CompositionRootAdapter& adapter,
                             OperationCommandSink& sink,
                             DrawToolSwitchRegistry& toolSwitchRegistry);

    // 低耦合：UiShell 不知道 Main。customers/April 自己提供命令出口并注入 Commands。
    // 传 nullptr 可清空。
    void attachCommandSink(Commands& commands, ICommandSink* sink);

    // #2 全链路：客户持有 CadUi::Runtime（唯一组合根 owner），这里只做接线。
    // 不创建/查找任何组合根；未装配时 built/wired=false，adapter 仍可安全使用空服务。
    bool attachCompositionRoot(CadUi::Runtime& runtime,
                               AprilWorkbench& workbench,
                               Commands& commands,
                               CompositionRootWiring& wiring,
                               OperationCommandSink& sink,
                               DrawToolSwitchRegistry& toolSwitchRegistry);

    void showRuntimeContextMenu(AA::IShellRuntime* runtime, const char* menuId, const QPoint& globalPos);
}  // namespace Apr
