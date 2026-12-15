#pragma once

// 选择域直接转发 UICommon 的 POD 安全窄接口（UiCad 已 PUBLIC 链接 UICommon），
// 不在这里重复定义 ISelectionService。
#include "UI/Services/ISelectionService.h"

// Qt 便利实现：旧命令迁移用；新代码只依赖上面的窄接口。
#include "../../src/UI/Services/SelectionService.h"
