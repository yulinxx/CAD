#pragma once

#include "MultiDoc/MultiDocService.h"

namespace CadUi
{
// compileLaserPreview 按文档 id 解析场景时使用的 MultiDocService 绑定。
// CadServices 构造完成后注入；未注入时按文档解析失败。
void bindMultiDocService(MultiDocService& service);
}
