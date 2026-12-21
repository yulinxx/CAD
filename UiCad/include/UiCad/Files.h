#pragma once

#include <QString>
#include <QStringList>

#include <functional>

class QWidget;

namespace CadUi
{
// 一次导入请求：文件列表 + 目标文档（-1 表示由实现决定，例如新建文档）。
struct ImportRequest
{
    QStringList files;
    int targetDocumentId{-1};
};

// 导入结果：失败通过 ok == false + error 表达，不抛异常。
struct ImportResult
{
    bool ok{false};
    int documentsCreated{0};
    QString error;
    // 导入落点工作台（"2D"/"3D"）；空表示实现未提供。拖放/菜单导入后据此切换工作台。
    QString workbenchId;
};

struct FileImportOptions
{
    bool importAsNewDocument = false;
    bool autoFit = true;
};

// 文件域窄接口：导入/导出。调用方只提交文件，不接触 ImportService 或引擎。
class IImportExport
{
public:
    virtual ~IImportExport() = default;

    // 导入给定文件；返回每个批次的汇总结果。
    virtual ImportResult importFiles(const QStringList& files) = 0;
    virtual QStringList importableExtensions(const QString& workbenchId) const = 0;
    virtual ImportResult importFile(const QString& path, const FileImportOptions& options) = 0;
    // 拖放图片：插入当前场景并归入当前图层。
    virtual ImportResult importImageAt(const QString& path, double worldX, double worldY) = 0;
    // 是否为图片扩展名（如 "png"/"jpg"；不含点）。拖放据此在 importImageAt 与
    // importFileWithProgress 之间分流（原 ImportService::isImageExtension）。
    virtual bool isImageExtension(const QString& extension) const = 0;
    // 带进度对话框的同步导入（内部局部事件循环；原 ImportProgressRunner::run）。
    // 未接线或导入服务缺失时回退为 importFile(path, options)。
    virtual ImportResult importFileWithProgress(const QString& path, const FileImportOptions& options,
                                                QWidget* parent) = 0;
    // file.import_* 命令：文件对话框 + 导入；返回 true 表示命令已处理（含用户取消）。
    virtual bool dispatchImportCommand(const QString& commandId, QWidget* parent) = 0;
    using WorkbenchSwitchCallback = std::function<void(const QString& workbenchId)>;
    using ViewportFitCallback = std::function<void()>;
    virtual void setPostImportCallbacks(WorkbenchSwitchCallback onSwitch, ViewportFitCallback onFit) = 0;
};
} // namespace CadUi
