/**
 * @file RenderWidget3DAdapter.cpp
 * @brief 3D 渲染控件适配器实现
 *
 * 将 3D 渲染功能适配到现有 UI 框架。
 */
#if BUILD_UI3D

    #include "RenderWidget3DAdapter.h"

    #include <QCoreApplication>
    #include <QGuiApplication>
    #include <QMouseEvent>
    #include <QScreen>
    #include <QWheelEvent>
    #include <QPainter>
    #include <QVBoxLayout>

    #include "UI3D/Render3D/RenderWidget3D.h"
    #include "Engine3D/AprEntity/AprMeshEntity.h"
    #include "Engine3D/SceneManager3D.h"
    #include "Engine3D/Selection/SelectionManager3D.h"
    #include "UI3D/Service/SceneDocument3D.h"
    #include "UI3D/Service/CameraController3D.h"
    #include "Log/AprLogger.h"

RenderWidget3DAdapter::RenderWidget3DAdapter() = default;

RenderWidget3DAdapter::~RenderWidget3DAdapter()
{
    shutdown();
}

bool RenderWidget3DAdapter::ensureWidgetCreated()
{
    if (m_renderWidget)
    {
        return true;
    }

    if (!m_parentWidget)
    {
        APR_WARN("[RenderWidget3DAdapter] ensureWidgetCreated called without a valid QWidget parent");
        return false;
    }

    if (!m_parentWidget->isWidgetType())
    {
        APR_ERROR("[RenderWidget3DAdapter] Parent object is not a QWidget, refusing to create RenderWidget3D");
        return false;
    }

    m_renderWidget = new RenderWidget3D(m_parentWidget);
    // 视口最小尺寸保底 480×360（OpenGL 渲染可用下限），上限按屏幕 35%×40% 自适应，
    // 避免 1366×768 小屏上 640×480 硬锁占掉大半可用区域
    {
        QScreen* screen = QGuiApplication::primaryScreen();
        if (screen)
        {
            const QRect av = screen->availableGeometry();
            const int minW = qMin(480, static_cast<int>(av.width() * 0.35));
            const int minH = qMin(360, static_cast<int>(av.height() * 0.40));
            m_renderWidget->setMinimumSize(minW, minH);
        }
        else
        {
            m_renderWidget->setMinimumSize(480, 360);
        }
    }
    // 使用布局管理，让 RenderWidget3D 自动跟随父控件尺寸变化
    // 避免手动 setGeometry 导致的尺寸不同步和 native window 状态不一致
    // 注意：不要显式调用 show()，QOpenGLWidget 会随父控件自动显示
    // 提前 show() 会在父控件 native window 未就绪时强制创建原生窗口，
    // 导致 Windows 窗口句柄无效（INVALID_HANDLE_VALUE），引发访问冲突
    auto* layout = new QVBoxLayout(m_parentWidget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_renderWidget.data());
    bindWidgetSignals();
    APR_DEBUG("[RenderWidget3DAdapter] RenderWidget3D created as child widget");
    return true;
}

void RenderWidget3DAdapter::bindWidgetSignals()
{
    if (!m_renderWidget)
    {
        return;
    }

    // 场景选择变化只同步到适配器，再由适配器回调上层。
    // 跨 DLL 安全：信号参数改为 POD 指针数组
    QObject::connect(
        m_renderWidget.data(), &RenderWidget3D::sigSelectionChanged, [this](const Eg::AprMeshEntity** entities, int count) {
            if (count > 0 && entities && entities[0])
            {
                m_selectedNodeId = QString::number(entities[0]->id);

                // 同步路径名称
                m_selectedPathNames.clear();
                const char* name = entities[0]->name();
                if (name && name[0] != '\0')
                {
                    m_selectedPathNames.append(QString::fromUtf8(name));
                }

                if (m_selectionCallback)
                {
                    m_selectionCallback(m_selectedNodeId);
                }
                if (m_pathCallback)
                {
                    m_pathCallback(m_selectedPathNames);
                }
                emitStatus(QObject::tr("3D selected: %1").arg(m_selectedNodeId));
                return;
            }

            m_selectedNodeId.clear();
            m_selectedPathNames.clear();
            if (m_selectionCallback)
            {
                m_selectionCallback(QString());
            }
            if (m_pathCallback)
            {
                m_pathCallback({});
            }
            emitStatus(QObject::tr("3D selection cleared"));
        });

    // 相机变化只转发状态提示，不在这里写任何 UI 业务。
    QObject::connect(m_renderWidget.data(), &RenderWidget3D::sigCameraChanged, [this]() {
        emitStatus(m_renderWidget ? m_renderWidget->navigationStatusHint() : QStringLiteral("3D ready"));
    });
}

void RenderWidget3DAdapter::emitStatus(const QString& text)
{
    if (m_statusCallback)
    {
        m_statusCallback(text);
    }
}

bool RenderWidget3DAdapter::initialize(void* windowHandle)
{
    // 这里预期传入的是 QWidget*；若上层传入的是原生句柄或其他类型，
    // 直接按失败处理，避免把非法地址当作 QObject/QWidget 使用。
    m_parentWidget = static_cast<QWidget*>(windowHandle);
    if (!m_parentWidget)
    {
        APR_WARN("[RenderWidget3DAdapter] initialize called with null windowHandle");
        m_ready = false;
        return false;
    }

    m_ready = ensureWidgetCreated();
    return m_ready;
}

void RenderWidget3DAdapter::shutdown()
{
    // 退出时先断开所有信号与回调，再延迟释放内部控件，避免 Qt 销毁链与业务链交叉。
    // m_renderWidget 以 m_parentWidget 为 Qt 父对象；父对象先销毁时 Qt 会自动删除子控件，
    // QPointer 会置空。此处必须判空，避免对已销毁对象 disconnect/releaseRenderer（UAF）。
    if (RenderWidget3D* widget = m_renderWidget.data())
    {
        QObject::disconnect(widget, nullptr, nullptr, nullptr);
        widget->setTransformUndoHandler(nullptr, nullptr);
        widget->setDocumentModifiedHandler(nullptr, nullptr);
        widget->setMeshSurfacePickHandler(nullptr, nullptr);
        widget->setMeshSurfacePickActive(false);

        // 关键：先断开所有回调，再把 widget 从父对象和布局中彻底脱离，
        // 然后交给 Qt 事件循环安全删除。
        // 必须用 release() 放弃 unique_ptr 所有权，否则 reset() 会立即析构对象，
        // 与 deleteLater() 形成双重释放。
        //
        // 但**渲染资源必须先显式释放**：deleteLater() 的删除由事件循环处理，而应用
        // 退出时事件循环已经结束（"Application exited with code 0" 之后才跑工作台
        // shutdown），那个删除永远不会发生 —— 控件不析构，m_sessionHost 也就不会
        // 释放 Surface/Session，Renderx 会在 Runtime 销毁时报
        // "Runtime destroyed with N sessions still alive (host lifecycle error)"。
        // 这一条是被实测抓出来的：从 3D 工作台直接退出应用时必现。
        widget->shutdownRenderer();
        widget->setParent(nullptr);
        widget->deleteLater();
        m_renderWidget.clear();
    }

    m_sceneManager = nullptr;
    m_parentWidget = nullptr;
    m_ready = false;
    m_renderLoopEnabled = false;
    m_selectedNodeId.clear();
    m_selectedPathNames.clear();
}

bool RenderWidget3DAdapter::isReady() const
{
    return m_ready && m_renderWidget != nullptr;
}

void RenderWidget3DAdapter::setRenderLoopEnabled(bool enabled)
{
    m_renderLoopEnabled = enabled;
    if (m_renderWidget)
    {
        m_renderWidget->setUpdatesEnabled(enabled);
    }
}

bool RenderWidget3DAdapter::isRenderLoopRunning() const
{
    return m_renderLoopEnabled && m_ready;
}

void RenderWidget3DAdapter::setScene(SceneDocument3D* document)
{
    if (!document || !m_renderWidget)
    {
        return;
    }

    // 将 SceneDocument3D 中的 SceneManager3D 设置给 RenderWidget3D
    auto engineScene = document->engineScene();
    auto* sceneManager = engineScene ? engineScene.get() : nullptr;
    if (sceneManager)
    {
        m_sceneManager = sceneManager;
        m_renderWidget->setSceneManager(sceneManager);
        APR_DEBUGF("[RenderWidget3DAdapter] SceneManager3D set: %p", static_cast<void*>(sceneManager));
        emitStatus(QObject::tr("Scene loaded"));
    }
}

void RenderWidget3DAdapter::setCamera(CameraController3D* controller)
{
    if (!controller || !m_renderWidget)
    {
        return;
    }

    // 将 CameraController3D 连接到 RenderWidget3D 的 Camera3D
    // 这样控制器就能真正操作相机，实现视图控制
    controller->setCamera(&m_renderWidget->camera());
    APR_DEBUGF("[RenderWidget3DAdapter] CameraController3D connected to Camera3D at %p",
        static_cast<void*>(&m_renderWidget->camera()));
}

void RenderWidget3DAdapter::resize(int width, int height)
{
    if (m_renderWidget)
    {
        m_renderWidget->resize(width, height);
    }
}

void RenderWidget3DAdapter::resetView()
{
    if (m_renderWidget)
    {
        m_renderWidget->resetView();
    }
}

void RenderWidget3DAdapter::fitAll()
{
    if (m_renderWidget)
    {
        m_renderWidget->fitAll();
    }
}

void RenderWidget3DAdapter::selectNodeById(const QString& nodeId)
{
    if (!m_renderWidget || !m_sceneManager)
    {
        return;
    }

    bool ok = false;
    Eg::EntityId entityId = nodeId.toLongLong(&ok);
    if (!ok)
    {
        return;
    }

    // 通过 SceneManager3D 查找图元
    Eg::AprMeshEntity* entity = m_sceneManager->findEntityById(entityId);
    if (!entity)
    {
        return;
    }

    // 通过 SelectionManager3D 选中图元
    m_renderWidget->selectionManager().select(entity);
    m_selectedNodeId = nodeId;

    // 同步路径名称（使用图元名称作为路径的最后一级）
    m_selectedPathNames.clear();
    const char* entityName = entity->name();
    if (entityName && entityName[0] != '\0')
    {
        m_selectedPathNames.append(QString::fromUtf8(entityName));
    }

    if (m_selectionCallback)
    {
        m_selectionCallback(nodeId);
    }
    if (m_pathCallback)
    {
        m_pathCallback(m_selectedPathNames);
    }
    emitStatus(QObject::tr("3D selected: %1").arg(nodeId));
}

QString RenderWidget3DAdapter::selectedNodeId() const
{
    return m_selectedNodeId;
}

QStringList RenderWidget3DAdapter::selectedPathNames() const
{
    return m_selectedPathNames;
}

void RenderWidget3DAdapter::setStatusCallback(StatusCallback callback)
{
    m_statusCallback = std::move(callback);
}

void RenderWidget3DAdapter::setSelectionCallback(SelectionCallback callback)
{
    m_selectionCallback = std::move(callback);
}

void RenderWidget3DAdapter::setPathCallback(PathCallback callback)
{
    m_pathCallback = std::move(callback);
}

RenderWidget3D* RenderWidget3DAdapter::widget() const
{
    return m_renderWidget.data();
}
#endif  // BUILD_UI3D