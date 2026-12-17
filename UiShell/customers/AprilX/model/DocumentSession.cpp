#include "DocumentSession.h"

namespace AprX
{
    DocumentSession::DocumentSession(DocumentKind kind, const QString& title, QObject* parent)
        : QObject(parent)
        , m_kind(kind)
        , m_title(title)
    {
    }

    QString DocumentSession::displayTitle() const
    {
        return m_title.isEmpty() ? QStringLiteral("Untitled") : m_title;
    }

    void DocumentSession::setTitle(const QString& title)
    {
        if (m_title == title)
            return;
        m_title = title;
        emit titleChanged();
    }

    void DocumentSession::setKind(DocumentKind kind)
    {
        if (m_kind == kind)
            return;
        if (m_kind == DocumentKind::TwoD)
            m_lastTwoDTool = m_activeTool;
        m_kind = kind;
        m_activeTool = kind == DocumentKind::TwoD ? m_lastTwoDTool : QStringLiteral("tool.select");
        emit kindChanged();
        emit activeToolChanged();
    }

    void DocumentSession::setDirty(bool dirty)
    {
        if (m_dirty == dirty)
            return;
        m_dirty = dirty;
        emit dirtyChanged();
    }

    void DocumentSession::setFilePath(const QString& filePath)
    {
        if (m_filePath == filePath)
            return;
        m_filePath = filePath;
        emit filePathChanged();
    }

    void DocumentSession::setActiveTool(const QString& tool)
    {
        if (m_activeTool == tool || tool.isEmpty())
            return;
        m_activeTool = tool;
        emit activeToolChanged();
    }
}  // namespace AprX
