#include "Services/FilesAdapter.h"

#include <utility>

namespace CadUi
{
FilesAdapter::FilesAdapter(ImportCallback importFiles)
    : m_importFiles(std::move(importFiles))
{
}

ImportResult FilesAdapter::importFiles(const QStringList& files)
{
    return m_importFiles(files);
}
} // namespace CadUi
