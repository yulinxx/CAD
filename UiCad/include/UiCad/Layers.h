#pragma once

#include <functional>
#include <memory>

class QWidget;

namespace CadUi
{
class ILayerSubscription
{
public:
    virtual ~ILayerSubscription() = default;
};

class ILayerService
{
public:
    virtual ~ILayerService() = default;

    // 图层变化订阅：图层属性变更 / 显隐变更 / 图层删除
    // （原 QtLayerManagerBridge::sigLayerChanged / sigLayerVisibilityChanged / sigLayerRemoved）。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<ILayerSubscription> subscribeChanged(std::function<void()> handler) = 0;

    virtual int currentLayerId() const = 0;
    virtual bool setCurrentLayer(int layerId) = 0;
    // 无选中：选中该层全部图元；有选中：把选中图元移动到该层。
    virtual bool applyLayerActivation(int layerId) = 0;
    virtual void openLayerManager(QWidget* parent) = 0;
};
}
