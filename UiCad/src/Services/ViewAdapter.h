#pragma once

#include <functional>

#include "UiCad/View.h"

namespace CadUi
{
// 基于回调后端的 IViewService 适配器：刷新与视图请求都交给现有视口服务。
class ViewAdapter final : public IViewService
{
public:
    using RefreshCallback = std::function<void(int)>;
    using ApplyCallback = std::function<void(const ViewRequest&)>;

    ViewAdapter(RefreshCallback refresh, ApplyCallback applyView);

    void refresh(int documentId) override;
    void applyView(const ViewRequest& request) override;

private:
    RefreshCallback m_refresh;
    ApplyCallback m_applyView;
};
} // namespace CadUi
