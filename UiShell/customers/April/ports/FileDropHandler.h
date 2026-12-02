#pragma once

#include <QObject>
#include <QPointF>
#include <QStringList>

#include <functional>
#include <optional>

class ImportService;
class LayerManager;
class QDragEnterEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QDropEvent;

namespace Eg
{
    class SceneManager;
}

namespace Apr
{
    /**
     * @brief UiShell 版文件拖放处理器 — 对接 ImportService（2D/3D 统一导入入口）
     *
     * 从 Legacy FileDropHandler 移植：逻辑保持一致，仅适配 UiShell 命名空间与
     * 2D/3D 工作台切换。拖放文件进入主窗口时，按扩展名过滤受支持的文件，
     * 并通过 ImportService 导入。
     */
    class FileDropHandler : public QObject
    {
        Q_OBJECT

    public:
        explicit FileDropHandler(QObject* parent = nullptr);

        /// 注入导入服务（非拥有指针）
        void setImportService(ImportService* service);

        /// 注入 2D 场景管理器（非拥有指针，用于导入位图/图片文件）
        void setSceneManager(Eg::SceneManager* sceneManager);

        /// 注入图层管理器（非拥有指针，用于将导入的位图分配到位图图层）
        void setLayerManager(LayerManager* layerManager);

        /// 设置当前工作台 ID，用于过滤支持的扩展名
        /// @param workbenchId 工作台 ID ("2D" 或 "3D")
        void setCurrentWorkbenchId(const QString& workbenchId);

        /// 在 QApplication 上安装应用级事件过滤器，兜底处理
        /// Windows/macOS 下 QOpenGLWidget 原生子窗口不向上冒泡拖放事件的情况
        void installAppEventFilter();

        /// 设置屏幕全局坐标 → 世界坐标转换回调（用于把导入位置放到鼠标松开处）。
        void setScreenToWorldConverter(std::function<std::optional<QPointF>(const QPoint&)> converter);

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
        bool importImage(const QString& filePath, const QPointF& anchorWorld = QPointF(0, 0));

        ImportService* m_importService{ nullptr };
        Eg::SceneManager* m_sceneManager{ nullptr };
        LayerManager* m_layerManager{ nullptr };
        QString m_currentWorkbenchId;
        std::function<std::optional<QPointF>(const QPoint&)> m_screenToWorld;
        bool m_appFilterInstalled{ false };
    };
}  // namespace Apr
