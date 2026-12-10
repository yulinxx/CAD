#pragma once

#include <functional>
#include <memory>

#include "UiShell/Export.h"

namespace Eg
{
    class SceneManager;
    class SceneManager3D;
}  // namespace Eg
class LayerManager;
class SceneMonitor3D;

namespace Apr
{
class SceneTreePanel;

    // 场景树按工作台的数据适配层。
    // 只负责把引擎场景转成面板可消费的模型；不持有面板、命令、撤销栈。
    //   2D：SceneTreeBuilder2D，支持增量追加；
    //   3D：SceneTreeBuilder3D，整树重建。
    class SceneTreeDataSource
    {
    public:
        virtual ~SceneTreeDataSource() = default;

        // 数据源是否可用（场景存在）。
        virtual bool isValid() const = 0;

        // 订阅 / 退订场景变更；同一实例重复调用必须幂等。
        virtual void subscribe() {}
        virtual void unsubscribe() {}

        // 全量刷新到面板。
        virtual void refresh(SceneTreePanel& panel) = 0;

        // 增量刷新；返回 false 表示需要调用方退化为全量 refresh()。
        virtual bool applyIncremental(SceneTreePanel& panel) { return false; }

        // 场景变更回调；绑定层据此合并刷新。
        void setChangeHandler(std::function<void()> handler)
        {
            m_onChanged = std::move(handler);
        }

    protected:
        void notifyChanged()
        {
            if (m_onChanged)
                m_onChanged();
        }

    private:
        std::function<void()> m_onChanged;
    };

    UI_CUSTOMER_API std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource2D(Eg::SceneManager* scene,
                                                                                   LayerManager* layers);
    UI_CUSTOMER_API std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource3D(Eg::SceneManager3D* scene,
                                                                                   SceneMonitor3D* monitor);
}  // namespace Apr
