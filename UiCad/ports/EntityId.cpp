#include "UiCad/Ports/EntityId.h"

#include "Engine/EntityIdGenerator.h"
#include "Engine/EntityIdUtils.h"

namespace CadUi
{
std::optional<EntityId> parseEntityId(const std::string& id)
{
    const std::optional<Eg::EntityId> parsed = Eg::parseEntityId(id);
    if (!parsed)
        return std::nullopt;
    return static_cast<EntityId>(*parsed);
}

EntityId nextPersistentEntityId()
{
    return static_cast<EntityId>(Eg::EntityIdGenerator::instance().getNextPersistentId());
}
} // namespace CadUi
