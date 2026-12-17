#include "MultiDoc/SceneBindingService.h"

#include "Composition/ApplicationCompositionRoot.h"

namespace CadUi
{
SceneBindingService::SceneBindingService(ApplicationCompositionRoot& root)
    : m_root(root)
{
}

void SceneBindingService::setChangeHandler(ChangeHandler handler)
{
    m_changeHandler = std::move(handler);
}

void SceneBindingService::refresh()
{
}

QVariantList SceneBindingService::sceneItems(const QString& documentId) const
{
    Q_UNUSED(documentId);
    return {};
}

QVariantList SceneBindingService::propertyItems(const QString& documentId) const
{
    Q_UNUSED(documentId);
    return {};
}

int SceneBindingService::selectedCount(const QString& documentId) const
{
    Q_UNUSED(documentId);
    return 0;
}

QString SceneBindingService::selectionSummary(const QString& documentId) const
{
    Q_UNUSED(documentId);
    return {};
}

bool SceneBindingService::select(const QString& documentId, const QString& entityId, bool additive)
{
    Q_UNUSED(documentId);
    Q_UNUSED(entityId);
    Q_UNUSED(additive);
    return false;
}

bool SceneBindingService::setVisible(const QString& documentId, const QString& entityId, bool visible)
{
    Q_UNUSED(documentId);
    Q_UNUSED(entityId);
    Q_UNUSED(visible);
    return false;
}

bool SceneBindingService::setLocked(const QString& documentId, const QString& entityId, bool locked)
{
    Q_UNUSED(documentId);
    Q_UNUSED(entityId);
    Q_UNUSED(locked);
    return false;
}

bool SceneBindingService::rename(const QString& documentId, const QString& entityId, const QString& name)
{
    Q_UNUSED(documentId);
    Q_UNUSED(entityId);
    Q_UNUSED(name);
    return false;
}

bool SceneBindingService::setProperty(const QString& documentId, const QString& name, const QVariant& value)
{
    Q_UNUSED(documentId);
    Q_UNUSED(name);
    Q_UNUSED(value);
    return false;
}
} // namespace CadUi
