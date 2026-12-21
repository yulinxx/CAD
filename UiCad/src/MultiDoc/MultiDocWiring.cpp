#include "UiCad/MultiDocWiring.h"

#include "MultiDocService.h"
#include "UiCad/Services.h"

namespace CadUi
{
namespace
{
MultiDocService* asMultiDoc(Services& services)
{
    // 仅 UiCad 默认实现返回 MultiDocService；其他实现忽略绑定请求。
    return dynamic_cast<MultiDocService*>(&services.multiDocument());
}
} // namespace

void bindMultiDocumentIdentity(Services& services,
                               std::function<QString()> activeId,
                               std::function<bool(const QString&)> contains,
                               std::function<bool(const QString&)> isThreeD)
{
    if (auto* svc = asMultiDoc(services))
        svc->bindIdentityCallbacks(std::move(activeId), std::move(contains), std::move(isThreeD));
}

void syncMultiDocumentState(Services& services,
                            const QStringList& ids,
                            const QString& activeId,
                            const std::function<bool(const QString&)>& isThreeD)
{
    auto* svc = asMultiDoc(services);
    if (!svc)
        return;
    svc->syncDocumentIds(ids);
    for (const QString& id : ids)
        svc->setDocumentThreeD(id, isThreeD ? isThreeD(id) : false);
    svc->setActiveDocumentId(activeId);
}

void* multiDocumentStoreOpaque(Services& services)
{
    auto* svc = MultiDocService::from(services.multiDocument());
    return svc ? static_cast<void*>(&svc->store()) : nullptr;
}
} // namespace CadUi
