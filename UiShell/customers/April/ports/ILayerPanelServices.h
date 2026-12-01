#pragma once
/**
 * @file ILayerPanelServices.h
 * @brief 右侧图层色块面板的窄服务端口。
 *
 * 面板本身只负责按 LayerManager 快照渲染色块并上报点击；
 * 切换当前图层、按图层选中、把选中图元移动到目标图层以及打开图层管理器
 * 都由本端口背后的组合根完成。端口不暴露工作台窗口、命令中枢或撤销实现。
 */

class LayerManager;
class QtLayerManagerBridge;
class QWidget;

namespace Apr
{
    class ILayerPanelServices
    {
    public:
        virtual ~ILayerPanelServices() = default;

        /// 色块渲染的数据源；未接线时返回空指针。
        virtual LayerManager* layerManager() = 0;
        /// 图层变更信号源；未接线时返回空指针。
        virtual QtLayerManagerBridge* layerManagerBridge() = 0;

        /// 切换当前图层（编辑状态，不入撤销栈）。
        virtual void setCurrentLayer(int layerId) = 0;

        /// 单击色块的延迟动作：无选中时选中该图层全部图元，
        /// 有选中时把选中图元移动到该图层（锁定与类型约束由图层编辑服务判定）。
        virtual void applyLayerActivation(int layerId) = 0;

        /// 打开图层管理器对话框。
        virtual void openLayerManager(QWidget* parent) = 0;
    };
}  // namespace Apr
