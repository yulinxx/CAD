#pragma once

#include <functional>

#include "UiCad/Files.h"

namespace CadUi
{
// 基于回调后端的 IImportExport 适配器：文件列表原样交给现有导入流程，
// 结果也原样返回，适配器不解析文件格式。
class FilesAdapter final : public IImportExport
{
public:
    using ImportCallback = std::function<ImportResult(const QStringList&)>;

    explicit FilesAdapter(ImportCallback importFiles);

    ImportResult importFiles(const QStringList& files) override;

private:
    ImportCallback m_importFiles;
};
} // namespace CadUi
