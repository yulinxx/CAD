#pragma once

#include <QObject>
#include <QPointF>
#include <QStringList>

#include <functional>
#include <optional>

#include "UiCad/Files.h"

class QDragEnterEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QDropEvent;

namespace CadUi
{
class Services;

/**
 * @brief 文件拖放处理器 — 对接 IImportExport（2D/3D 统一导入入口）
 *
 * 拖放文件进入主窗口时，按扩展名过滤受支持的文件：
 *  - 图片：经 files().importImageAt 插入当前 2D 场景并归入当前图层；
 *  - 其它：经 files().importFileWithProgress 带进度导入。
 */
class FileDropHandler : public QObject
{
    Q_OBJECT

public:
    explicit FileDropHandler(QObject* parent = nullptr);

    /// 注入 UiCad 服务聚合（非拥有指针）：导入能力从 files() 取。
    void setServices(Services* services);

    /// 设置当前工作台 ID，用于过滤支持的扩展名
    /// @param workbenchId 工作台 ID ("2D" 或 "3D")
    void setCurrentWorkbenchId(const QString& workbenchId);

    /// 在 QApplication 上安装应用级事件过滤器，兜底处理
    /// Windows/macOS 下 QOpenGLWidget 原生子窗口不向上冒泡拖放事件的情况
    void installAppEventFilter();

    /// 设置屏幕全局坐标 → 世界坐标转换回调（用于把导入位置放到鼠标松开处）。
    void setScreenToWorldConverter(std::function<std::optional<QPointF>(const QPoint&)> converter);

    /// 多文档客户（如 AprilX）：把拖放文件导入当前活动文档，而不是单文档 IImportExport。
    /// 参数：filePath、是否位图、位图世界锚点；返回导入结果。未设置时回退 files() 单文档路径。
    using DocumentImportCallback = std::function<ImportResult(const QString& filePath, bool isImage,
                                                             const QPointF& anchorWorld)>;
    void setDocumentImportCallback(DocumentImportCallback callback);

    // 处理 QDragEnterEvent — 仅在拖入受支持扩展名的文件时 accept
    bool handleDragEnter(QDragEnterEvent* event);
    bool handleDragMove(QDragMoveEvent* event);
    void handleDragLeave(QDragLeaveEvent* event);
    bool handleDrop(QDropEvent* event);

    /// 所有受支持扩展名（小写，不含点号）
    QStringList supportedExtensions() const;

signals:
    void sigFileImported(const QString& filePath, bool success);
    void sigDropFinished(int successCount, int failedCount);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    Services* m_services{ nullptr };
    QString m_currentWorkbenchId;
    std::function<std::optional<QPointF>(const QPoint&)> m_screenToWorld;
    DocumentImportCallback m_documentImport;
    bool m_appFilterInstalled{ false };
};
} // namespace CadUi
