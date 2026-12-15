#pragma once

// 兼容别名，仅客户层使用；UiCad 不感知 Apr/AprX 命名。
//
// 端口实现只有一份（UiCad/ports），命名空间为 CadPorts。两个客户仍以
// Apr:: / AprX:: 引用这些类型，这里用 using 别名保持既有客户代码不变
// （别名是传递的，`Apr::ICadViewport` 与 `CadPorts::ICadViewport` 是同一个
// 类型，不存在两套 RTTI）。
//
// 本头只做命名空间桥接，不 include 任何 UiCad 端口头：需要具体类型的
// 翻译单元仍按原样包含对应的 `ports/...h`，别名在名字查找时生效。
//
// 两个别名可以同时存在：它们只是 using-directive，不引入新实体；
// 一个进程只会加载一个客户库，CadPorts 里的类型也只被实例化一次。
//
// 新代码建议直接写 CadPorts::，避免继续扩散客户命名空间到共享层。

namespace CadPorts
{
}

namespace Apr
{
using namespace CadPorts;
}  // namespace Apr

namespace AprX
{
using namespace CadPorts;
}  // namespace AprX
