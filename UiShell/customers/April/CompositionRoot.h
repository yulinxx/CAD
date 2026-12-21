#pragma once

#include <memory>

#include <QPoint>

namespace AA
{
    class IShellRuntime;
}

namespace CadUi
{
    class Runtime;
    class Services;
}

namespace Apr
{
    class AprilWorkbench;
    class Commands;
    class ICommandSink;
    class OperationCommandSink;

    // 组合根接线结果：Runtime 由客户模块持有，wiring 只借用它产出的 Services。
    // P1 WP2 起客户不再经旧组合端口 / 自建视口工厂访问引擎：
    // 所有能力都从 CadUi::Services 的域接口取得。
    struct CompositionRootWiring
    {
        CadUi::Services* services = nullptr;   // Runtime::services()（未 build 时是 NullServices）

        bool built = false;                                     // 组合根已装配（Services 非空实现）
        bool wired = false;                                     // 视口工厂 + 命令出口已接线
    };

    // 对 Runtime 产出的 Services 接线：视口服务 + 客户侧 OperationCommandSink。
    bool wireCompositionRoot(CadUi::Services& services,
                             AprilWorkbench& workbench,
                             Commands& commands,
                             OperationCommandSink& sink);

    // 低耦合：UiShell 不知道 Main。customers/April 自己提供命令出口并注入 Commands。
    // 传 nullptr 可清空。
    void attachCommandSink(Commands& commands, ICommandSink* sink);

    // 全链路：客户持有 CadUi::Runtime（唯一组合根 owner），这里只做接线。
    // 不创建/查找任何组合根；未装配时 built/wired=false。
    bool attachCompositionRoot(CadUi::Runtime& runtime,
                               AprilWorkbench& workbench,
                               Commands& commands,
                               CompositionRootWiring& wiring,
                               OperationCommandSink& sink);

    void showRuntimeContextMenu(AA::IShellRuntime* runtime, const char* menuId, const QPoint& globalPos);
}  // namespace Apr
