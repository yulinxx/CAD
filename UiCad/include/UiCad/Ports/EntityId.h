#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace CadUi
{
// 客户可见的图元 ID。与引擎的 Eg::EntityId 是同一底层整型（int64_t），
// 因此可以直接传给仍以 Eg::EntityId 为参数的引擎接口。
using EntityId = std::int64_t;

// 解析字符串形式的图元 ID：必须完整匹配无符号十进制数字，失败返回 nullopt。
// 语义与 Eg::parseEntityId 一致，客户不再直接包含 Engine 头。
std::optional<EntityId> parseEntityId(const std::string& id);

// 分配下一个持久图元 ID。唯一性边界与引擎生成器一致：
// 进程内新分配的 ID 不重复，跨文档/跨进程可能重复。
EntityId nextPersistentEntityId();
} // namespace CadUi
