#pragma once

#include <QString>

#include <cstddef>

namespace CadUi
{
struct ImportCommandSpec
{
    const char* command = nullptr;
    const char* title = nullptr;
    const char* filter = nullptr;
};

// 文件对话框描述；真正的文件选择与导入由调用方装配提供。
const ImportCommandSpec* importCommandSpecs(std::size_t& count);
const ImportCommandSpec* findImportCommandSpec(const QString& commandId);
bool isImportCommand(const QString& commandId);

// 绘图命令与视口工具名的双向转换；唯一事实来源是 2D 命令目录。
QString toolNameForCommandId(const QString& commandId);
QString commandIdForToolName(const QString& toolName);
} // namespace CadUi
