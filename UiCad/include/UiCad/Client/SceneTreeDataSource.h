#pragma once

#include <QVector>

#include <functional>
#include <memory>

#include "UiCad/SceneTree.h"

namespace CadUi
{
class IDocumentChangeStream;
class SceneTreePanel;
class Services;

// 场景树按工作台的数据适配层（客户迁移进 UiCad，只依赖 Services 域接口）。
// 只负责把场景树能力转成面板可消费的模型；不持有面板、命令、撤销栈。
//   2D：ISceneTree2D，支持增量追加；
//   3D：ISceneTree3D，整树重建。
class SceneTreeDataSource
{
public:
    virtual ~SceneTreeDataSource() = default;

    // 数据源是否可用（场景存在）。
    virtual bool isValid() const = 0;

    // 全量刷新到面板。
    virtual void refresh(SceneTreePanel& panel) = 0;

    // 带存活守卫的全量刷新：面板可能比绑定活得更久，懒加载回调在 isAlive()
    // 返回 false 时必须返回空数据而不是解引用已经销毁的底层场景。
    virtual void refreshGuarded(SceneTreePanel& panel, const std::function<bool()>& isAlive)
    {
        (void)isAlive;
        refresh(panel);
    }

    // 增量刷新；返回 false 表示需要调用方退化为全量 refresh()。
    virtual bool applyIncremental(SceneTreePanel& panel) { return false; }
};

// 2D 数据源：从 Services::sceneTree2D() 取拓扑/行元/群组成员，
// 变更流取自 Services::documents().changeStream()。
std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource2D(Services& services);

// 3D 数据源：从 Services::sceneTree3D() 取整树模型。
std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource3D(Services& services);
} // namespace CadUi
