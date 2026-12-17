#include "FileDropHandler.h"

#include "UiCad/Ports/CompositionPorts.h"
#include "UiCad/Services.h"

#include "Import/ImportService.h"
#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportProgressRunner.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/AprEntity/AprImage.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UiCad/Ports/EntityId.h"
#include "UiCad/Ports/Image.h"

#include <QApplication>
#include <QCursor>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QImage>
#include <QMimeData>
#include <QUrl>
#include <QDebug>
#include <QWidget>

#include <vector>

namespace
{
    bool loadRgbaImage(const QString& filePath, QImage& outRgba)
    {
        QImage image(filePath);
        if (!image.isNull())
        {
            outRgba = image.convertToFormat(QImage::Format_RGBA8888);
            return true;
        }

        std::vector<unsigned char> bytes;
        int w = 0, h = 0;
        if (!CadUi::loadImageToRgba(filePath, bytes, w, h) || w <= 0 || h <= 0)
        {
            return false;
        }
        outRgba = QImage(bytes.data(), w, h, w * 4, QImage::Format_RGBA8888).copy();
        return !outRgba.isNull();
    }
}  // namespace

namespace Apr
{
    FileDropHandler::FileDropHandler(QObject* parent)
        : QObject(parent)
    {
    }

    void FileDropHandler::setServices(CadUi::Services* services)
    {
        m_services = services;
        m_ports = services ? dynamic_cast<CadUi::CompositionPorts*>(services) : nullptr;
    }

    void FileDropHandler::setCurrentWorkbenchId(const QString& workbenchId)
    {
        m_currentWorkbenchId = workbenchId;
    }

    void FileDropHandler::setScreenToWorldConverter(std::function<std::optional<QPointF>(const QPoint&)> converter)
    {
        m_screenToWorld = std::move(converter);
    }

    void FileDropHandler::installAppEventFilter()
    {
        if (m_appFilterInstalled)
        {
            return;
        }
        if (QCoreApplication* app = QApplication::instance())
        {
            app->installEventFilter(this);
            m_appFilterInstalled = true;
            qDebug().noquote() << "[AprFileDropHandler] App-level event filter installed for drag-drop";
        }
    }

    bool FileDropHandler::eventFilter(QObject* watched, QEvent* event)
    {
        if (!m_services)
        {
            return QObject::eventFilter(watched, event);
        }

        switch (event->type())
        {
        case QEvent::DragEnter:
        {
            return handleDragEnter(static_cast<QDragEnterEvent*>(event));
        }
        case QEvent::DragMove:
        {
            return handleDragMove(static_cast<QDragMoveEvent*>(event));
        }
        case QEvent::DragLeave:
        {
            handleDragLeave(static_cast<QDragLeaveEvent*>(event));
            return false;
        }
        case QEvent::Drop:
        {
            return handleDrop(static_cast<QDropEvent*>(event));
        }
        default:
            break;
        }

        return QObject::eventFilter(watched, event);
    }

    QStringList FileDropHandler::supportedExtensions() const
    {
        ImportService* importService = m_ports ? m_ports->importService() : nullptr;
        return importService ? importService->importableExtensions(m_currentWorkbenchId) : QStringList();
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
        ImportService* importService = m_ports ? m_ports->importService() : nullptr;
        if (!importService || !event->mimeData() || !event->mimeData()->hasUrls())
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

            if (ImportService::isImageExtension(ext))
            {
                if (!m_ports || !m_ports->sceneManager2D())
                {
                    ++failedCount;
                    qCritical().noquote() << "[AprFileDropHandler] SceneManager not available for image import";
                    emit sigFileImported(filePath, false);
                    continue;
                }

                const bool ok = importImage(filePath, anchorWorld);
                if (ok)
                {
                    ++successCount;
                }
                else
                {
                    ++failedCount;
                    qWarning().noquote() << "[AprFileDropHandler] Image import failed:" << filePath;
                }

                emit sigFileImported(filePath, ok);
                continue;
            }

            ImportOptions opts;
            opts.importAsNewDocument = false;
            opts.autoFit = true;

            ImportContext context;
            context.sourcePath = filePath;
            const ImportResult result =
                ImportProgressRunner::run(importService, context, opts, QApplication::activeWindow());
            if (result.success)
            {
                ++successCount;
            }
            else
            {
                ++failedCount;
                qWarning().noquote() << "[AprFileDropHandler] Import failed:" << result.message;
            }

            emit sigFileImported(filePath, result.success);
        }

        event->acceptProposedAction();
        if (successCount + failedCount > 1)
        {
            qDebug().noquote() << "[AprFileDropHandler] Drop completed:" << successCount << "succeeded," << failedCount << "failed";
        }
        emit sigDropFinished(successCount, failedCount);
        return successCount > 0;
    }

    bool FileDropHandler::importImage(const QString& filePath, const QPointF& anchorWorld)
    {
        if (filePath.isEmpty())
        {
            qWarning().noquote() << "[AprFileDropHandler] importImage: filePath is empty";
            return false;
        }

        Eg::SceneManager* sceneManager = m_ports ? m_ports->sceneManager2D() : nullptr;
        LayerManager* layerManager = m_ports ? m_ports->layerManager() : nullptr;
        if (!sceneManager)
        {
            qCritical().noquote() << "[AprFileDropHandler] importImage: SceneManager not available";
            return false;
        }

        QImage rgba;
        if (!loadRgbaImage(filePath, rgba))
        {
            qWarning().noquote() << "[AprFileDropHandler] importImage: failed to load image:" << filePath;
            return false;
        }

        const CadUi::ImageInfo info = CadUi::readImageInfo(filePath);
        const float worldW = CadUi::pixelsToMillimeters(rgba.width(), info.dpiX);
        const float worldH = CadUi::pixelsToMillimeters(rgba.height(), info.dpiY);

        auto* imgEntity = new Eg::AprImage();
        imgEntity->nWidth = rgba.width();
        imgEntity->nHeight = rgba.height();
        imgEntity->ePixelFormat = Eg::AprPixelFormat::RGBA32;
        imgEntity->setPixelData(rgba.constBits(), static_cast<size_t>(rgba.sizeInBytes()));

        const double halfW = worldW / 2.0;
        const double halfH = worldH / 2.0;
        const double cx = anchorWorld.x();
        const double cy = anchorWorld.y();
        imgEntity->basePoint = Ut::Vec2d(cx, cy);
        imgEntity->topLeft = Ut::Vec2d(cx - halfW, cy + halfH);
        imgEntity->topRight = Ut::Vec2d(cx + halfW, cy + halfH);
        imgEntity->bottomLeft = Ut::Vec2d(cx - halfW, cy - halfH);
        imgEntity->bottomRight = Ut::Vec2d(cx + halfW, cy - halfH);

        CadUi::EntityId persistentId = 0;
        for (size_t attempt = 0; attempt < 1000000 && persistentId == 0 && sceneManager; ++attempt)
        {
            const CadUi::EntityId candidate = CadUi::nextPersistentEntityId();
            if (!sceneManager->findAprEntityById(candidate))
            {
                persistentId = candidate;
            }
        }
        imgEntity->id = persistentId;

        auto snap = std::unique_ptr<Eg::AprEntity>(imgEntity);
        SceneEditService directEdit(sceneManager, nullptr);
        if (persistentId == 0 || !sceneManager || !directEdit.insertEntityPreserveId(std::move(snap)))
        {
            qCritical().noquote() << "[AprFileDrop] Image insert rejected id=" << static_cast<long long>(persistentId);
            return false;
        }

        if (layerManager && sceneManager)
        {
            if (Eg::AprEntity* added = sceneManager->findAprEntityById(persistentId))
            {
                layerManager->assignEntityToCurrentLayer(added);
            }
        }

        return true;
    }
}  // namespace Apr
