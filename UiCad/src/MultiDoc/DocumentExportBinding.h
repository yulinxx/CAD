#pragma once


#include <functional>
#include <memory>

#include <QString>

#include "MultiDoc/DocumentSceneStore.h"
#include "Export/ExportContext.h"

class ExportDispatcher;
class ExportService;

namespace CadUi
{
    // 单个文档的导出协调器：只持有本文档场景/图层，不接触持久化或最近文件。
    class DocumentExportBinding final : public IDocumentExportBinding
    {
    public:
        DocumentExportBinding(DocumentSceneContext& context, ExportDispatcher* dispatcher,
            std::function<NativeDocumentSnapshot()> snapshotProvider);
        ~DocumentExportBinding() override;

        void exportFile(const DocumentExportRequestInternal& request,
            const std::function<void(bool, const QString&)>& completion) override;

        ExportService& service() { return *m_service; }

    private:
        DocumentSceneContext* m_context = nullptr;
        std::shared_ptr<ExportService> m_service;
    };
}

