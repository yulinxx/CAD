#pragma once

#include <functional>
#include <memory>

#include <QString>
#include <QWidget>

namespace CadPorts
{
    // 低耦合 port：UI 不直接持有 SceneDocument2D/OperationBus/SceneManager。
    // customers/April 提供 adapter（RenderViewport2DAdapter / Viewport3DAdapter）把旧 CAD 视口藏起来；
    // UI 只发“意图”，算法/场景编辑仍在 AprilCore::OperationBus/SceneDocument2D。
    class ICadViewport
    {
    public:
        virtual ~ICadViewport() = default;

        virtual QWidget* widget() = 0;                 // 交给 UiShell::ICenterViewProvider

        // 仅在文档成为活动标签/当前维度时接管全局视图命令；后台视口创建不得抢占。
        virtual void makeActive() {}

        using PositionCallback = std::function<void(double, double)>;

        // 鼠标世界坐标回调：默认空实现，只有支持坐标反馈的视口才 override。
        virtual void setPositionCallback(PositionCallback) {}

        // 三维光标坐标回调（世界点，Y 轴向上）。2D 视口没有第三个坐标，默认不实现。
        //
        // 与上面的二维回调并列而不是复用它：状态栏对「平面坐标 + 单位后缀」和
        // 「三维世界点」的文案、维度、有效语义都不同，塞进一个回调只会让
        // 接收方靠猜维度。valid=false 表示光标没有落在任何实体上（例如指向天空）。
        using Position3DCallback = std::function<void(double, double, double, bool)>;
        virtual void setPosition3DCallback(Position3DCallback) {}

        // 活动工具回写：旧 Workbench2D 靠 RenderViewport2D::activeToolChanged 同步
        // 工具栏勾选态；M6 生产路径改由 workbench 经本回调桥接（例如 Esc 退回 SelectTool）。
        using ActiveToolCallback = std::function<void(const QString&)>;
        virtual void setActiveToolCallback(ActiveToolCallback) {}

        // 平移（Pan）模式变化回写：选择/移动复合按钮据此同步勾选态与图标。
        // 平移态与具体绘图工具正交，仅在平移开关变化时触发，不因切换其他工具而变化。
        using PanModeChangedCallback = std::function<void(bool)>;
        virtual void setPanModeChangedCallback(PanModeChangedCallback) {}

        // 选中数量回写：状态栏只关心数量，不接触 selection service。
        // 注册时立即回调一次当前值，避免面板晚建时显示为空。
        using SelectionCountCallback = std::function<void(int)>;
        virtual void setSelectionCountCallback(SelectionCountCallback) {}

        // 选中集变化通知：3D 视口的选择由渲染控件持有，无法像 2D 那样走场景
        // notifier；这里只上报“变了”，具体选中 id 仍由选择服务读取。
        using SelectionChangedCallback = std::function<void()>;
        virtual void setSelectionChangedCallback(SelectionChangedCallback) {}

        // 能力查询：调用方据此决定是否下发绘图/测量/活动工具意图，
        // 避免把“无操作”误当成成功。
        virtual bool supportsDrawing() const = 0;
        virtual bool supportsMeasure() const = 0;
        virtual bool supportsActiveTool() const = 0;

        // UI 意图 -> 算法层（不暴露 SceneManager/SceneDocument2D）
        virtual void resetView() = 0;
        virtual void zoomToSelection() = 0;
        // 返回 false 表示当前视口不支持该意图（例如 3D 没有绘图/测量会话）。
        virtual bool setDrawingEnabled(bool enabled) = 0;
        virtual bool setMeasureMode(bool enabled) = 0;
        virtual bool setActiveTool(const QString& toolName) = 0;
    };

    // 中央视图提供者可选实现的诊断接口；调用方通过纯虚接口访问当前视口，
    // 不依赖具体客户工作台类型，也不要求跨 DLL 导出实现类。
    class ICadViewportProvider
    {
    public:
        virtual ~ICadViewportProvider() = default;
        virtual ICadViewport* cadViewport() const = 0;
    };

    // 视口工厂：UI 不知道 RenderViewport2D/Viewport3D。
    // 返回的 port 所有权交给调用方（AprilWorkbench），由它在视口重建时销毁旧实例。
    class IViewportFactory
    {
    public:
        virtual ~IViewportFactory() = default;
        virtual std::unique_ptr<ICadViewport> create2D(QWidget* parent) = 0;   // RenderViewport2DAdapter
        virtual std::unique_ptr<ICadViewport> create3D(QWidget* parent) = 0;   // Viewport3DAdapter
    };
}  // namespace CadPorts

