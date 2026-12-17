#pragma once

#ifndef BUILD_UI3D
#define BUILD_UI3D 0
#endif

#include <QString>
#include <QVariantMap>

#include <cstddef>

#include "UI/Command/OperationTypes.h"
#include "UiCad/Commands.h"

class OperationBus;

#if BUILD_UI3D
class OperationBus3D;
#endif

namespace CadPorts
{
    struct ImportCommandSpec
    {
        const char* command = nullptr;
        const char* title = nullptr;
        const char* filter = nullptr;
    };

    // 文件对话框描述只属于命令策略；真正的文件选择与导入由客户装配提供。
    const ImportCommandSpec* importCommandSpecs(std::size_t& count);
    const ImportCommandSpec* findImportCommandSpec(const QString& commandId);
    bool isImportCommand(const QString& commandId);

    // 绘图命令与视口工具名的双向转换；唯一事实来源是 CommandCatalog 的 toolName 条目。
    // 支持 tool.line 等 canonical ID、2d.draw_line 等历史别名以及 LineTool 回写名。
    QString toolNameForCommandId(const QString& commandId);
    QString commandIdForToolName(const QString& toolName);

    using CadCommandRoute = CadUi::CadCommandRoute;
    using CadCommandState = CadUi::CadCommandState;
    using CadCommandResult = CadUi::CadCommandResult;

    enum class BareOperationPolicy
    {
        // April 的旧路径：即使 handler 缺失也调用 bus->run()，由总线记录缺失。
        RunMissingThroughBus,
        // AprilX 的旧路径：裸 operation 在调用总线前检查 handler。
        RequireHandler,
    };

    CadCommandResult executeSingle2D(const QString& commandId,
        OperationBus* bus,
        const QVariantMap& params,
        BareOperationPolicy barePolicy);

#if BUILD_UI3D
    // 仅在 3D 目录映射且 handler 已注册时调用总线；未命中时不接触任何 2D bus。
    CadCommandResult executeSingle3D(const QString& commandId, OperationBus3D* bus, const QVariantMap& params);
#endif
}  // namespace CadPorts
