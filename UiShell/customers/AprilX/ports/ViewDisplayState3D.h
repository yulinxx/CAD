#pragma once
#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION

namespace AprX
{
    // 3D 视口的显示开关。
    //
    // 2D/3D 切换会销毁并重建 Viewport3D/RenderWidget3D，而这些开关原本只存在
    // 控件自身（RenderWidget3D::m_showGrid 等）。控件重建后回到默认值，会让
    // 共享的 view.grid 等 QAction 被重新刷成默认勾选态。把状态提到跨视口存活
    // 的 Viewport3DServices 上，新控件创建时再应用回去，勾选态才能真正保持。
    struct ViewDisplayState3D
    {
        bool wireframe = false;
        bool showGrid = true;
        bool showBBox = true;
        bool showFloor = true;
    };
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
