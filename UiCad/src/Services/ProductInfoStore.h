#pragma once

#include "UiCad/ProductInfo.h"

namespace CadUi
{
/**
 * @brief 进程级产品标识。
 *
 * 由 `CadUi::Runtime::build()` 在装配组合根之前写入，共享层服务（文件过滤器、
 * 截图目录、设置身份、错误文案）只读取，不再硬编码具体产品名。
 * 未注入时返回中性默认值，保证独立使用时仍有可读文案。
 */
const ProductInfo& productInfo();

/// 覆盖当前产品标识（启动装配与测试注入使用）。
void setProductInfo(const ProductInfo& info);
} // namespace CadUi
