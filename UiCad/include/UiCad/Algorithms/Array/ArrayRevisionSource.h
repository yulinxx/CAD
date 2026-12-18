#pragma once

#include <QString>

#include "UiShell/Contract/IDocumentRevisionSource.h"
#include "Engine2D/Core/SceneManager.h"

namespace CadUi
{
    class ArrayRevisionSource final : public AA::IDocumentRevisionSource
    {
    public:
        explicit ArrayRevisionSource(Eg::SceneManager* scene)
            : m_scene(scene) {}

        quint64 currentRevision(const QString& documentId) const override
        {
            Q_UNUSED(documentId);
            return m_scene ? static_cast<quint64>(m_scene->currentRevision()) : ~quint64(0);
        }

    private:
        Eg::SceneManager* m_scene = nullptr;
    };
}  // namespace CadUi
