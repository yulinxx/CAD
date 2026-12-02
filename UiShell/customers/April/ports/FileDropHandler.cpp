#include "FileDropHandler.h"

#include "Import/ImportService.h"
#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportProgressRunner.h"
#include "Log/AprLogger.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/AprEntity/AprImage.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine/EntityIdGenerator.h"
#include "FileIO/ImageUtils.h"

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
        if (!Fio::loadImageToRgba(filePath.toUtf8().constData(), bytes, w, h) || w <= 0 || h <= 0)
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

    void FileDropHandler::setImportService(ImportService* service)
    {
        m_importService = service;
    }

    void FileDropHandler::setSceneManager(Eg::SceneManager* sceneManager)
    {
        m_sceneManager = sceneManager;
    }

    void FileDropHandler::setLayerManager(LayerManager* layerManager)
    {
        m_layerManager = layerManager;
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
            APR_DEBUG("[AprFileDropHandler] App-level event filter installed for drag-drop");
        }
    }

    bool FileDropHandler::eventFilter(QObject* watched, QEvent* event)
    {
        if (!m_importService)
        {
            return QObject::eventFilter(watched, event);
        }

        switch (event->type())
        {
        case QEvent::DragEnter:
        {
            if (handleDragEnter(static_cast<QDragEnterEvent*>(event)))
            {
                return true;
            }
            return false;
        }
        case QEvent::DragMove:
        {
            if (handleDragMove(static_cast<QDragMoveEvent*>(event)))
            {
                return true;
            }
            return false;
        }
        case QEvent::DragLeave:
        {
            handleDragLeave(static_cast<QDragLeaveEvent*>(event));
            return false;
        }
        case QEvent::Drop:
        {
            if (handleDrop(static_cast<QDropEvent*>(event)))
            {
                return true;
            }
            return false;
        }
        default:
            break;
        }

        return QObject::eventFilter(watched, event);
    }

    QStringList FileDropHandler::supportedExtensions() const
    {
        return m_importService ? m_importService->importableExtensions(m_currentWorkbenchId) : QStringList();
    }

    bool FileDropHandler::handleDragEnter(QDragEnterEvent* event)
    {
        if (!m_importService || !event->mimeData() || !event->mimeData()->hasUrls())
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
        if (!m_importService || !event->mimeData() || !event->mimeData()->hasUrls())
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
        if (!m_importService || !event->mimeData() || !event->mimeData()->hasUrls())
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
                if (!m_sceneManager)
                {
                    ++failedCount;
                    APR_ERROR("[AprFileDropHandler] SceneManager not available for image import");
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
                    APR_WARNF("[AprFileDropHandler] Image import failed: %s", filePath.toUtf8().constData());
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
                ImportProgressRunner::run(m_importService, context, opts, QApplication::activeWindow());
            if (result.success)
            {
                ++successCount;
            }
            else
            {
                ++failedCount;
                APR_WARNF("[AprFileDropHandler] Import failed: %s", result.message.toUtf8().constData());
            }

            emit sigFileImported(filePath, result.success);
        }

        event->acceptProposedAction();
        if (successCount + failedCount > 1)
        {
            APR_DEBUGF("[AprFileDropHandler] Drop completed: %d succeeded, %d failed", successCount, failedCount);
        }
        emit sigDropFinished(successCount, failedCount);
        return successCount > 0;
    }

    bool FileDropHandler::importImage(const QString& filePath, const QPointF& anchorWorld)
    {
        if (filePath.isEmpty())
        {
            APR_WARN("[AprFileDropHandler] importImage: filePath is empty");
            return false;
        }

        QImage rgba;
        if (!loadRgbaImage(filePath, rgba))
        {
            APR_WARNF("[AprFileDropHandler] importImage: failed to load image: %s", filePath.toUtf8().constData());
            return false;
        }

        const Fio::ImageInfo info = Fio::readImageInfo(filePath.toUtf8().constData());
        const float worldW = Fio::pixelsToUnit(rgba.width(), info.dpiX, Fio::UnitType::Millimeter);
        const float worldH = Fio::pixelsToUnit(rgba.height(), info.dpiY, Fio::UnitType::Millimeter);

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

        Eg::EntityId persistentId = 0;
        for (size_t attempt = 0; attempt < 1000000 && persistentId == 0 && m_sceneManager; ++attempt)
        {
            const Eg::EntityId candidate = Eg::EntityIdGenerator::instance().getNextPersistentId();
            if (!m_sceneManager->findAprEntityById(candidate))
            {
                persistentId = candidate;
            }
        }
        imgEntity->id = persistentId;

        auto snap = std::unique_ptr<Eg::AprEntity>(imgEntity);
        SceneEditService directEdit(m_sceneManager, nullptr);
        if (persistentId == 0 || !m_sceneManager || !directEdit.insertEntityPreserveId(std::move(snap)))
        {
            APR_ERRORF("[AprFileDrop] Image insert rejected (id=%lld)", static_cast<long long>(persistentId));
            return false;
        }

        if (m_layerManager && m_sceneManager)
        {
            if (Eg::AprEntity* added = m_sceneManager->findAprEntityById(persistentId))
            {
                m_layerManager->assignEntityToCurrentLayer(added);
            }
        }

        return true;
    }
}  // namespace Apr
