#include "CommandStateBridgeRuntime.h"

#include "UiShell/Assembly/IShellRuntime.h"

namespace Apr
{
    std::function<void()> makeRefreshCommandsCallback(AA::IShellRuntime* runtime)
    {
        if (!runtime)
            return {};
        return [runtime]() { runtime->refreshCommands(); };
    }
}  // namespace Apr
