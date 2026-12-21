#pragma once

namespace CadPorts
{
// 3D 视口的刀路穿透（X-Ray）开关。
// IViewportDisplay3D 为保持既有 vtable 布局不追加虚函数，因此单独提供这个
// 窄接口；RenderWidget3D 与适配桥都按需实现。
class ToolpathXrayControl3D
{
public:
    virtual ~ToolpathXrayControl3D() = default;
    virtual void setToolpathXrayEnabled(bool enabled) = 0;
    virtual bool isToolpathXrayEnabled() const = 0;
};
}  // namespace CadPorts
