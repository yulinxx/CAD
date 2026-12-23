#include "AprilWorkbench.h"


#include <utility>

#include <QString>
#include <QWidget>

namespace Apr
{
    AprilWorkbench::AprilWorkbench() = default;
    AprilWorkbench::~AprilWorkbench()
    {
        // 中央视口控件由外壳区域容器托管，但客户模块/工作台可能先于外壳销毁。
        // 若拖到 ShellView 析构才释放，SceneManager 等客户服务早已先一步销毁，
        // RenderViewport2D/Viewport3D 的析构会解引用悬空服务。这里主动销毁，
        // 让视口在服务仍存活时完成解绑；容器侧用 QPointer 记录，不会二次释放。
        if (m_cadViewport)
        {
            if (QWidget* widget = m_cadViewport->widget())
                delete widget;
        }
    }

    // ---------------- AA::ICenterViewProvider ----------------
    QWidget* AprilWorkbench::createCenterView(QWidget* parent)
    {
        if (m_kind == ViewportKind::ThreeD)
            return createCenterView3D(parent);
        return createCenterView2D(parent);
    }

    // ---------------- 视口形态 ----------------
    void AprilWorkbench::setViewportKind(ViewportKind kind)
    {
        m_kind = kind;
        if (m_viewportKindCallback)
            m_viewportKindCallback(kind);
    }

    void AprilWorkbench::setViewportKindCallback(ViewportKindCallback callback)
    {
        m_viewportKindCallback = std::move(callback);
        // 注册即同步一次当前形态，避免面板晚注册时停在旧数据源。
        if (m_viewportKindCallback)
            m_viewportKindCallback(m_kind);
    }

    // ---------------- 低耦合 port ----------------
    void AprilWorkbench::setViewportFactory(CadPorts::IViewportFactory* factory) { m_viewportFactory = factory; }

    void AprilWorkbench::setPositionSink(PositionSink sink)
    {
        m_positionSink = std::move(sink);
        attachViewportCallbacks();
    }

    void AprilWorkbench::setPosition3DSink(Position3DSink sink)
    {
        m_position3DSink = std::move(sink);
        attachViewportCallbacks();
    }

    void AprilWorkbench::setActiveToolCallback(CadPorts::ICadViewport::ActiveToolCallback callback)
    {
        m_activeToolCallback = std::move(callback);
        attachViewportCallbacks();
    }

    void AprilWorkbench::setPanModeChangedCallback(CadPorts::ICadViewport::PanModeChangedCallback callback)
    {
        m_panModeChangedCallback = std::move(callback);
        attachViewportCallbacks();
    }

    void AprilWorkbench::setSelectionCountSink(SelectionCountSink sink)
    {
        m_selectionCountSink = std::move(sink);
        attachViewportCallbacks();
    }

    void AprilWorkbench::setSelectionChangedSink(SelectionChangedSink sink)
    {
        m_selectionChangedSink = std::move(sink);
        attachViewportCallbacks();
    }

    void AprilWorkbench::attachViewportCallbacks()
    {
        if (!m_cadViewport)
            return;

        // 只向支持该能力的视口注册，避免 3D 的空实现掩盖“已回写”的假象。
        if (m_positionSink)
            m_cadViewport->setPositionCallback(m_positionSink);
        // 三维 sink 只在视口自己声明支持时下发（2D 视口保持默认空实现）
        if (m_position3DSink)
            m_cadViewport->setPosition3DCallback(m_position3DSink);
        if (m_activeToolCallback && m_cadViewport->supportsActiveTool())
            m_cadViewport->setActiveToolCallback(m_activeToolCallback);
        if (m_panModeChangedCallback)
            m_cadViewport->setPanModeChangedCallback(m_panModeChangedCallback);
        if (m_selectionCountSink)
            m_cadViewport->setSelectionCountCallback(m_selectionCountSink);
        if (m_selectionChangedSink)
            m_cadViewport->setSelectionChangedCallback(m_selectionChangedSink);
    }
    CadPorts::ICadViewport* AprilWorkbench::cadViewport() const { return m_cadViewport.get(); }

    // ---------------- 2D 视口：CadPorts::IViewportFactory + CadPorts::ICadViewport port ----------------
    QWidget* AprilWorkbench::createCenterView2D(QWidget* parent)
    {
        // 低耦合：UI 只拿 QWidget；旧 RenderViewport2D 藏在 adapter（Apr::RenderViewport2DAdapter）里。
        if (m_viewportFactory)
        {
            m_cadViewport = m_viewportFactory->create2D(parent);
            // April 只有一个中央视口，创建后即为活动视图；AprilX 多文档则在标签激活时调用。
            if (m_cadViewport)
                m_cadViewport->makeActive();
            attachViewportCallbacks();
            QWidget* w = m_cadViewport ? m_cadViewport->widget() : nullptr;
            if (w)
            {
                w->setObjectName(QStringLiteral("center.view"));
                return w;
            }
        }
        // 无 factory：不直接 new；空中央视图。
        QWidget* placeholder = new QWidget(parent);
        placeholder->setObjectName(QStringLiteral("center.view"));
        return placeholder;
    }

    // ---------------- 3D 视口：CadPorts::IViewportFactory + CadPorts::ICadViewport port ----------------
    QWidget* AprilWorkbench::createCenterView3D(QWidget* parent)
    {
#if BUILD_UI3D
        // 低耦合：旧 Viewport3D + RenderWidget3DAdapter 藏在 adapter（Apr::Viewport3DAdapter）里。
        if (m_viewportFactory)
        {
            m_cadViewport = m_viewportFactory->create3D(parent);
            // April 只有一个中央视口，创建后即为活动视图；与 2D 路径保持一致。
            if (m_cadViewport)
                m_cadViewport->makeActive();
            attachViewportCallbacks();
            QWidget* w = m_cadViewport ? m_cadViewport->widget() : nullptr;
            if (w)
            {
                w->setObjectName(QStringLiteral("center.view"));
                return w;
            }
        }
        QWidget* placeholder = new QWidget(parent);
        placeholder->setObjectName(QStringLiteral("center.view"));
        return placeholder;
#else
        // 未开 BUILD_UI3D：保留调用点，不创建 3D；空中央视图。
        QWidget* placeholder = new QWidget(parent);
        placeholder->setObjectName(QStringLiteral("center.view"));
        return placeholder;
#endif
    }
}  // namespace Apr
