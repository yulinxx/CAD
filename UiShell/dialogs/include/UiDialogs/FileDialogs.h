#pragma once

#include <QJsonObject>
#include <QString>

#include "UiShell/Contract/DialogRegistry.h"

namespace AA::filedialog
{
    // 文件打开对话框（导入用；保存/导出不在本次范围）。
    inline constexpr const char* kFileOpenDlgId = "dialog.file.open";

    namespace Param
    {
        // 与 AA::about::Param 同例：标题/过滤器/初始目录，均可选；空值走工厂默认。
        constexpr const char* Title = "title";
        constexpr const char* Filter = "filter";
        constexpr const char* InitialDir = "initialDir";
    }  // namespace Param

    namespace Result
    {
        // Accepted 时选中文件路径；Rejected/Cancelled 时无此键。
        inline constexpr const char* FilePath = "filePath";
    }  // namespace Result

    // 默认实现（Widgets）：包装系统 QFileDialog；客户在 createCustomerModule() 里注册工厂实例
    // 即可用同一 dialogId 覆盖（注册表语义：后注册覆盖先注册）。
    // 固定 DontUseNativeDialog：offscreen 可测，且外观与各客户皮肤方向一致。
    class FileDialogFactory final : public IDialogFactory
    {
    public:
        DialogResult openDialog(QWidget* parent, const QJsonObject& params = {}) override;
        // 入参：title/filter/initialDir 均为可选字符串；出参：选中路径 filePath。
        DialogDescriptor descriptor() const override;
    };
}  // namespace AA::filedialog
