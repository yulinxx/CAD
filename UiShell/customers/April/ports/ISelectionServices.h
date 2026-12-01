#pragma once
/**
 * @file ISelectionServices.h
 * @brief 面板侧的选择模型端口：统一选择通知 + 选择集读写。
 *
 * 选择集归场景所有，由场景的选择变更通知统一广播，与触发入口无关：
 * 场景树点选、视口点选、图层面板程序化选择都会走同一通知。
 * 面板只订阅本端口，不感知 SceneManager / SelectionService。
 */

#include <QStringList>

#include <functional>
#include <memory>

namespace Apr
{
    /// 选择变更订阅句柄；析构即取消订阅。订阅者生命周期可短于服务提供方。
    class ISelectionSubscription
    {
    public:
        virtual ~ISelectionSubscription() = default;
    };

    class ISelectionServices
    {
    public:
        virtual ~ISelectionServices() = default;

        /// 订阅统一选择变更通知；任何入口改变选择集都会回调。
        virtual std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) = 0;

        /// 当前选择集的字符串 id（顺序不保证）。
        virtual QStringList selectedEntityIds() const = 0;

        /// 把选择集整体替换为 ids；空列表表示清空。场景树点选经此写回场景。
        virtual void setSelectedEntityIds(const QStringList& ids) = 0;
    };
}  // namespace Apr
