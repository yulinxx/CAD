#pragma once

#include <QStringList>
#include <memory>

#include "UI/Dlg/PropertyModel.h"

class IPropertyEditTarget;

namespace CadUi
{
// 属性域窄接口：按选中 id 产出台面模型，并允许面板请求刷新。
// 具体图元解析与编辑目标由 UiCad 内部适配层实现，客户不见引擎类型。
class IPropertyTarget
{
public:
    virtual ~IPropertyTarget() = default;

    // ids 来自场景树选中项（字符串）；无选中时返回 hasSelection == false 的空模型。
    virtual PropertyModel buildPropertyModel(const QStringList& ids) const = 0;

    // 重新读取当前选中项并更新内部状态（不负责通知面板）。
    virtual void refresh() = 0;

    // 为选中项创建编辑目标（未接线/无选中时返回 nullptr）。
    virtual std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList& ids) = 0;
};
} // namespace CadUi
