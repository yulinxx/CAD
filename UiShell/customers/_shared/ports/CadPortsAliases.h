#pragma once

// 共享 CAD 端口层的命名空间兼容桥。
//
// 端口实现只有一份（customers/_shared/ports），命名空间为 CadPorts。
// 两个客户仍以 Apr:: / AprX:: 引用这些类型，这里用 using 别名保持既有
// 客户代码与测试不变（别名是传递的，`Apr::ICadViewport` 与
// `CadPorts::ICadViewport` 是同一个类型，不存在两套 RTTI）。
//
// 两个别名可以同时存在：它们只是 using-directive，不引入新实体；
// 一个进程只会加载一个客户库，CadPorts 里的类型也只被实例化一次。
//
// 新代码建议直接写 CadPorts::，避免继续扩散客户命名空间到共享层。

// 先声明命名空间，允许本头被单独包含（正常由端口头在结尾包含）。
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
