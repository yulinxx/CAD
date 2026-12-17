#pragma once

#include <functional>
#include <memory>

// 选择域直接转发 UICommon 的 POD 安全窄接口（UiCad 已 PUBLIC 链接 UICommon），
// 不在这里重复定义 ISelectionService。
#include "UI/Services/ISelectionService.h"

// Qt 便利实现：旧命令迁移用；新代码只依赖上面的窄接口。
#include "../../src/UI/Services/SelectionService.h"

namespace CadUi
{
class ISelectionSubscription
{
public:
    virtual ~ISelectionSubscription() = default;
};

class ISelectionEvents
{
public:
    virtual ~ISelectionEvents() = default;
    virtual std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) = 0;
    // 3D 视口选择变化由客户上报；2D 由 UiCad 内部观察 SceneNotifier 扇出。
    virtual void notifySelectionChanged() = 0;
};
} // namespace CadUi
