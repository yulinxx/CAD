#include "Services/FilesAdapter.h"

#include "UiCad/CommandIds.h"

namespace CadUi
{
FilesAdapter::FilesAdapter(ImportCallback importFiles)
    : m_importFiles(std::move(importFiles))
{
}

ImportResult FilesAdapter::importFiles(const QStringList& files)
{
    ImportResult result = m_importFiles ? m_importFiles(files) : ImportResult{};
    notifyImportFinished(result);
    return result;
}

QStringList FilesAdapter::importableExtensions(const QString& workbenchId) const
{
    return m_extensions ? m_extensions(workbenchId) : QStringList{};
}

ImportResult FilesAdapter::importFile(const QString& path, const FileImportOptions& options)
{
    ImportResult result;
    if (m_importOne)
        result = m_importOne(path, options);
    else
        result = m_importFiles ? m_importFiles(QStringList{path}) : ImportResult{};
    notifyImportFinished(result);
    return result;
}

ImportResult FilesAdapter::importImageAt(const QString& path, double worldX, double worldY)
{
    ImportResult result = m_importImage ? m_importImage(path, worldX, worldY) : ImportResult{};
    notifyImportFinished(result);
    return result;
}

bool FilesAdapter::isImageExtension(const QString& extension) const
{
    return m_isImageExtension ? m_isImageExtension(extension) : false;
}

ImportResult FilesAdapter::importFileWithProgress(const QString& path, const FileImportOptions& options,
                                                  QWidget* parent)
{
    if (m_importWithProgress)
    {
        ImportResult result = m_importWithProgress(path, options, parent);
        notifyImportFinished(result);
        return result;
    }
    return importFile(path, options);
}

bool FilesAdapter::dispatchImportCommand(const QString& commandId, QWidget* parent)
{
    // 只有 file.import_* 命令由本域接线；其他命令不在此处理。
    if (!CadUi::isImportCommand(commandId))
        return false;
    return m_dispatch ? m_dispatch(commandId, parent) : false;
}

void FilesAdapter::setPostImportCallbacks(WorkbenchSwitchCallback onSwitch, ViewportFitCallback onFit)
{
    m_onSwitch = std::move(onSwitch);
    m_onFit = std::move(onFit);
}

void FilesAdapter::notifyImportFinished(const ImportResult& result)
{
    if (!result.ok)
        return;
    if (m_onSwitch && !result.workbenchId.isEmpty())
        m_onSwitch(result.workbenchId);
    if (m_onFit)
        m_onFit();
}
} // namespace CadUi
