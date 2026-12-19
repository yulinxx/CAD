#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadSceneBindingPort.h"

#include "UiCad/Runtime.h"
#include "UiCad/Services.h"

namespace AprX
{
void CadSceneBindingPort::attach(CadUi::Runtime& runtime)
{
    m_services = &runtime.services();
    m_services->sceneBinding().setChangeHandler([this]() { notifyChanged(); });
}

bool CadSceneBindingPort::isConnected() const
{
    return m_services != nullptr;
}

void CadSceneBindingPort::refreshActiveContext()
{
    if (m_services)
        m_services->sceneBinding().refresh();
    notifyChanged();
}

QString CadSceneBindingPort::activeDocumentId() const
{
    return m_services ? m_services->multiDocument().activeDocumentId() : QString();
}

void CadSceneBindingPort::notifyChanged()
{
    if (m_onChanged)
        m_onChanged();
}

QVariantList CadSceneBindingPort::sceneItems() const
{
    return m_services ? m_services->sceneBinding().sceneItems(activeDocumentId()) : QVariantList{};
}

QVariantList CadSceneBindingPort::propertyItems() const
{
    return m_services ? m_services->sceneBinding().propertyItems(activeDocumentId()) : QVariantList{};
}

int CadSceneBindingPort::selectedCount() const
{
    return m_services ? m_services->sceneBinding().selectedCount(activeDocumentId()) : 0;
}

QString CadSceneBindingPort::selectionSummary() const
{
    return m_services ? m_services->sceneBinding().selectionSummary(activeDocumentId()) : QString();
}

void CadSceneBindingPort::select(const QString& id, bool additive)
{
    if (m_services)
        m_services->sceneBinding().select(activeDocumentId(), id, additive);
}

void CadSceneBindingPort::setVisible(const QString& id, bool visible)
{
    if (m_services)
        m_services->sceneBinding().setVisible(activeDocumentId(), id, visible);
}

void CadSceneBindingPort::setLocked(const QString& id, bool locked)
{
    if (m_services)
        m_services->sceneBinding().setLocked(activeDocumentId(), id, locked);
}

void CadSceneBindingPort::rename(const QString& id, const QString& name)
{
    if (m_services)
        m_services->sceneBinding().rename(activeDocumentId(), id, name);
}

bool CadSceneBindingPort::setProperty(const QString& name, const QVariant& value)
{
    return m_services ? m_services->sceneBinding().setProperty(activeDocumentId(), name, value) : false;
}

void CadSceneBindingPort::refresh()
{
    if (m_services)
        m_services->sceneBinding().refresh();
}
} // namespace AprX

#endif // APRILX_WITH_CAD_APPLICATION
