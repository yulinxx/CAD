#pragma once

#include <functional>

#include "UiCad/Files.h"

namespace CadUi
{
// 基于回调后端的 IImportExport 适配器：文件列表原样交给现有导入流程，
// 结果也原样返回，适配器不解析文件格式。
class FilesAdapter final : public IImportExport
{
public:
    using ImportCallback = std::function<ImportResult(const QStringList&)>;
    using ExtensionsCallback = std::function<QStringList(const QString&)>;
    using ImportOneCallback = std::function<ImportResult(const QString&, const FileImportOptions&)>;
    using ImportImageCallback = std::function<ImportResult(const QString&, double, double)>;
    using IsImageExtensionCallback = std::function<bool(const QString&)>;
    using ImportWithProgressCallback = std::function<ImportResult(const QString&, const FileImportOptions&, QWidget*)>;
    using DispatchCallback = std::function<bool(const QString&, QWidget*)>;

    explicit FilesAdapter(ImportCallback importFiles);

    ImportResult importFiles(const QStringList& files) override;
    QStringList importableExtensions(const QString& workbenchId) const override;
    ImportResult importFile(const QString& path, const FileImportOptions& options) override;
    ImportResult importImageAt(const QString& path, double worldX, double worldY) override;
    bool isImageExtension(const QString& extension) const override;
    ImportResult importFileWithProgress(const QString& path, const FileImportOptions& options,
                                        QWidget* parent) override;
    bool dispatchImportCommand(const QString& commandId, QWidget* parent) override;
    void setPostImportCallbacks(WorkbenchSwitchCallback onSwitch, ViewportFitCallback onFit) override;

    // 导入成功后的统一后处理（切换工作台 + 适配视图）。各导入入口内部已调用；
    // 直连导入服务、拿不到本适配器返回值的命令路径（dispatchImportCommand）由调用方补调。
    void notifyImportFinished(const ImportResult& result);

    void setExtensionsCallback(ExtensionsCallback cb) { m_extensions = std::move(cb); }
    void setImportOneCallback(ImportOneCallback cb) { m_importOne = std::move(cb); }
    void setImportImageCallback(ImportImageCallback cb) { m_importImage = std::move(cb); }
    void setIsImageExtensionCallback(IsImageExtensionCallback cb) { m_isImageExtension = std::move(cb); }
    void setImportWithProgressCallback(ImportWithProgressCallback cb) { m_importWithProgress = std::move(cb); }
    void setDispatchCallback(DispatchCallback cb) { m_dispatch = std::move(cb); }

private:
    ImportCallback m_importFiles;
    ExtensionsCallback m_extensions;
    ImportOneCallback m_importOne;
    ImportImageCallback m_importImage;
    IsImageExtensionCallback m_isImageExtension;
    ImportWithProgressCallback m_importWithProgress;
    DispatchCallback m_dispatch;
    WorkbenchSwitchCallback m_onSwitch;
    ViewportFitCallback m_onFit;
};
} // namespace CadUi
