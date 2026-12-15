#pragma once

#include <QStringList>
#include <QWidget>
#include <QEvent>

#include <functional>
#include <memory>

#include "UiShell/Export.h"

class CameraController3D;
class QContextMenuEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;
class IRenderer3D;
class SceneDocument3D;

class SceneDocument3D;
namespace Eg { class SceneManager3D; }

// 由客户库（UiApril）编译；E2E 测试直接使用，故类级导出。
class UI_CUSTOMER_API Viewport3D final : public QWidget
{
    Q_OBJECT

public:
    explicit Viewport3D(QWidget* parent = nullptr);
    ~Viewport3D() override;

public:
    void setRenderer(std::unique_ptr<IRenderer3D> renderer);
    bool initialize(void* windowHandle = nullptr);

    void setStatusCallback(std::function<void(const QString&)> callback);
    void setSceneDocument(SceneDocument3D* document);
    void setCameraController(CameraController3D* controller);
    void setSelectionCallback(std::function<void(const QString&)> callback);
    void setPathCallback(std::function<void(const QStringList&)> callback);
    void setInputHandler(std::function<bool(QEvent* event)> handler);

    /// 在 native window 销毁前显式释放渲染器资源，避免析构时访问无效句柄崩溃
    void releaseGLResources();

    void resetCamera();
    void fitAll();

    QString selectedNodeId() const;
    void selectNodeById(const QString& nodeId);
    QStringList selectedPathNames() const;

    // 获取当前渲染器（供外部访问内部适配器使用）
    IRenderer3D* renderer() const;

    /// 当前场景文档（setSceneDocument 注入）
    SceneDocument3D* sceneDocument() const { return m_sceneDocument; }
    bool isRendererReady() const;

    /// 当前 3D 场景（供测试/外部只读访问；可为空）
    Eg::SceneManager3D* sceneManager() const;

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    std::function<bool(QEvent* event)> m_inputHandler;
    std::unique_ptr<IRenderer3D> m_renderer;
    SceneDocument3D* m_sceneDocument = nullptr;
};
