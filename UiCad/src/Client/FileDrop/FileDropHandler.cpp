#include "UiCad/Client/FileDropHandler.h"

#include "UiCad/Files.h"
#include "UiCad/Services.h"

#include <QApplication>
#include <QCursor>
#include <QDebug>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QUrl>
#include <QWidget>

namespace CadUi
{
FileDropHandler::FileDropHandler(QObject* parent)
    : QObject(parent)
{
}

void FileDropHandler::setServices(Services* services)
{
    m_services = services;
}

void FileDropHandler::setCurrentWorkbenchId(const QString& workbenchId)
{
    m_currentWorkbenchId = workbenchId;
}

void FileDropHandler::setScreenToWorldConverter(std::function<std::optional<QPointF>(const QPoint&)> converter)
{
    m_screenToWorld = std::move(converter);
}

void FileDropHandler::setDocumentImportCallback(DocumentImportCallback callback)
{
    m_documentImport = std::move(callback);
}

// S9 收口：拖放事件入口已由外壳的 DropEventRouter（AA::IFileDropHandler）接管，
// 本类只保留 handler 能力（handleDragEnter/Move/Leave/Drop），不再自装应用级事件过滤器。

QStringList FileDropHandler::supportedExtensions() const
{
    return m_services ? m_services->files().importableExtensions(m_currentWorkbenchId) : QStringList();
}

bool FileDropHandler::handleDragEnter(QDragEnterEvent* event)
{
    if (!m_services || !event->mimeData() || !event->mimeData()->hasUrls())
    {
        event->ignore();
        return false;
    }

    const QStringList exts = supportedExtensions();
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl& url : urls)
    {
        if (!url.isLocalFile())
        {
            continue;
        }
        const QString ext = QFileInfo(url.toLocalFile()).suffix().toLower();
        if (exts.contains(ext))
        {
            event->acceptProposedAction();
            return true;
        }
    }

    event->ignore();
    return false;
}

bool FileDropHandler::handleDragMove(QDragMoveEvent* event)
{
    if (!m_services || !event->mimeData() || !event->mimeData()->hasUrls())
    {
        event->ignore();
        return false;
    }

    event->acceptProposedAction();
    return true;
}

void FileDropHandler::handleDragLeave(QDragLeaveEvent* event)
{
    event->accept();
}

bool FileDropHandler::handleDrop(QDropEvent* event)
{
    if (!m_services || !event->mimeData() || !event->mimeData()->hasUrls())
    {
        event->ignore();
        return false;
    }

    const QStringList exts = supportedExtensions();
    const QList<QUrl> urls = event->mimeData()->urls();

    int successCount = 0;
    int failedCount = 0;

    QPointF anchorWorld(0, 0);
    if (m_screenToWorld)
    {
        if (auto w = m_screenToWorld(QCursor::pos()))
        {
            anchorWorld = *w;
        }
    }

    IImportExport& files = m_services->files();
    for (const QUrl& url : urls)
    {
        if (!url.isLocalFile())
        {
            continue;
        }

        const QString filePath = url.toLocalFile();
        const QString ext = QFileInfo(filePath).suffix().toLower();
        if (!exts.contains(ext))
        {
            continue;
        }

        emit sigFileImported(filePath, false);

        if (m_documentImport)
        {
            const ImportResult result = m_documentImport(filePath, files.isImageExtension(ext), anchorWorld);
            if (result.ok)
            {
                ++successCount;
            }
            else
            {
                ++failedCount;
                qWarning().noquote() << "[AprFileDropHandler] Document import failed:" << filePath
                                     << result.error;
            }
            emit sigFileImported(filePath, result.ok);
            continue;
        }

        if (files.isImageExtension(ext))
        {
            const ImportResult result = files.importImageAt(filePath, anchorWorld.x(), anchorWorld.y());
            if (result.ok)
            {
                ++successCount;
            }
            else
            {
                ++failedCount;
                qWarning().noquote() << "[AprFileDropHandler] Image import failed:" << filePath
                                     << result.error;
            }
            emit sigFileImported(filePath, result.ok);
            continue;
        }

        const ImportResult result = files.importFileWithProgress(
            filePath, FileImportOptions{ false, true }, QApplication::activeWindow());
        if (result.ok)
        {
            ++successCount;
        }
        else
        {
            ++failedCount;
            qWarning().noquote() << "[AprFileDropHandler] Import failed:" << result.error;
        }

        emit sigFileImported(filePath, result.ok);
    }

    event->acceptProposedAction();
    if (successCount + failedCount > 1)
    {
        qDebug().noquote() << "[AprFileDropHandler] Drop completed:" << successCount << "succeeded,"
                           << failedCount << "failed";
    }
    emit sigDropFinished(successCount, failedCount);
    return successCount > 0;
}
} // namespace CadUi
